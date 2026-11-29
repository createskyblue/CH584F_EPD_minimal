/********************************** (C) COPYRIGHT *******************************
 * File Name          : main.c
 * Description        : CH584F 墨水屏最小示例
 *                      每 10 秒唤醒，读温湿度，刷新屏幕显示温度、湿度、
 *                      更新时间、编译时间和联系邮箱五行信息。
 *                      BOOT 单击立即唤醒并刷新。
 *                      完整产品支持蓝牙；本工程是给二次开发的 BSP，
 *                      蓝牙部分留白，没有开启，交给使用者自行接入。
 *
 * 关于 TMOS 与本项目写法
 * --------------------
 * TMOS 是沁恒 BLE 协议栈自带的协作式调度器，不是抢占式 RTOS。刚接触的开发者
 * 容易把它当成 FreeRTOS 或 RT-Thread 那样用，这里先说清区别：
 *
 * 抢占式 RTOS 里每个任务有自己的栈和优先级，高优先级任务随时打断低优先级
 * 任务；任务可以调用延时或等待信号阻塞自己，把 CPU 让给别人，醒来后从断点
 * 继续。所以"等 80 毫秒"可以直接写成一次阻塞调用。
 *
 * TMOS 反过来：事件回调跑在同一个栈上，只有回调返回，调度器才能处理下一个
 * 事件。没有抢占式调度，也没有独立的任务栈。任务按注册顺序遍历，也就是
 * 通常 taskID 从小到大。一旦某个回调不返回，后面的任务就都轮不到。回调里
 * 任何阻塞都会让整个系统停摆，包括 BLE 连接事件和按键响应。等待必须改写成
 * "记下进度、返回、稍后被事件唤醒再推进一步"，也就是状态机。
 *
 * 为什么绕不开 TMOS：沁恒的 BLE 静态库内部就跑在 TMOS 上，GAPRole、GATT、
 * 连接事件都由 TMOS 任务派发，主循环必须反复调用 TMOS_SystemProcess() 协议栈
 * 才有机会运行。这不是可选设计，用了这套 BLE 库就得接受它的调度器。本工程
 * 虽然把蓝牙留白没有启用，仍然链接该库来使用系统时钟和调度，所以同样受约束。
 * BLE 静态库内部绑定 TMOS，换不掉。可以额外跑 FreeRTOS 或 RT-Thread，把
 * TMOS_SystemProcess() 塞进一个任务里，但仅限不睡眠的场景。要用低功耗睡眠
 * 就只能由 TMOS 统一管理：CH585 只有一个 RTC，睡眠和 BLE 时钟都挂在它上面，
 * 两者不能各管一套睡眠。
 *
 * TMOS 还没有任务栈、优先级、消息队列，也不向回调传递 userdata。这些
 * 特性直接决定了本文件的结构：
 *
 * 1. 事件回调只置标志。回调签名只有 task_id 和事件位图（每个 taskID 最多
 *    16 个事件，1 个系统消息位加 15 个自定义位），拿不到 userdata，又运行在
 *    调度器内部，不应在回调里做读传感器、刷屏这类耗时或会等待的操作。
 *    因此回调只置状态位，实际工作交给主循环。
 *
 * 2. 应用状态是一个文件作用域对象。既然回调无法接收 userdata，状态就必须
 *    放在回调能直接访问的地方。所有状态收在 app_state_t 这一个对象里，
 *    主循环用局部指针访问，避免散落成多个全局变量。
 *
 * 3. 耗时操作拆成状态机。TMOS 任务不能阻塞，采样（十几到几十毫秒）和刷屏
 *    （数秒）都无法在一个函数里等完。主循环每轮各推进一步，用状态位记住
 *    进度，期间按键和协议栈事件仍能得到处理。
 *
 * 4. 周期触发交给 TMOS，推进留在主循环。TMOS 的核心价值是睡眠调度：没有
 *    到期任务时让 CPU 睡到下一个任务时间点。其时基来自 RTC，最小单位
 *    625 微秒，定时参数是"时长 ÷ 625 微秒"。10 秒周期任务负责唤醒，采样
 *    和刷屏的逐步推进放在主循环，避免用更短的周期事件反复打断睡眠。
 *
 * 5. 睡眠闸门是全局开关。TMOS 没有 RTT PM 那种分级投票，睡眠决策发生在
 *    库的空闲回调里（TMOS 判定空闲时通过 idleCB 做判断），主循环反复调用
 *    TMOS_SystemProcess 才会给协议栈和空闲回调运行机会。判断是同步的，
 *    主循环汇总所有忙状态，一次性写入闸门。
 *******************************************************************************/

#include "CONFIG.h"
#include "HAL.h"
#include "Board.h"
#include "Button.h"
#include "DisplayU8G2.h"
#include "EPD.h"
#include "AppSensor.h"

#include <stdio.h>

/* BLE 静态库初始化时要一块堆，即使蓝牙留白未启用也必须留着，否则库拿不到内存。 */
__attribute__((aligned(4))) uint32_t MEM_BUF[BLE_MEMHEAP_SIZE / 4];

#define TICK_PERIOD_MS     10000u
#define TICK_EVT           0x0001u

/* 固件编译时刻，屏幕第四行显示。字符串字面量由编译器在编译期拼接。 */
#define BUILD_TIME_STRING  (__DATE__ " " __TIME__)
#define CONTACT_EMAIL      "createskyblue@outlook.com"

/* 应用状态集中在一个对象里，不再散落成一堆 static 变量。
   按键回调和 TMOS 事件回调的签名都不带 userdata，所以这一份状态必须是文件作用域；
   除它之外 main 内部全用局部指针访问。 */
typedef struct {
    tmosTaskID tick_task;
    volatile uint8_t key_single;     /* 回调置位，主循环消费 */
    uint8_t sample_active;           /* 采样状态机：1 = 正在转换 */
    uint8_t refresh_busy;            /* 刷屏状态机：1 = 作业未结束 */
    uint8_t display_pending;         /* 有新数据要画到屏幕 */
    uint8_t last_valid;
    int16_t temperature_tenths;
    int16_t humidity_tenths;
    sensor_sample_t sample;
} app_state_t;

static app_state_t s_app;

/* 按键回调运行在 TMOS 任务上下文，只置标志，不应做读传感器或刷屏这类等待操作。 */
static void on_button(button_event_t event)
{
    if (event == BUTTON_EVENT_SINGLE) s_app.key_single = 1u;
}

/* 10 秒事件同样只置标志。传感器转换要等十几到几十毫秒，不能在事件里做。 */
static tmosEvents tick_process(tmosTaskID task_id, tmosEvents events)
{
    if (events & TICK_EVT) {
        s_app.sample_active = 1u;
        tmos_start_task(task_id, TICK_EVT, MS1_TO_SYSTEM_TIME(TICK_PERIOD_MS));
        return events ^ TICK_EVT;
    }
    return 0u;
}

int main(void)
{
    app_state_t *st = &s_app;   /* 主循环内的局部别名，下面统一用 st 访问 */

    Board_Init();
    CH58x_BLEInit();   /* 初始化 TMOS 和时钟；蓝牙留白，未在此启用 */
    HAL_Init();

    AppSensor_Init();
    DisplayU8G2_Init();
    EPD_Init();
    Button_Init(on_button);

    /* 注册 10 秒周期任务。TMOS 没有任务时会睡，RTC 到点唤醒后会补上睡眠时间。 */
    st->tick_task = TMOS_ProcessEventRegister(tick_process);
    tmos_start_task(st->tick_task, TICK_EVT, MS1_TO_SYSTEM_TIME(TICK_PERIOD_MS));

    st->sample_active = 1u;       /* 开机先采一次，不等第一个 10 秒 */
    st->display_pending = 1u;     /* 开机先画一帧占位，读到数据后再刷新 */

    while (1) {
        /* 进 TMOS 前后各轮询一次按键：唤醒后立刻判键，避免漏掉边沿。 */
        Button_Poll();
        TMOS_SystemProcess();
        Button_Poll();

        /* 单击立即采一次，不等周期任务。清标志后置采样状态机。 */
        if (st->key_single) {
            st->key_single = 0u;
            st->sample_active = 1u;
        }

        /* 采样状态机：AppSensor_Step 内部处理 AHT20/SHT40 的转换等待，
           返回 0 表示还在等，返回 1 表示出结果或出错。每轮只推进一次。 */
        if (st->sample_active) {
            uint32_t result = 0u;
            if (AppSensor_Step(&result, &st->sample)) {
                st->sample_active = 0u;
                /* 成功显示读数，失败显示占位符，两种情况都重画，
                   免得传感器故障时屏幕停在旧值、看不出设备在跑。 */
                if (result == 0u) {
                    st->temperature_tenths = st->sample.temperature_tenths;
                    st->humidity_tenths = st->sample.humidity_tenths;
                }
                st->last_valid = (result == 0u) ? 1u : 0u;
                st->display_pending = 1u;
            }
        }

        /* 画屏：只在有待画标志、且上一个刷屏作业已结束时进行。
           帧缓冲在作业跑完前不能改，所以这里必须先检查 refresh_busy。 */
        if (st->display_pending && !st->refresh_busy) {
            /* 五行信息：温度、湿度、更新时间、编译时间、邮箱。
               标签用英文，u8g2 默认字体不含中文字形。 */
            char l1[48], l2[48], l3[48], l4[48], l5[48];
            if (st->last_valid) {
                const int t = st->temperature_tenths;
                const int h = st->humidity_tenths;
                snprintf(l1, sizeof(l1), "Temp: %d.%d C",
                         t / 10, t < 0 ? -t % 10 : t % 10);
                snprintf(l2, sizeof(l2), "Hum: %d.%d %%RH",
                         h / 10, h % 10);
            } else {
                snprintf(l1, sizeof(l1), "Temp: --.- C");
                snprintf(l2, sizeof(l2), "Hum: --.- %%RH");
            }
            /* 更新时间用运行毫秒数，RTC 睡眠期间一直在走，包含睡眠时长。 */
            snprintf(l3, sizeof(l3), "Updated: %lu ms",
                     (unsigned long)Board_UptimeMs());
            snprintf(l4, sizeof(l4), "Build: %s", BUILD_TIME_STRING);
            snprintf(l5, sizeof(l5), "%s", CONTACT_EMAIL);

            u8g2_t *canvas = DisplayU8G2_GetCanvas();
            u8g2_ClearBuffer(canvas);
            u8g2_SetFont(canvas, u8g2_font_helvB12_tr);
            u8g2_DrawStr(canvas, 16, 50, l1);
            u8g2_DrawStr(canvas, 16, 95, l2);
            u8g2_DrawStr(canvas, 16, 140, l3);
            u8g2_DrawStr(canvas, 16, 185, l4);
            u8g2_DrawStr(canvas, 16, 230, l5);
            /* 不要调用 u8g2_SendBuffer()。本工程用纯内存 buffer 模式，
               DrawStr 已经把像素写进 s_frame；SendBuffer 内部会走
               u8x8_RefreshDisplay，而这里没有设置 display_cb，跳到空指针
               会 HardFault 复位。推屏统一走下面的 ConvertMonoFrame + EPD。 */
            const size_t size = DisplayU8G2_ConvertMonoFrame();
            if (EPD_BeginFull(DisplayU8G2_GetFrame(), size) == EPD_OK) {
                st->refresh_busy = 1u;
                st->display_pending = 0u;
            }
        }

        /* 刷屏状态机：EPD 作业耗时数秒，期间帧缓冲不能改，但按键和采样继续。
           每轮推进一步，直到作业结束。底层自带超时并会把作业置回完成态，
           这里再加一层更短的超时会掐断推进、让作业卡死，所以不要重复设超时。 */
        if (st->refresh_busy && EPD_Poll() == EPD_OK) {
            st->refresh_busy = 0u;
        }

        /* 睡眠闸门：刷屏、采样、待画、按键期间禁止睡眠，
           空闲时交给 TMOS 睡到下一个任务时间。 */
        const uint8_t busy =
            (st->refresh_busy != 0u || st->sample_active != 0u ||
             st->display_pending != 0u || st->key_single != 0u ||
             Button_IsActive() != 0u) ? 1u : 0u;
        HAL_SleepSetInhibit(busy);
        Board_SetActiveClock(busy);
    }
}

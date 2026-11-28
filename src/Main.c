/********************************** (C) COPYRIGHT *******************************
 * File Name          : main.c
 * Description        : CH584F 墨水屏最小示例
 *                      每 10 秒唤醒，读温湿度，刷新屏幕显示读数和运行毫秒数。
 *                      BOOT 单击立即唤醒并刷新。
 *                      BLE 静态库只用来提供 TMOS 调度器和系统时钟，
 *                      不初始化射频、不广播、不建 GATT。
 *
 *                      主循环里有两条独立的状态机：采样和刷屏。两者都耗时，
 *                      不能在一个函数里等完，否则这段时间蓝牙事件和按键都无人
 *                      处理。所以每轮只推进一步，靠状态位记住进度。
 *******************************************************************************/

#include "CONFIG.h"
#include "HAL.h"
#include "Board.h"
#include "Button.h"
#include "DisplayU8G2.h"
#include "EPD.h"
#include "AppSensor.h"

#include <stdio.h>

/* BLE 静态库初始化时要一块堆。不开射频也必须留着，否则库内部拿不到内存。 */
__attribute__((aligned(4))) uint32_t MEM_BUF[BLE_MEMHEAP_SIZE / 4];

#define TICK_PERIOD_MS     10000u
#define REFRESH_TIMEOUT_MS 5000u
#define TICK_EVT           0x0001u

/* 应用状态集中在一个对象里，不再散落成一堆 static 变量。
   按键回调和 TMOS 事件回调的签名都不带 userdata，所以这一份状态必须是文件作用域；
   除它之外 main 内部全用局部指针访问。 */
typedef struct {
    tmosTaskID tick_task;
    volatile uint8_t key_single;     /* 回调置位，主循环消费 */
    uint8_t sample_active;           /* 采样状态机：1 = 正在转换 */
    uint8_t refresh_busy;            /* 刷屏状态机：1 = 作业未结束 */
    uint8_t display_pending;         /* 有新数据要画到屏幕 */
    uint32_t refresh_start;          /* 刷屏超时起点 */
    uint8_t last_valid;
    int16_t temperature_tenths;
    int16_t humidity_tenths;
    sensor_sample_t sample;
} app_state_t;

static app_state_t s_app;

/* 按键回调运行在 TMOS 任务上下文，只能置标志，不能读传感器或刷屏。 */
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
    CH58x_BLEInit();   /* 只初始化 TMOS 和时钟，不开蓝牙功能 */
    HAL_Init();
    Board_CheckClock();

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
                if (result == 0u) {
                    st->temperature_tenths = st->sample.temperature_tenths;
                    st->humidity_tenths = st->sample.humidity_tenths;
                    st->last_valid = 1u;
                    st->display_pending = 1u;   /* 有新数据，触发重画 */
                }
            }
        }

        /* 画屏：只在有待画标志、且上一个刷屏作业已结束时进行。
           帧缓冲在作业跑完前不能改，所以这里必须先检查 refresh_busy。 */
        if (st->display_pending && !st->refresh_busy) {
            char l1[32], l2[32];
            if (st->last_valid) {
                const int t = st->temperature_tenths;
                const int h = st->humidity_tenths;
                snprintf(l1, sizeof(l1), "%d.%dC  %d.%d%%RH",
                         t / 10, t < 0 ? -t % 10 : t % 10,
                         h / 10, h % 10);
            } else {
                snprintf(l1, sizeof(l1), "--.-C  --.-%%RH");
            }
            /* RTC 睡眠期间一直在走，运行毫秒数包含睡眠时长。 */
            snprintf(l2, sizeof(l2), "Uptime %lu ms",
                     (unsigned long)Board_UptimeMs());

            u8g2_t *canvas = DisplayU8G2_GetCanvas();
            u8g2_ClearBuffer(canvas);
            u8g2_SetFont(canvas, u8g2_font_ncenB14_tr);
            u8g2_DrawStr(canvas, 16, 110, l1);
            u8g2_DrawStr(canvas, 16, 160, l2);
            u8g2_SendBuffer(canvas);

            /* 全刷只登记作业便返回，真正推屏由下面的 EPD_Poll 逐步完成。 */
            const size_t size = DisplayU8G2_ConvertMonoFrame();
            if (EPD_BeginFull(DisplayU8G2_GetFrame(), size) == EPD_OK) {
                st->refresh_busy = 1u;
                st->refresh_start = TMOS_GetSystemClock();
                st->display_pending = 0u;
            }
        }

        /* 刷屏状态机：EPD 作业耗时数秒，期间帧缓冲不能改，但按键和采样继续。
           每轮推进一步；结束或超时后释放标志，下一轮才允许画新帧。 */
        if (st->refresh_busy) {
            const epd_result_t result = EPD_Poll();
            if (result == EPD_OK || result != EPD_BUSY ||
                Board_ElapsedMs(st->refresh_start) > REFRESH_TIMEOUT_MS) {
                st->refresh_busy = 0u;
            }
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

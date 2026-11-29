# CH584F 墨水屏最小示例

基于沁恒 CH584F（RISC-V）和 400x300 墨水屏的最小可运行工程。开机读取板载温湿度传感器，每 10 秒唤醒采样并刷新屏幕，显示温度、湿度、更新时间、编译时间和联系邮箱五行信息。BOOT 按键可立即唤醒并刷新。

这是给二次开发用的 BSP，不是完整产品。完整产品支持蓝牙，本工程把蓝牙部分留白，没有启用，留给大家自行接入。BLE 静态库保留在工程里，提供 TMOS 调度器和系统时钟；要用蓝牙时按文末的入口自行开启。

**工程特性**

- **驱动完整**：屏幕、温湿度传感器、按键、RTC 都给了可用驱动，开机到显示整条链路跑通，不是空壳
- **低功耗可用**：空闲时芯片进睡眠，RTC 定时唤醒，刷屏、采样、按键期间自动禁止睡眠。运行毫秒数包含睡眠时长，实机功耗已验证
- **蓝牙留白**：BLE 静态库和 TMOS 底座保留，蓝牙业务没有启用，需要时按入口自行接入
- **按需扩展**：本工程只做温湿度显示这一件事，壁纸、历史曲线、通信协议等高级功能没有包含，需要什么自己加

## 实机效果

![CH584F 墨水屏最小示例实机照片](docs/device-photo.jpg)

屏幕五行从上到下：温度、湿度、更新时间（运行毫秒数，含睡眠时长）、编译时间、联系邮箱。字体用 u8g2 内置的 Helvetica 无衬线字体。

## 硬件

- 主控：CH584F（CH58x 系列，RISC-V）
- 屏幕：SSD1619A，400x300，SPI 接口
- 传感器：AHT20 或 SHT40，软件 I2C，开机自动探测
- 按键：BOOT 单击

## 目录结构

- `src/Main.c`：全部应用逻辑，初始化、TMOS 周期事件、采样状态机、显示刷新、睡眠闸门
- `APP/src/AppSensor.c`：AHT20/SHT40 探测与非阻塞采样
- `HAL/src/` 与 `HAL/inc/`：板级驱动与头文件，屏幕、按键、传感器总线、睡眠、RTC、时钟
- `LIB/ssd1619a/`：墨水屏控制器驱动
- `LIB/u8g2/`：图形库和字体
- `LIB/lwbtn/`：按键消抖和多击识别
- `LIB/libCH58xBLE_PERI.a`：BLE 静态库，当前用作调度和时钟底座，蓝牙功能留白未启用
- `StdPeriphDriver/`、`RVMSIS/`、`Startup/`、`Ld/`：芯片 SDK 与启动文件

## 关于 TMOS

读代码前先理解调度器，否则容易把这套写法当成设计缺陷。TMOS 是沁恒 BLE 协议栈自带的协作式调度器，不是 FreeRTOS 或 RT-Thread 那种抢占式 RTOS。

**协作式和抢占式的区别**

抢占式 RTOS 里每个任务有自己的栈和优先级，高优先级任务随时打断低优先级任务；任务可以调用延时或等待信号阻塞自己，把 CPU 让给别人，醒来后从断点继续。"等 80 毫秒"可以直接写成一次阻塞调用。

TMOS 反过来：所有事件回调跑在同一个栈上，只有回调返回，调度器才能处理下一个事件。没有优先级抢占，也没有独立任务栈。回调里任何阻塞都会让整个系统停摆，包括 BLE 连接事件和按键响应。等待必须改写成"记下进度、返回、稍后被事件唤醒再推进一步"，也就是状态机。

**为什么绕不开它**

沁恒的 BLE 静态库内部就跑在 TMOS 上，GAPRole、GATT、连接事件都由 TMOS 任务派发，主循环必须反复调用 `TMOS_SystemProcess()` 协议栈才有机会运行。这不是可选设计，用了这套 BLE 库就得接受它的调度器。完整产品支持蓝牙，本 BSP 把蓝牙留白没有启用，但仍然链接该库来使用系统时钟和调度，所以同样受约束。想换成 FreeRTOS 或裸机调度，得先换掉整个 BLE 库。

**由此产生的写法**

- 事件回调只置标志：回调拿不到 userdata，又运行在调度器内部，不能读传感器或刷屏，实际工作交给主循环
- 状态集中在一个对象：回调无法接收参数，状态必须放在它能直接访问的地方，`app_state_t` 收拢全部状态，主循环用局部指针访问
- 耗时操作拆状态机：采样十几到几十毫秒、刷屏数秒，都每轮推进一步，期间按键和协议栈事件仍能得到处理
- 周期触发交给 TMOS，推进留在主循环：TMOS 的核心价值是睡眠调度，没有到期任务时让 CPU 睡到下一个任务时间点。10 秒任务负责唤醒，推进放主循环，避免用更短的周期事件反复打断睡眠
- 睡眠闸门是全局开关：TMOS 没有 RTT PM 那种分级投票，睡眠决策发生在库的空闲回调里，是同步的，主循环汇总所有忙状态后一次性写入

## 编译

用 MounRiver Studio 打开 `.project` 即可编译。工程自动扫描源码目录，不需要手工维护文件列表。

命令行验证时用 MounRiver Studio3 自带的 GCC12。编译全部 `.c` 后链接，`libISP585.a` 提供 ROM 里的 Flash 命令，`libCH58xBLE_PERI.a` 提供 TMOS：

```bash
GCC="<MounRiver 安装目录>/resources/app/resources/win32/components/WCH/Toolchain/RISC-V Embedded GCC12/bin/riscv-wch-elf-gcc.exe"
FLAGS="-march=rv32imc_zba_zbb_zbc_zbs_xw -mabi=ilp32 -mcmodel=medany -msmall-data-limit=8 -mno-save-restore -Os -fsigned-char -ffunction-sections -fdata-sections -fno-common -DU8G2_USE_LARGE_FONTS -std=gnu99 -c"
INC="-I. -IStdPeriphDriver/inc -IRVMSIS -IHAL/inc -IAPP/inc -ILIB -ILIB/ssd1619a/include -ILIB/u8g2/include -ILIB/lwbtn/include"
for f in src/*.c HAL/src/*.c APP/src/*.c StdPeriphDriver/*.c LIB/ssd1619a/src/*.c LIB/u8g2/src/*.c LIB/lwbtn/src/*.c; do
  "$GCC" $FLAGS $INC "$f" -o "obj/$(basename "$f" .c).o"
done
"$GCC" -march=rv32imc_zba_zbb_zbc_zbs_xw -mabi=ilp32 -mcmodel=medany \
  -msmall-data-limit=8 -mno-save-restore -Os -fsigned-char \
  -ffunction-sections -fdata-sections -fno-common -T Ld/Link.ld \
  -nostartfiles -Xlinker --gc-sections -L. -LStdPeriphDriver -LLIB \
  --specs=nano.specs --specs=nosys.specs -o obj/firmware.elf obj/*.o \
  Startup/startup_CH585.S LIB/libCH58xBLE_PERI.a \
  StdPeriphDriver/libISP585.a LIB/ble_task_scheduler.S \
  -lprintf -lprintfloat
```

本次验证结果：171 个 C 文件全部编译通过，链接成功，Flash 占用 36896 字节，RAM 占用约 32636 字节。

## 行为说明

- 周期：TMOS 注册 10 秒事件，事件只置采样标志，实际转换由主循环逐步推进，不阻塞
- 睡眠：刷屏、采样、按键期间禁止睡眠；空闲时 TMOS 自动睡到下一个任务时间
- 时间：RTC 是睡眠唤醒源，睡眠期间持续运行，运行毫秒数包含睡眠时长
- 按键：BOOT 单击清除睡眠、触发一次采样并立即刷新；按键消抖和多击识别由 `Button.c` 的 TMOS 任务处理
- 显示：u8g2 内置 ASCII 字体，无自定义中文字库

## 二次开发入口

从 `src/Main.c` 开始。要启用留白的蓝牙功能，把完整项目里的 `AppProtocol.c`、`AppCommunication.c`、`peripheral.c`、`BleTransport.c`、`BleWindow.c` 及相关头文件搬回，在 `main()` 里调用 `GAPRole_PeripheralInit()` 和 `Peripheral_Init()`，并恢复协议任务。

### 给 AI 智能体的提示

本工程是裁剪后的 BSP，只保留了温湿度显示这条最小链路。如果要加蓝牙、驱动新外设（SPI、I2C、ADC、定时器等）或用其它芯片库功能，不要凭本仓库的残留代码猜测 API，也不要直接照搬其它项目的写法。

正确做法是先下载沁恒官方的 CH585 示例代码包：https://www.wch.cn/downloads/ch585evt_zip.html 。下载到系统临时目录，不要放进项目、不要提交进 git。解压后到里面的 EVT 示例中找对应外设或 BLE 的例程，参考官方初始化流程和寄存器用法，再移植到本工程。本仓库里 `LIB/`、`StdPeriphDriver/` 只留有当前链路用到的部分，缺少完整示例，凭猜测补全很容易踩坑。

下载路径和防重复下载的约定记在根目录的 `AGENTS.md`，动手前先读，已解压的示例不要重复下载。

TMOS 相关约束见上面的"关于 TMOS"章节，改动前务必先读。

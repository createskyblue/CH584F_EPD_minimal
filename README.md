# CH584F 墨水屏最小示例

基于沁恒 CH584F（RISC-V）和 400x300 墨水屏的最小可运行工程。开机读取板载温湿度传感器，每 10 秒唤醒采样并刷新屏幕，显示温度、湿度和运行毫秒数。BOOT 按键可立即唤醒并刷新。

这是给二次开发用的 BSP，不是完整产品。完整产品支持蓝牙，本工程把蓝牙部分留白，没有启用，留给大家自行接入。BLE 静态库保留在工程里，提供 TMOS 调度器和系统时钟；要用蓝牙时按文末的入口自行开启。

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

## 编译

用 MounRiver Studio 打开 `.project` 即可编译。工程自动扫描源码目录，不需要手工维护文件列表。

命令行验证时用 MounRiver Studio3 自带的 GCC12。编译全部 `.c` 后链接，`libISP585.a` 提供 ROM 里的 Flash 命令，`libCH58xBLE_PERI.a` 提供 TMOS：

```bash
GCC="/c/MounRiver/MounRiver_Studio3/resources/app/resources/win32/components/WCH/Toolchain/RISC-V Embedded GCC12/bin/riscv-wch-elf-gcc.exe"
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

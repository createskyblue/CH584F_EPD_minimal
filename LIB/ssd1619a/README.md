# SSD1619A 墨水屏驱动

本工程使用的屏幕驱动，对应板载 400x300 黑白电子墨水屏，控制器为 SSD1619A，经 SPI 接口通信。

## 目录内容

- `include/ssd1619a/epd_ssd1619a.h`：驱动接口、屏幕尺寸宏、作业状态机类型
- `include/ssd1619a/epd_io.h`：驱动依赖的 IO 抽象，上层实现读写命令、数据、复位、BUSY 读取和延时
- `src/epd_ssd1619a.c`：驱动实现，含初始化、整屏刷新、局部刷新、深睡和作业状态机
- `src/gray_frame.c`：灰度帧辅助，本工程未使用

## 本工程怎么用

上层封装在 `HAL/src/EPD.c`，把芯片 SPI、DMA 和 GPIO 接到 `epd_io_t`，对外只暴露三个接口：

- `EPD_Init()`：初始化屏幕和 SPI
- `EPD_BeginFull()`：登记一次整屏刷新作业，立即返回
- `EPD_Poll()`：主循环每轮推进一步，直到作业结束

刷屏是耗时数秒的非阻塞作业，不能在一个函数里等完。作业跑完底层会向屏幕发深睡命令（0x10 0x01），并把 BUSY 引脚切回浮空，之后屏幕维持显示但几乎不耗电。

画面数据由 u8g2 在内存里生成，经 `DisplayU8G2_ConvertMonoFrame()` 取反后交给 `EPD_BeginFull()`。本工程是纯内存画布模式，不调用 u8g2 的 SendBuffer，推屏只走这条路径。

TMOS 协作式调度的约束见根目录 README，改驱动调用方式前务必先读。

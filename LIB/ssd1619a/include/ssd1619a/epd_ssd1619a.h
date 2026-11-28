#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdalign.h>

#include "epd_io.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EPD_MONO_WIDTH 400u
#define EPD_MONO_HEIGHT 300u
#define EPD_MONO_BYTES_PER_ROW (EPD_MONO_WIDTH / 8u)
#define EPD_MONO_FRAME_BYTES (EPD_MONO_BYTES_PER_ROW * EPD_MONO_HEIGHT)
#define EPD_MONO_GRAY16_BYTES (EPD_MONO_WIDTH * EPD_MONO_HEIGHT / 2u)

#define EPD_SSD1619A_FRAME_BYTES EPD_MONO_FRAME_BYTES
#define EPD_SSD1619A_GRAY4_BYTES EPD_MONO_GRAY16_BYTES

typedef enum {
    EPD_OK = 0,
    EPD_BUSY,
    EPD_INVALID_ARG,
    EPD_IO_ERROR,
    EPD_TIMEOUT,
} epd_result_t;

typedef struct {
    epd_io_t io;
    bool initialized;
    bool sleeping;
    /* 控制器两个 plane 是否等于“最近一次提交的 mono 画面”。
       画面数据本身由调用方保管：驱动不再自带基线显存，深睡/复位后用
       epd_ssd1619a_job_restore() 把调用方留着的那一帧送回来。 */
    bool baseline_valid;
} epd_ssd1619a_t;

/* 非阻塞作业同时拆分屏幕 BUSY 等待和可选的数据传输作业。 */
typedef enum {
    EPD_JOB_IDLE = 0,
    EPD_JOB_RUNNING,
    EPD_JOB_DONE,
} epd_job_state_t;

typedef struct {
    epd_ssd1619a_t *panel;
    epd_job_state_t state;
    uint16_t step;
    bool window;
    uint16_t x, y, width, height;
    const uint8_t *frame;
    /* 屏上当前画面（整屏 mono frame）；restore 作业用它重建两个 plane。
       作业跑完前调用方不得改写这块内存。 */
    const uint8_t *previous;
    size_t frame_size;
    uint32_t wait_until_ms;
    uint32_t data_wait_until_ms;
    uint16_t row;
    uint8_t data_pending;
    bool wake;
    bool restore;
    /* Asynchronous reset sequence: 0=start, 1=low delay, 2=high delay. */
    uint8_t reset_phase;
    /* 整屏窗口作业改用控制器自带（OTP）的整幅波形激活，见 job_full_once()。 */
    bool full_waveform;
    alignas(4) uint8_t fill_row[EPD_MONO_BYTES_PER_ROW];
} epd_ssd1619a_job_t;

/* job 首次使用前必须清零，例如 epd_ssd1619a_job_t job = {0}; */

epd_result_t epd_ssd1619a_init(epd_ssd1619a_t *panel, const epd_io_t *io);
/* 同步黑白全刷：适合运行在有抢占式任务调度的平台。 */
epd_result_t epd_ssd1619a_show_mono(epd_ssd1619a_t *panel,
                                    const uint8_t *frame, size_t frame_size,
                                    uint8_t *scratch, size_t scratch_size);
/* 整屏全刷：内部用 0xff 填白，不需要外部 scratch buffer */
epd_result_t epd_ssd1619a_job_full(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                   const uint8_t *frame, size_t frame_size);
/* 单次窗口局刷：要求控制器已经醒来、且 plane 内容可信（先做完一次全刷或
 * restore）。frame 紧密排列，x/width 为 8 的倍数；异步 IO 时 frame 须满足
 * 平台 DMA 对齐要求，作业完成前不得修改。
 * 控制器深睡/复位后调用会得到 EPD_INVALID_ARG —— 那是调用方该先 restore
 * 的信号，不是可重试的忙。 */
epd_result_t epd_ssd1619a_job_window(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                     uint16_t x, uint16_t y,
                                     uint16_t width, uint16_t height,
                                     const uint8_t *frame, size_t frame_size);
/* 单次激发的整屏全刷：plane 已可信时，把新画面写进 0x24，用控制器里现成的旧
 * 画面（0x26）当参考，由 IC 取 OTP 整幅波形激活一次。比 job_full() 少掉
 * 「先用 0xff 铺满两个 plane 再激活」那一遍，所以屏上不会出现白闪，耗时也
 * 减半。旧画面必须真的等于屏上内容，否则未变化的像素会拿到错的波形组，
 * 所以前提与窗口局刷相同：控制器已醒着且 plane 可信 —— 深睡/复位后先
 * epd_ssd1619a_job_restore()，否则返回 EPD_INVALID_ARG。 */
epd_result_t epd_ssd1619a_job_full_once(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                        const uint8_t *frame, size_t frame_size);
/* 控制器是否需要把屏上画面回送一次：深睡/复位后 plane 不可信，局刷前必须先
 * restore。已醒着时返回 false，此时 restore 是空操作。 */
bool epd_ssd1619a_needs_restore(const epd_ssd1619a_t *panel);
/* 非阻塞回送屏上当前画面：唤醒控制器后把 previous（整屏 mono frame）写进
 * 0x24/0x26 两个 plane，只写 RAM 不激活、也不回睡，好接着做局刷。
 * previous 在作业跑完前必须保持有效；已醒着时不发任何数据，立刻完成。 */
epd_result_t epd_ssd1619a_job_restore(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                      const uint8_t *previous, size_t previous_size);
/* 推进一步：EPD_BUSY 表示正在等待屏幕或 SPI 异步数据传输完成。 */
epd_result_t epd_ssd1619a_job_step(epd_ssd1619a_job_t *job);
epd_result_t epd_ssd1619a_sleep(epd_ssd1619a_t *panel);
/* 同步回送：阻塞版 epd_ssd1619a_job_restore()。 */
epd_result_t epd_ssd1619a_restore(epd_ssd1619a_t *panel,
                                  const uint8_t *previous, size_t previous_size);
/* 同步黑白窗口局刷：适合运行在有抢占式任务调度的平台。同样要求控制器已醒着
 * 且 plane 可信（先 epd_ssd1619a_show_mono() 或 epd_ssd1619a_restore()）。 */
epd_result_t epd_ssd1619a_show_mono_window(epd_ssd1619a_t *panel,
                                           uint16_t x, uint16_t y,
                                           uint16_t width, uint16_t height,
                                           const uint8_t *frame, size_t frame_size);
/* 同步单次激发全刷：阻塞版 epd_ssd1619a_job_full_once()，前提也一样。 */
epd_result_t epd_ssd1619a_show_full_once(epd_ssd1619a_t *panel,
                                         const uint8_t *frame, size_t frame_size);
epd_result_t epd_ssd1619a_show_gray16(epd_ssd1619a_t *panel,
                                      const uint8_t *levels, size_t levels_size,
                                      uint8_t *scratch, size_t scratch_size);

#ifdef __cplusplus
}
#endif

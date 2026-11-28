#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *context;
    int (*write_command)(void *context, uint8_t command);
    int (*write_data)(void *context, const uint8_t *data, size_t length);
    int (*set_reset)(void *context, int level);
    int (*read_busy)(void *context);
    void (*delay_ms)(void *context, uint32_t milliseconds);
    /* 单调递增的毫秒时钟，非阻塞作业用它做等待/超时判断（不需要真的睡过去） */
    uint32_t (*now_ms)(void *context);
    /* 可选的数据传输作业：start 接受数据，poll 返回 0=完成、1=进行中、负数=错误。
       start 返回后直到 poll 返回 0/负数前，调用方必须保持 data 不变；该接口不规定 DMA、IRQ 或具体总线。
       abort 用于超时或错误时终止底层传输；配置异步传输时必须同时提供。 */
    int (*write_data_start)(void *context, const uint8_t *data, size_t length);
    int (*write_data_poll)(void *context);
    void (*write_data_abort)(void *context);
} epd_io_t;

#ifdef __cplusplus
}
#endif

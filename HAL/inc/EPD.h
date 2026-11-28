#ifndef EPD_H
#define EPD_H

#include "ssd1619a/epd_ssd1619a.h"

#ifdef __cplusplus
extern "C" {
#endif

epd_result_t EPD_Init(void);
epd_result_t EPD_BeginFull(const uint8_t *frame, size_t frame_size);
epd_result_t EPD_Poll(void);

#ifdef __cplusplus
}
#endif

#endif

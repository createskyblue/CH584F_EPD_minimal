#ifndef HAL_DISPLAY_U8G2_H
#define HAL_DISPLAY_U8G2_H

#include <stddef.h>
#include <stdint.h>

#include "EPD.h"
#include "../../LIB/u8g2/include/u8g2.h"

#define U8G2_DISPLAY_WIDTH EPD_MONO_WIDTH
#define U8G2_DISPLAY_HEIGHT EPD_MONO_HEIGHT
#define U8G2_BYTES_PER_ROW EPD_MONO_BYTES_PER_ROW
#define U8G2_BUFFER_BYTES (U8G2_BYTES_PER_ROW * 8u * 38u)
#define U8G2_FRAME_BYTES EPD_MONO_FRAME_BYTES

#ifdef __cplusplus
extern "C" {
#endif

void DisplayU8G2_Init(void);
u8g2_t *DisplayU8G2_GetCanvas(void);
const uint8_t *DisplayU8G2_GetFrame(void);
uint8_t *DisplayU8G2_GetMutableFrame(void);
size_t DisplayU8G2_ConvertMonoFrame(void);
/* 把一张与画布同格式的整屏 1bpp 位图（行字节对齐、MSB 在左、1 = 墨点）铺到画布上：
   内容随后仍走 ConvertMonoFrame + EPD 的既有推屏路径，不新增显示通道。 */
void DisplayU8G2_BlitMono(const uint8_t *mono, size_t bytes);

#ifdef __cplusplus
}
#endif

#endif

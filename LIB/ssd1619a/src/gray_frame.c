#include "gray_frame.h"

#include <string.h>

void epd_fill_gray16_image_pass(uint8_t *frame, size_t frame_size,
                                const uint8_t *levels, size_t levels_size,
                                uint8_t pass)
{
    if (frame == NULL || levels == NULL || frame_size < EPD_MONO_FRAME_BYTES ||
        levels_size != EPD_MONO_GRAY16_BYTES || pass == 0u || pass > 15u) {
        return;
    }

    memset(frame, 0xff, EPD_MONO_FRAME_BYTES);
    const uint8_t threshold = 16u - pass;
    for (uint16_t row = 0; row < EPD_MONO_HEIGHT; ++row) {
        const uint16_t source_row = EPD_MONO_HEIGHT - 1u - row;
        for (uint16_t column = 0; column < EPD_MONO_WIDTH; ++column) {
            const size_t pixel_index = (size_t)source_row * EPD_MONO_WIDTH + column;
            const uint8_t pair = levels[pixel_index / 2u];
            const uint8_t darkness = (pixel_index & 1u) == 0u ? pair >> 4 : pair & 0x0fu;
            if (darkness >= threshold) {
                const size_t byte_index = (size_t)row * EPD_MONO_BYTES_PER_ROW + column / 8u;
                frame[byte_index] &= (uint8_t)~(0x80u >> (column % 8u));
            }
        }
    }
}


#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ssd1619a/epd_ssd1619a.h"

void epd_fill_gray16_image_pass(uint8_t *frame, size_t frame_size,
                                const uint8_t *levels, size_t levels_size,
                                uint8_t pass);


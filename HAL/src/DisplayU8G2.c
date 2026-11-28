#include "DisplayU8G2.h"

#include <stddef.h>
#include <string.h>

static u8g2_t s_canvas;

/* u8g2 has already clipped and rotated these coordinates. Horizontal runs
   write whole bytes instead of repeating the pixel operation eight times. */
static void draw_run(u8g2_t *canvas, u8g2_uint_t x, u8g2_uint_t y,
                     u8g2_uint_t length, uint8_t direction)
{
    uint8_t *pixel = canvas->tile_buf_ptr + (size_t)y * U8G2_BYTES_PER_ROW + x / 8u;
    while (length) {
        const unsigned bits = direction ? 1u :
            (length < 8u - x % 8u ? length : 8u - x % 8u);
        const uint8_t mask = (uint8_t)((0xffu >> (8u - bits)) << (8u - x % 8u - bits));
        if (canvas->draw_color == 1u) *pixel |= mask;
        else if (canvas->draw_color == 0u) *pixel &= (uint8_t)~mask;
        else *pixel ^= mask;
        length -= bits;
        if (direction) pixel += U8G2_BYTES_PER_ROW;
        else { x += bits; pixel++; }
    }
}
static uint8_t s_frame[U8G2_BUFFER_BYTES] __attribute__((aligned(4)));
static const u8x8_display_info_t s_display_info = {
    .tile_width = U8G2_DISPLAY_WIDTH / 8u,
    .tile_height = 38u,
    .pixel_width = U8G2_DISPLAY_WIDTH,
    .pixel_height = U8G2_DISPLAY_HEIGHT,
};

void DisplayU8G2_Init(void)
{
    s_canvas.u8x8.display_info = &s_display_info;
    u8g2_SetupBuffer(&s_canvas, s_frame, 38u,
                     draw_run, U8G2_R0);
    u8g2_ClearBuffer(&s_canvas);
}

u8g2_t *DisplayU8G2_GetCanvas(void)
{
    return &s_canvas;
}

uint8_t *DisplayU8G2_GetMutableFrame(void)
{
    return s_frame;
}

const uint8_t *DisplayU8G2_GetFrame(void)
{
    return s_frame;
}

void DisplayU8G2_BlitMono(const uint8_t *mono, size_t bytes)
{
    if (mono == NULL || bytes == 0u) return;
    if (bytes > U8G2_FRAME_BYTES) bytes = U8G2_FRAME_BYTES;
    memcpy(s_frame, mono, bytes);
}


size_t DisplayU8G2_ConvertMonoFrame(void)
{
    for (size_t index = 0u; index < U8G2_FRAME_BYTES; ++index) {
        s_frame[index] = (uint8_t)~s_frame[index];
    }
    return U8G2_FRAME_BYTES;
}

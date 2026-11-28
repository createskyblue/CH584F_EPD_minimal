#include "ssd1619a/epd_ssd1619a.h"
#include "gray_frame.h"

#include <stdbool.h>
#include <string.h>

#define EPD_BUSY_POLL_MS 2u
#define EPD_BUSY_SHORT_TIMEOUT_MS 250u
#define EPD_BUSY_REFRESH_TIMEOUT_MS 10000u
#define EPD_DATA_TRANSFER_TIMEOUT_MS 250u

#define EPD_RETURN_IF_ERROR(operation) do { \
    epd_result_t result = (operation); \
    if (result != EPD_OK) return result; \
} while (0)

static const uint8_t s_fast_lut[] = {
    0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0a, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t s_partial_lut[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x82, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x10, 0x10, 0x00, 0x10, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t s_gray16_lut[] = {
    0x05, 0x00, 0x10, 0x10, 0x10, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x05, 0x00, 0x05, 0x10, 0x10, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00,
};

_Static_assert(sizeof(s_fast_lut) == 70, "SSD1619A LUT must be 70 bytes");
_Static_assert(sizeof(s_partial_lut) == 70, "SSD1619A partial LUT must be 70 bytes");
_Static_assert(sizeof(s_gray16_lut) == 70, "16-gray LUT must be 70 bytes");

static bool epd_buffers_overlap(const void *first, size_t first_size,
                                const void *second, size_t second_size)
{
    const uintptr_t first_address = (uintptr_t)first;
    const uintptr_t second_address = (uintptr_t)second;
    if (first_address <= second_address) {
        return second_address - first_address < first_size;
    }
    return first_address - second_address < second_size;
}

static epd_result_t epd_write_command(epd_ssd1619a_t *panel, uint8_t command)
{
    return panel->io.write_command(panel->io.context, command) == 0 ? EPD_OK : EPD_IO_ERROR;
}

static epd_result_t epd_write_command_data(epd_ssd1619a_t *panel, uint8_t command,
                                            const uint8_t *data, size_t length)
{
    EPD_RETURN_IF_ERROR(epd_write_command(panel, command));
    return panel->io.write_data(panel->io.context, data, length) == 0 ? EPD_OK : EPD_IO_ERROR;
}

static epd_result_t epd_wait_ready(epd_ssd1619a_t *panel, uint32_t timeout_ms)
{
    const uint32_t attempts = timeout_ms / EPD_BUSY_POLL_MS + 1u;
    for (uint32_t attempt = 0; attempt < attempts; ++attempt) {
        const int busy = panel->io.read_busy(panel->io.context);
        if (busy == 0) return EPD_OK;
        if (busy < 0) return EPD_IO_ERROR;
        panel->io.delay_ms(panel->io.context, EPD_BUSY_POLL_MS);
    }
    return EPD_TIMEOUT;
}

static epd_result_t epd_controller_init(epd_ssd1619a_t *panel)
{
    if (panel->io.set_reset(panel->io.context, 0) != 0) return EPD_IO_ERROR;
    panel->io.delay_ms(panel->io.context, 10);
    if (panel->io.set_reset(panel->io.context, 1) != 0) return EPD_IO_ERROR;
    panel->io.delay_ms(panel->io.context, 10);
    EPD_RETURN_IF_ERROR(epd_wait_ready(panel, EPD_BUSY_SHORT_TIMEOUT_MS));

    EPD_RETURN_IF_ERROR(epd_write_command(panel, 0x12));
    EPD_RETURN_IF_ERROR(epd_wait_ready(panel, EPD_BUSY_SHORT_TIMEOUT_MS));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x01,
                        (uint8_t[]){0x2b, 0x01, 0x00}, 3));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3c, (uint8_t[]){0x01}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x18, (uint8_t[]){0x80}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x11, (uint8_t[]){0x03}, 1));
    panel->initialized = true;
    panel->sleeping = false;
    return EPD_OK;
}

static epd_result_t epd_prepare_ram_window(epd_ssd1619a_t *panel, uint8_t command,
                                           uint16_t x, uint16_t y,
                                           uint16_t width, uint16_t height)
{
    const uint16_t x_start = x / 8u;
    const uint16_t x_end = (uint16_t)((x + width) / 8u - 1u);
    const uint16_t y_end = (uint16_t)(y + height - 1u);
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x44,
                        (uint8_t[]){(uint8_t)x_start, (uint8_t)x_end}, 2));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x45,
                        (uint8_t[]){(uint8_t)y, (uint8_t)(y >> 8),
                                    (uint8_t)y_end, (uint8_t)(y_end >> 8)}, 4));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x4e,
                        (uint8_t[]){(uint8_t)x_start}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x4f,
                        (uint8_t[]){(uint8_t)y, (uint8_t)(y >> 8)}, 2));
    return epd_write_command(panel, command);
}

static epd_result_t epd_write_ram(epd_ssd1619a_t *panel, uint8_t command,
                                   const uint8_t *frame)
{
    EPD_RETURN_IF_ERROR(epd_prepare_ram_window(panel, command, 0, 0,
                                                EPD_MONO_WIDTH, EPD_MONO_HEIGHT));
    return panel->io.write_data(panel->io.context, frame, EPD_MONO_FRAME_BYTES) == 0
               ? EPD_OK : EPD_IO_ERROR;
}

static epd_result_t epd_write_ram_window(epd_ssd1619a_t *panel, uint8_t command,
                                         uint16_t x, uint16_t y,
                                         uint16_t width, uint16_t height,
                                         const uint8_t *frame)
{
    const size_t row_bytes = width / 8u;
    EPD_RETURN_IF_ERROR(epd_prepare_ram_window(panel, command, x, y,
                                                width, height));
    for (uint16_t row = 0; row < height; ++row) {
        const uint8_t *row_data = frame + (size_t)row * row_bytes;
        if (panel->io.write_data(panel->io.context, row_data, row_bytes) != 0) {
            return EPD_IO_ERROR;
        }
    }
    return EPD_OK;
}

static epd_result_t epd_write_ram_window_fill(epd_ssd1619a_t *panel, uint8_t command,
                                              uint16_t x, uint16_t y,
                                              uint16_t width, uint16_t height,
                                              uint8_t value)
{
    const size_t row_bytes = width / 8u;
    uint8_t row[EPD_MONO_BYTES_PER_ROW];
    memset(row, value, row_bytes);
    EPD_RETURN_IF_ERROR(epd_prepare_ram_window(panel, command, x, y,
                                                width, height));
    for (uint16_t line = 0; line < height; ++line) {
        if (panel->io.write_data(panel->io.context, row, row_bytes) != 0) {
            return EPD_IO_ERROR;
        }
    }
    return EPD_OK;
}

static epd_result_t epd_refresh(epd_ssd1619a_t *panel, uint8_t mode)
{
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x21, (uint8_t[]){0x00}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x22, &mode, 1));
    EPD_RETURN_IF_ERROR(epd_write_command(panel, 0x20));
    return epd_wait_ready(panel, EPD_BUSY_REFRESH_TIMEOUT_MS);
}

static epd_result_t epd_load_fast_lut(epd_ssd1619a_t *panel)
{
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x32, s_fast_lut, sizeof(s_fast_lut)));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3a, (uint8_t[]){0x1a}, 1));
    return epd_write_command_data(panel, 0x3b, (uint8_t[]){0x0b}, 1);
}

static epd_result_t epd_refresh_partial(epd_ssd1619a_t *panel)
{
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x21, (uint8_t[]){0x00}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x32,
                                                s_partial_lut,
                                                sizeof(s_partial_lut)));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3a, (uint8_t[]){0x21}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3b, (uint8_t[]){0x06}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x22, (uint8_t[]){0xc7}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command(panel, 0x20));
    return epd_wait_ready(panel, EPD_BUSY_REFRESH_TIMEOUT_MS);
}

static epd_result_t epd_show_mono_window_once(epd_ssd1619a_t *panel,
                                              uint16_t x, uint16_t y,
                                              uint16_t width, uint16_t height,
                                              const uint8_t *frame)
{
    EPD_RETURN_IF_ERROR(epd_write_ram_window(panel, 0x24, x, y, width, height,
                                             frame));
    EPD_RETURN_IF_ERROR(epd_refresh_partial(panel));
    EPD_RETURN_IF_ERROR(epd_write_ram_window(panel, 0x24, x, y, width, height,
                                             frame));
    return epd_write_ram_window(panel, 0x26, x, y, width, height, frame);
}

static epd_result_t epd_gray16_init(epd_ssd1619a_t *panel)
{
    if (panel->io.set_reset(panel->io.context, 0) != 0) return EPD_IO_ERROR;
    panel->io.delay_ms(panel->io.context, 10);
    if (panel->io.set_reset(panel->io.context, 1) != 0) return EPD_IO_ERROR;
    EPD_RETURN_IF_ERROR(epd_wait_ready(panel, EPD_BUSY_SHORT_TIMEOUT_MS));

    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x74, (uint8_t[]){0x54}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x7e, (uint8_t[]){0x3b}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x01,
                        (uint8_t[]){0x2b, 0x01, 0x00}, 3));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x0c,
                        (uint8_t[]){0x8b, 0x9c, 0xd6, 0x0f}, 4));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3a, (uint8_t[]){0x09}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3b, (uint8_t[]){0x03}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3c, (uint8_t[]){0x03}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x11, (uint8_t[]){0x01}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x2c, (uint8_t[]){0x00}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x37,
                        (uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x80}, 5));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x21, (uint8_t[]){0x40}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x22, (uint8_t[]){0xc7}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x21, (uint8_t[]){0x00}, 1));
    return epd_write_command_data(panel, 0x32, s_gray16_lut, sizeof(s_gray16_lut));
}

static epd_result_t epd_gray16_write_frame(epd_ssd1619a_t *panel, const uint8_t *frame)
{
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x44, (uint8_t[]){0x00, 0x31}, 2));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x45,
                        (uint8_t[]){0x2b, 0x01, 0x00, 0x00}, 4));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x4e, (uint8_t[]){0x00}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x4f, (uint8_t[]){0x2b, 0x01}, 2));
    return epd_write_command_data(panel, 0x24, frame, EPD_MONO_FRAME_BYTES);
}

epd_result_t epd_ssd1619a_init(epd_ssd1619a_t *panel, const epd_io_t *io)
{
    if (panel == NULL || io == NULL || io->write_command == NULL ||
        io->write_data == NULL || io->set_reset == NULL ||
        io->read_busy == NULL || io->delay_ms == NULL ||
        (io->write_data_start == NULL) != (io->write_data_poll == NULL) ||
        (io->write_data_start != NULL && io->write_data_abort == NULL)) {
        return EPD_INVALID_ARG;
    }
    panel->io = *io;
    panel->initialized = false;
    panel->sleeping = false;
    panel->baseline_valid = false;
    return EPD_OK;
}

epd_result_t epd_ssd1619a_show_mono(epd_ssd1619a_t *panel,
                                    const uint8_t *frame, size_t frame_size,
                                    uint8_t *scratch, size_t scratch_size)
{
    if (panel == NULL || frame == NULL || scratch == NULL ||
        frame_size != EPD_MONO_FRAME_BYTES || scratch_size < EPD_MONO_FRAME_BYTES) {
        return EPD_INVALID_ARG;
    }
    if (epd_buffers_overlap(frame, frame_size, scratch, EPD_MONO_FRAME_BYTES)) {
        return EPD_INVALID_ARG;
    }
    panel->baseline_valid = false;
    memset(scratch, 0xff, EPD_MONO_FRAME_BYTES);
    EPD_RETURN_IF_ERROR(epd_controller_init(panel));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x24, scratch));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x26, scratch));
    /* Clear RAM only; activate after the target frame has been written. */
    EPD_RETURN_IF_ERROR(epd_load_fast_lut(panel));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x24, frame));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x26, scratch));
    EPD_RETURN_IF_ERROR(epd_refresh(panel, 0xf7));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x26, frame));
    panel->baseline_valid = true;
    return EPD_OK;
}

epd_result_t epd_ssd1619a_sleep(epd_ssd1619a_t *panel)
{
    if (panel == NULL || !panel->initialized) return EPD_INVALID_ARG;
    const epd_result_t result = epd_write_command_data(panel, 0x10, (uint8_t[]){0x01}, 1);
    if (result != EPD_OK) {
        panel->baseline_valid = false;
        return result;
    }
    panel->initialized = false;
    panel->sleeping = true;
    return EPD_OK;
}

epd_result_t epd_ssd1619a_show_mono_window(epd_ssd1619a_t *panel,
                                           uint16_t x, uint16_t y,
                                           uint16_t width, uint16_t height,
                                           const uint8_t *frame, size_t frame_size)
{
    if (panel == NULL || frame == NULL || width == 0 || height == 0 ||
        (x % 8u) != 0 || (width % 8u) != 0 ||
        (uint32_t)x + width > EPD_MONO_WIDTH ||
        (uint32_t)y + height > EPD_MONO_HEIGHT ||
        frame_size != (size_t)(width / 8u) * height) {
        return EPD_INVALID_ARG;
    }
    if (!panel->baseline_valid || !panel->initialized) {
        return EPD_INVALID_ARG;
    }
    /* 先作废：中途失败时屏上内容就不再可信，下次必须先回送或全刷。 */
    panel->baseline_valid = false;
    EPD_RETURN_IF_ERROR(epd_show_mono_window_once(panel, x, y, width, height, frame));
    panel->baseline_valid = true;
    return EPD_OK;
}

epd_result_t epd_ssd1619a_show_full_once(epd_ssd1619a_t *panel,
                                         const uint8_t *frame, size_t frame_size)
{
    if (panel == NULL || frame == NULL || frame_size != EPD_MONO_FRAME_BYTES) {
        return EPD_INVALID_ARG;
    }
    if (!panel->baseline_valid || !panel->initialized) {
        return EPD_INVALID_ARG;
    }
    /* 先作废：中途失败时屏上内容就不再可信，下次必须先回送或全刷。 */
    panel->baseline_valid = false;
    /* 0x24 换成新画面，0x26 原样留着屏上旧画面；0x22 的 bit4 让 IC 重新从
       OTP 载入整幅波形，所以这一遍就是全刷波形，不需要先铺白底。 */
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x24u, frame));
    EPD_RETURN_IF_ERROR(epd_refresh(panel, 0xf7u));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x24u, frame));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x26u, frame));
    panel->baseline_valid = true;
    return EPD_OK;
}

epd_result_t epd_ssd1619a_show_gray16(epd_ssd1619a_t *panel,
                                      const uint8_t *levels, size_t levels_size,
                                      uint8_t *scratch, size_t scratch_size)
{
    if (panel == NULL || levels == NULL || scratch == NULL ||
        scratch_size < EPD_MONO_FRAME_BYTES || levels_size != EPD_MONO_GRAY16_BYTES) {
        return EPD_INVALID_ARG;
    }
    if (epd_buffers_overlap(levels, levels_size, scratch, EPD_MONO_FRAME_BYTES)) {
        return EPD_INVALID_ARG;
    }
    panel->baseline_valid = false;
    memset(scratch, 0xff, EPD_MONO_FRAME_BYTES);
    EPD_RETURN_IF_ERROR(epd_controller_init(panel));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x24, scratch));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x26, scratch));
    EPD_RETURN_IF_ERROR(epd_refresh(panel, 0xf7));
    EPD_RETURN_IF_ERROR(epd_gray16_init(panel));

    for (uint8_t pass = 1; pass <= 15; ++pass) {
        epd_fill_gray16_image_pass(scratch, EPD_MONO_FRAME_BYTES,
                                   levels, levels_size, pass);
        EPD_RETURN_IF_ERROR(epd_gray16_write_frame(panel, scratch));
        EPD_RETURN_IF_ERROR(epd_write_command(panel, 0x20));
        EPD_RETURN_IF_ERROR(epd_wait_ready(panel, EPD_BUSY_REFRESH_TIMEOUT_MS));
        EPD_RETURN_IF_ERROR(epd_gray16_write_frame(panel, scratch));
    }
    return epd_ssd1619a_sleep(panel);
}

static epd_result_t epd_start_refresh_no_wait(epd_ssd1619a_t *panel, uint8_t mode)
{
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x21, (uint8_t[]){0x00}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x22, &mode, 1));
    return epd_write_command(panel, 0x20);
}

static epd_result_t epd_start_refresh_partial_no_wait(epd_ssd1619a_t *panel)
{
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x21, (uint8_t[]){0x00}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x32, s_partial_lut, sizeof(s_partial_lut)));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3a, (uint8_t[]){0x21}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x3b, (uint8_t[]){0x06}, 1));
    EPD_RETURN_IF_ERROR(epd_write_command_data(panel, 0x22, (uint8_t[]){0xc7}, 1));
    return epd_write_command(panel, 0x20);
}

static epd_result_t epd_job_wait_busy(epd_ssd1619a_job_t *job, uint32_t timeout_ms);

/* Reset timing belongs to the job state machine. Keeping the two 10 ms waits
   here would block TMOS in the caller's main loop even though the rest of the
   panel transfer is asynchronous. */
static epd_result_t epd_job_reset_step(epd_ssd1619a_job_t *job, uint16_t next_step)
{
    epd_ssd1619a_t *panel = job->panel;
    const uint32_t now = panel->io.now_ms(panel->io.context);
    if (job->reset_phase == 0u) {
        if (panel->io.set_reset(panel->io.context, 0) != 0) return EPD_IO_ERROR;
        job->reset_phase = 1u;
        job->wait_until_ms = now + 10u;
        return EPD_BUSY;
    }
    if ((int32_t)(now - job->wait_until_ms) < 0) return EPD_BUSY;
    if (job->reset_phase == 1u) {
        if (panel->io.set_reset(panel->io.context, 1) != 0) return EPD_IO_ERROR;
        job->reset_phase = 2u;
        job->wait_until_ms = now + 10u;
        return EPD_BUSY;
    }
    if (job->reset_phase == 2u) {
        job->reset_phase = 0u;
        job->wait_until_ms = 0u;
        job->step = next_step;
        return EPD_BUSY;
    }
    return EPD_INVALID_ARG;
}

static epd_result_t epd_job_wake_async(epd_ssd1619a_job_t *job)
{
    epd_ssd1619a_t *panel = job->panel;
    epd_result_t result;

    switch (job->step) {
    case 0:
        return epd_job_reset_step(job, 1u);
    case 1:
        result = epd_job_wait_busy(job, EPD_BUSY_SHORT_TIMEOUT_MS);
        if (result == EPD_OK) job->step = 2u;
        return result == EPD_OK ? EPD_BUSY : result;
    case 2:
        result = epd_write_command(panel, 0x12u);
        if (result == EPD_OK) job->step = 3u;
        return result == EPD_OK ? EPD_BUSY : result;
    case 3:
        result = epd_job_wait_busy(job, EPD_BUSY_SHORT_TIMEOUT_MS);
        if (result == EPD_OK) job->step = 4u;
        return result == EPD_OK ? EPD_BUSY : result;
    case 4:
        result = epd_write_command_data(panel, 0x01u,
                                         (uint8_t[]){0x2b, 0x01, 0x00}, 3u);
        if (result == EPD_OK) result = epd_write_command_data(panel, 0x3cu,
                                         (uint8_t[]){0x01}, 1u);
        if (result == EPD_OK) result = epd_write_command_data(panel, 0x18u,
                                         (uint8_t[]){0x80}, 1u);
        if (result == EPD_OK) result = epd_write_command_data(panel, 0x11u,
                                         (uint8_t[]){0x03}, 1u);
        if (result == EPD_OK) {
            panel->initialized = true;
            panel->sleeping = false;
            job->wake = false;
            job->step = 0u;
        }
        return result == EPD_OK ? EPD_BUSY : result;
    default:
        return EPD_INVALID_ARG;
    }
}

static epd_result_t epd_job_wait_busy(epd_ssd1619a_job_t *job, uint32_t timeout_ms)
{
    const int busy = job->panel->io.read_busy(job->panel->io.context);
    if (busy < 0) return EPD_IO_ERROR;
    if (busy == 0) {
        job->wait_until_ms = 0u;
        return EPD_OK;
    }
    const uint32_t now = job->panel->io.now_ms(job->panel->io.context);
    if (job->wait_until_ms == 0u) job->wait_until_ms = now + timeout_ms;
    if ((int32_t)(now - job->wait_until_ms) >= 0) return EPD_TIMEOUT;
    return EPD_BUSY;
}

static epd_result_t epd_job_transfer(epd_ssd1619a_job_t *job,
                                     const uint8_t *data, size_t length)
{
    int result;

    if (job->data_pending == 0u) {
        result = job->panel->io.write_data_start(job->panel->io.context,
                                                  data, length);
        if (result != 0) {
            job->panel->io.write_data_abort(job->panel->io.context);
            return EPD_IO_ERROR;
        }
        job->data_wait_until_ms = job->panel->io.now_ms(job->panel->io.context) +
                                  EPD_DATA_TRANSFER_TIMEOUT_MS;
        job->data_pending = 1u;
        return EPD_BUSY;
    }

    if ((int32_t)(job->panel->io.now_ms(job->panel->io.context) -
                  job->data_wait_until_ms) >= 0) {
        job->panel->io.write_data_abort(job->panel->io.context);
        return EPD_TIMEOUT;
    }

    result = job->panel->io.write_data_poll(job->panel->io.context);
    if (result < 0) {
        job->panel->io.write_data_abort(job->panel->io.context);
        return EPD_IO_ERROR;
    }
    if (result != 0) {
        if ((int32_t)(job->panel->io.now_ms(job->panel->io.context) -
                      job->data_wait_until_ms) >= 0) {
            job->panel->io.write_data_abort(job->panel->io.context);
            return EPD_TIMEOUT;
        }
        return EPD_BUSY;
    }
    job->data_pending = 0u;
    job->data_wait_until_ms = 0u;
    return EPD_OK;
}

/* 把一个 RAM 写作业推进一步：先按 job 的窗口设好地址，再把 data 分段送完。 */
static epd_result_t epd_job_write_step(epd_ssd1619a_job_t *job,
                                       uint8_t command, const uint8_t *data,
                                       size_t length, uint16_t next_step)
{
    epd_result_t result;

    if (job->data_pending == 0u) {
        result = epd_prepare_ram_window(job->panel, command, job->x, job->y,
                                        job->width, job->height);
        if (result != EPD_OK) return result;
    }
    result = epd_job_transfer(job, data, length);
    if (result == EPD_OK) {
        job->step = next_step;
        return EPD_BUSY;
    }
    return result;
}

static epd_result_t epd_job_frame_step(epd_ssd1619a_job_t *job,
                                       uint8_t command, uint16_t next_step)
{
    return epd_job_write_step(job, command, job->frame, job->frame_size, next_step);
}

static epd_result_t epd_job_fill_step(epd_ssd1619a_job_t *job,
                                      uint8_t command, uint8_t value,
                                      uint16_t next_step)
{
    const size_t row_bytes = job->width / 8u;
    epd_result_t result;

    if (job->data_pending == 0u && job->row == 0u) {
        result = epd_prepare_ram_window(job->panel, command, job->x, job->y,
                                        job->width, job->height);
        if (result != EPD_OK) return result;
        memset(job->fill_row, value, row_bytes);
    }
    result = epd_job_transfer(job, job->fill_row, row_bytes);
    if (result != EPD_OK) return result;
    job->row++;
    if (job->row == job->height) {
        job->row = 0u;
        job->step = next_step;
    }
    return EPD_BUSY;
}

static epd_result_t epd_job_restore_step(epd_ssd1619a_job_t *job,
                                         uint8_t command, uint16_t next_step)
{
    return epd_job_write_step(job, command, job->previous,
                              EPD_MONO_FRAME_BYTES, next_step);
}

static epd_result_t epd_ssd1619a_job_step_async(epd_ssd1619a_job_t *job)
{
    epd_ssd1619a_t *panel = job->panel;
    epd_result_t result;

    if (job->restore) {
        switch (job->step) {
        case 0:
            return epd_job_restore_step(job, 0x24u, 1u);
        case 1:
            return epd_job_restore_step(job, 0x26u, 2u);
        case 2:
            /* 两个 plane 已经和屏上画面一致。这里故意不回睡：紧接着要拿它局刷。 */
            panel->baseline_valid = true;
            job->state = EPD_JOB_DONE;
            return EPD_OK;
        default:
            return EPD_INVALID_ARG;
        }
    }

    if (!job->window) {
        switch (job->step) {
        case 0:
            return epd_job_reset_step(job, 1u);
        case 1:
            result = epd_job_wait_busy(job, EPD_BUSY_SHORT_TIMEOUT_MS);
            if (result == EPD_OK) job->step = 2u;
            return result == EPD_OK ? EPD_BUSY : result;
        case 2:
            result = epd_write_command(panel, 0x12);
            if (result == EPD_OK) job->step = 3u;
            return result == EPD_OK ? EPD_BUSY : result;
        case 3:
            result = epd_job_wait_busy(job, EPD_BUSY_SHORT_TIMEOUT_MS);
            if (result == EPD_OK) job->step = 4u;
            return result == EPD_OK ? EPD_BUSY : result;
        case 4:
            result = epd_write_command_data(panel, 0x01,
                                             (uint8_t[]){0x2b, 0x01, 0x00}, 3u);
            if (result == EPD_OK) result = epd_write_command_data(panel, 0x3c,
                                             (uint8_t[]){0x01}, 1u);
            if (result == EPD_OK) result = epd_write_command_data(panel, 0x18,
                                             (uint8_t[]){0x80}, 1u);
            if (result == EPD_OK) result = epd_write_command_data(panel, 0x11,
                                             (uint8_t[]){0x03}, 1u);
            if (result == EPD_OK) {
                job->x = 0u;
                job->y = 0u;
                job->width = EPD_MONO_WIDTH;
                job->height = EPD_MONO_HEIGHT;
                job->row = 0u;
                job->step = 5u;
            }
            return result == EPD_OK ? EPD_BUSY : result;
        case 5:
            result = epd_job_fill_step(job, 0x24u, 0xffu, 6u);
            return result;
        case 6:
            result = epd_job_fill_step(job, 0x26u, 0xffu, 7u);
            return result;
        case 7:
            result = epd_load_fast_lut(panel);
            if (result == EPD_OK) job->step = 8u;
            return result == EPD_OK ? EPD_BUSY : result;
        case 8:
            result = epd_job_frame_step(job, 0x24u, 9u);
            return result;
        case 9:
            result = epd_job_fill_step(job, 0x26u, 0xffu, 10u);
            return result;
        case 10:
            result = epd_start_refresh_no_wait(panel, 0xf7u);
            if (result == EPD_OK) job->step = 11u;
            return result == EPD_OK ? EPD_BUSY : result;
        case 11:
            result = epd_job_wait_busy(job, EPD_BUSY_REFRESH_TIMEOUT_MS);
            if (result == EPD_OK) job->step = 12u;
            return result == EPD_OK ? EPD_BUSY : result;
        case 12:
            result = epd_job_frame_step(job, 0x26u, 13u);
            return result;
        case 13:
            result = epd_write_command_data(panel, 0x10u, (uint8_t[]){0x01u}, 1u);
            if (result == EPD_OK) {
                panel->initialized = false;
                panel->sleeping = true;
                job->state = EPD_JOB_DONE;
            }
            return result;
        default:
            return EPD_INVALID_ARG;
        }
    }

    switch (job->step) {
    case 0:
        return epd_job_frame_step(job, 0x24u, 1u);
    case 1:
        /* 全刷一遍就够：0xf7 的 bit4 让 IC 重新从 OTP 载入整幅波形，
           局刷则用上一次 0x32 写进寄存器的局部 LUT（0xc7 不重载）。 */
        result = job->full_waveform
            ? epd_start_refresh_no_wait(panel, 0xf7u)
            : epd_start_refresh_partial_no_wait(panel);
        if (result == EPD_OK) job->step = 2u;
        return result == EPD_OK ? EPD_BUSY : result;
    case 2:
        result = epd_job_wait_busy(job, EPD_BUSY_REFRESH_TIMEOUT_MS);
        if (result == EPD_OK) job->step = 3u;
        return result == EPD_OK ? EPD_BUSY : result;
    case 3:
        return epd_job_frame_step(job, 0x24u, 4u);
    case 4:
        return epd_job_frame_step(job, 0x26u, 5u);
    case 5:
        result = epd_write_command_data(panel, 0x10u, (uint8_t[]){0x01u}, 1u);
        if (result == EPD_OK) {
            panel->initialized = false;
            panel->sleeping = true;
            job->state = EPD_JOB_DONE;
        }
        return result;
    default:
        return EPD_INVALID_ARG;
    }
}

static epd_result_t epd_job_begin(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                  bool window, uint16_t x, uint16_t y,
                                  uint16_t width, uint16_t height,
                                  const uint8_t *frame, size_t frame_size)
{
    if (job == NULL || panel == NULL || frame == NULL || panel->io.now_ms == NULL) {
        return EPD_INVALID_ARG;
    }
    if (job->state == EPD_JOB_RUNNING) return EPD_BUSY;
    if (width == 0u || height == 0u || (x % 8u) != 0u || (width % 8u) != 0u ||
        (uint32_t)x + width > EPD_MONO_WIDTH || (uint32_t)y + height > EPD_MONO_HEIGHT ||
        frame_size != (size_t)(width / 8u) * height ||
        (window && (!panel->baseline_valid || !panel->initialized))) {
        return EPD_INVALID_ARG;
    }
    job->panel = panel;
    job->state = EPD_JOB_RUNNING;
    job->step = 0u;
    job->window = window;
    job->x = x;
    job->y = y;
    job->width = width;
    job->height = height;
    job->frame = frame;
    job->previous = NULL;
    job->frame_size = frame_size;
    job->wait_until_ms = 0u;
    job->data_wait_until_ms = 0u;
    job->row = 0u;
    job->data_pending = 0u;
    job->wake = false;
    job->restore = false;
    job->reset_phase = 0u;
    job->full_waveform = false;
    panel->baseline_valid = false;
    if (!window) {
        panel->initialized = false;
        panel->sleeping = false;
    }
    return EPD_OK;
}

epd_result_t epd_ssd1619a_job_full(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                   const uint8_t *frame, size_t frame_size)
{
    if (frame_size != EPD_MONO_FRAME_BYTES) return EPD_INVALID_ARG;
    return epd_job_begin(job, panel, false, 0u, 0u, EPD_MONO_WIDTH, EPD_MONO_HEIGHT,
                         frame, frame_size);
}

epd_result_t epd_ssd1619a_job_window(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                     uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                                     const uint8_t *frame, size_t frame_size)
{
    return epd_job_begin(job, panel, true, x, y, width, height, frame, frame_size);
}

epd_result_t epd_ssd1619a_job_full_once(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                        const uint8_t *frame, size_t frame_size)
{
    const epd_result_t result = epd_job_begin(job, panel, true, 0u, 0u,
                                              EPD_MONO_WIDTH, EPD_MONO_HEIGHT,
                                              frame, frame_size);
    if (result == EPD_OK) job->full_waveform = true;
    return result;
}

bool epd_ssd1619a_needs_restore(const epd_ssd1619a_t *panel)
{
    return panel == NULL || !panel->initialized;
}

epd_result_t epd_ssd1619a_job_restore(epd_ssd1619a_job_t *job, epd_ssd1619a_t *panel,
                                      const uint8_t *previous, size_t previous_size)
{
    if (job == NULL || panel == NULL || previous == NULL ||
        previous_size != EPD_MONO_FRAME_BYTES || panel->io.now_ms == NULL) {
        return EPD_INVALID_ARG;
    }
    if (job->state == EPD_JOB_RUNNING) return EPD_BUSY;
    job->panel = panel;
    job->x = 0u;
    job->y = 0u;
    job->width = EPD_MONO_WIDTH;
    job->height = EPD_MONO_HEIGHT;
    job->frame = previous;
    job->previous = previous;
    job->frame_size = EPD_MONO_FRAME_BYTES;
    job->wait_until_ms = 0u;
    job->data_wait_until_ms = 0u;
    job->row = 0u;
    job->data_pending = 0u;
    job->reset_phase = 0u;
    job->restore = true;
    job->window = false;
    if (panel->initialized) {
        /* 控制器没睡过：RAM 还在，一个字节也不用发。 */
        job->wake = false;
        job->step = 0u;
        job->state = EPD_JOB_DONE;
        return EPD_OK;
    }
    job->wake = true;
    job->step = 0u;
    job->state = EPD_JOB_RUNNING;
    panel->baseline_valid = false;
    return EPD_OK;
}

epd_result_t epd_ssd1619a_restore(epd_ssd1619a_t *panel,
                                  const uint8_t *previous, size_t previous_size)
{
    if (panel == NULL || previous == NULL ||
        previous_size != EPD_MONO_FRAME_BYTES) {
        return EPD_INVALID_ARG;
    }
    if (panel->initialized) return EPD_OK; /* RAM 还在：一个字节也不用发 */
    panel->baseline_valid = false;
    EPD_RETURN_IF_ERROR(epd_controller_init(panel));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x24, previous));
    EPD_RETURN_IF_ERROR(epd_write_ram(panel, 0x26, previous));
    panel->baseline_valid = true;
    return EPD_OK;
}

static epd_result_t epd_job_step_impl(epd_ssd1619a_job_t *job)
{
    epd_result_t result = EPD_INVALID_ARG;
    epd_ssd1619a_t *panel;
    if (job == NULL || job->panel == NULL) return EPD_INVALID_ARG;
    if (job->state == EPD_JOB_IDLE) return EPD_INVALID_ARG;
    if (job->state == EPD_JOB_DONE) return EPD_OK;
    panel = job->panel;

    if (job->wake) return epd_job_wake_async(job);

    if (panel->io.write_data_start != NULL && panel->io.write_data_poll != NULL) {
        result = epd_ssd1619a_job_step_async(job);
        if (result != EPD_OK && result != EPD_BUSY) job->state = EPD_JOB_DONE;
        return result;
    }

    if (job->restore) {
        switch (job->step) {
        case 0:
            result = epd_write_ram(panel, 0x24u, job->previous);
            if (result == EPD_OK) result = epd_write_ram(panel, 0x26u, job->previous);
            if (result == EPD_OK) {
                panel->baseline_valid = true;
                job->state = EPD_JOB_DONE;
            }
            break;
        default:
            break;
        }
    } else if (!job->window) {
        switch (job->step) {
        case 0:
            /* Keep the no-DMA compatibility path cooperative too.  The
               reset timing must advance through the same update call as the
               DMA path; a blocking pair of delay_ms(10) calls would stall
               the BLE scheduler for roughly 20 ms. */
            result = epd_job_reset_step(job, 1u);
            if (result == EPD_BUSY) return EPD_BUSY;
            break;
        case 1:
            result = epd_job_wait_busy(job, EPD_BUSY_SHORT_TIMEOUT_MS);
            if (result == EPD_OK) {
                result = epd_write_command(panel, 0x12);
                if (result == EPD_OK) job->step = 2u;
            }
            if (result == EPD_BUSY) return EPD_BUSY;
            break;
        case 2:
            result = epd_job_wait_busy(job, EPD_BUSY_SHORT_TIMEOUT_MS);
            if (result == EPD_OK) {
                result = epd_write_command_data(panel, 0x01, (uint8_t[]){0x2b, 0x01, 0x00}, 3);
                if (result == EPD_OK) result = epd_write_command_data(panel, 0x3c, (uint8_t[]){0x01}, 1);
                if (result == EPD_OK) result = epd_write_command_data(panel, 0x18, (uint8_t[]){0x80}, 1);
                if (result == EPD_OK) result = epd_write_command_data(panel, 0x11, (uint8_t[]){0x03}, 1);
                if (result == EPD_OK) result = epd_write_ram_window_fill(panel, 0x24, 0, 0, EPD_MONO_WIDTH, EPD_MONO_HEIGHT, 0xff);
                if (result == EPD_OK) result = epd_write_ram_window_fill(panel, 0x26, 0, 0, EPD_MONO_WIDTH, EPD_MONO_HEIGHT, 0xff);
                if (result == EPD_OK) job->step = 3u;
            }
            if (result == EPD_BUSY) return EPD_BUSY;
            break;
        case 3:
            result = epd_load_fast_lut(panel);
            if (result == EPD_OK) result = epd_write_ram(panel, 0x24, job->frame);
            if (result == EPD_OK) result = epd_write_ram_window_fill(panel, 0x26, 0, 0, EPD_MONO_WIDTH, EPD_MONO_HEIGHT, 0xff);
            if (result == EPD_OK) result = epd_start_refresh_no_wait(panel, 0xf7);
            if (result == EPD_OK) job->step = 4u;
            break;
        case 4:
            result = epd_job_wait_busy(job, EPD_BUSY_REFRESH_TIMEOUT_MS);
            if (result == EPD_OK) {
                result = epd_write_ram(panel, 0x26, job->frame);
                if (result == EPD_OK) job->step = 5u;
            }
            if (result == EPD_BUSY) return EPD_BUSY;
            break;
        case 5:
            result = epd_write_command_data(panel, 0x10u, (uint8_t[]){0x01u}, 1u);
            if (result == EPD_OK) {
                panel->initialized = false;
                panel->sleeping = true;
                job->state = EPD_JOB_DONE;
            }
            break;
        default:
            break;
        }
    } else {
        switch (job->step) {
        case 0:
            result = epd_write_ram_window(panel, 0x24, job->x, job->y, job->width, job->height, job->frame);
            if (result == EPD_OK) {
                result = job->full_waveform
                    ? epd_start_refresh_no_wait(panel, 0xf7)
                    : epd_start_refresh_partial_no_wait(panel);
            }
            if (result == EPD_OK) job->step = 1u;
            break;
        case 1:
            result = epd_job_wait_busy(job, EPD_BUSY_REFRESH_TIMEOUT_MS);
            if (result == EPD_OK) {
                result = epd_write_ram_window(panel, 0x24, job->x, job->y, job->width, job->height, job->frame);
                if (result == EPD_OK) result = epd_write_ram_window(panel, 0x26, job->x, job->y, job->width, job->height, job->frame);
                if (result == EPD_OK) job->step = 2u;
            }
            if (result == EPD_BUSY) return EPD_BUSY;
            break;
        case 2:
            result = epd_write_command_data(panel, 0x10u, (uint8_t[]){0x01u}, 1u);
            if (result == EPD_OK) {
                panel->initialized = false;
                panel->sleeping = true;
                job->state = EPD_JOB_DONE;
            }
            break;
        default:
            break;
        }
    }
    if (result == EPD_OK && job->state == EPD_JOB_RUNNING) return EPD_BUSY;
    if (result != EPD_OK) job->state = EPD_JOB_DONE;
    return result;
}

epd_result_t epd_ssd1619a_job_step(epd_ssd1619a_job_t *job)
{
    if (job == NULL || job->panel == NULL || job->state == EPD_JOB_IDLE) {
        return EPD_INVALID_ARG;
    }
    if (job->state == EPD_JOB_DONE) return EPD_OK;
    const epd_result_t result = epd_job_step_impl(job);
    if (result == EPD_OK && job->state == EPD_JOB_DONE) {
        /* 画面留在调用方那里，控制器 plane 与它一致。 */
        job->panel->baseline_valid = true;
    } else if (result != EPD_OK && result != EPD_BUSY) {
        job->panel->baseline_valid = false;
        job->state = EPD_JOB_DONE;
    }
    return result;
}

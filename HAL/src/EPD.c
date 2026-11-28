#include "EPD.h"

#include <stddef.h>
#include <stdint.h>

#include "CH58x_common.h"
#include "CH58x_gpio.h"
#include "CH58x_spi.h"
#include "CONFIG.h"

#define EPD_PIN_SCLK GPIO_Pin_13
#define EPD_PIN_MOSI GPIO_Pin_14
#define EPD_PIN_CS GPIO_Pin_12
#define EPD_PIN_DC GPIO_Pin_4
#define EPD_PIN_RST GPIO_Pin_15
#define EPD_PIN_BUSY GPIO_Pin_5
/* SPI0 时钟 = Tsys / 分频 = 24MHz / 分频；6 分频为 4MHz。 */
#define EPD_SPI_CLOCK_DIV 6u
#define EPD_SPI_MAX_TRANSFER 4092u

static epd_ssd1619a_t s_panel;
static epd_ssd1619a_job_t s_job;
static uint8_t s_ready;
static volatile uint8_t s_dma_done;
static volatile uint8_t s_dma_active;
static const uint8_t *s_dma_data;
static size_t s_dma_length;
static size_t s_dma_offset;

static void epd_busy_wake(void)
{
    GPIOA_ModeCfg(EPD_PIN_BUSY, GPIO_ModeIN_PU);
}

static void epd_busy_sleep(void)
{
    GPIOA_ModeCfg(EPD_PIN_BUSY, GPIO_ModeIN_Floating);
}

__HIGH_CODE static void epd_spi_finish_dma(void)
{
    R8_SPI0_INT_FLAG = RB_SPI_IF_CNT_END | RB_SPI_IF_DMA_END;
    R8_SPI0_CTRL_CFG &= (uint8_t)~RB_SPI_DMA_ENABLE;
    SPI0_ITCfg(DISABLE, SPI0_IT_CNT_END);
    PFIC_DisableIRQ(SPI0_IRQn);
    s_dma_done = 1u;
}

__INTERRUPT __HIGH_CODE void SPI0_IRQHandler(void)
{
    const uint8_t flags = R8_SPI0_INT_FLAG;
    if ((flags & RB_SPI_IF_CNT_END) != 0u) {
        epd_spi_finish_dma();
    }
}

static int epd_spi_write(void *context, const uint8_t *data, size_t length, int dc_level)
{
    size_t offset = 0;
    (void)context;
    if (data == NULL && length != 0u) return -1;

    if (dc_level != 0) GPIOA_SetBits(EPD_PIN_DC);
    else GPIOA_ResetBits(EPD_PIN_DC);
    GPIOA_ResetBits(EPD_PIN_CS);
    while (offset < length) {
        const size_t remaining = length - offset;
        const uint16_t chunk = remaining > EPD_SPI_MAX_TRANSFER ?
            EPD_SPI_MAX_TRANSFER : (uint16_t)remaining;
        SPI0_MasterTrans((uint8_t *)&data[offset], chunk);
        offset += chunk;
    }
    GPIOA_SetBits(EPD_PIN_CS);
    return 0;
}

static int epd_spi_start_chunk(void)
{
    const size_t remaining = s_dma_length - s_dma_offset;
    const uint16_t chunk = remaining > EPD_SPI_MAX_TRANSFER ?
        EPD_SPI_MAX_TRANSFER : (uint16_t)remaining;
    const uint8_t *data = s_dma_data + s_dma_offset;

    if (chunk == 0u || (((uintptr_t)data) & 3u) != 0u) return -1;
    R32_SPI0_DMA_BEG = (uint32_t)data;
    R32_SPI0_DMA_END = (uint32_t)(data + chunk);
    R16_SPI0_TOTAL_CNT = chunk;
    R8_SPI0_INT_FLAG = RB_SPI_IF_CNT_END | RB_SPI_IF_DMA_END;
    s_dma_done = 0u;
    R8_SPI0_CTRL_CFG |= RB_SPI_DMA_ENABLE;
    SPI0_ITCfg(ENABLE, SPI0_IT_CNT_END);
    PFIC_EnableIRQ(SPI0_IRQn);
    s_dma_offset += chunk;
    return 0;
}

static int epd_write_data_start(void *context, const uint8_t *data, size_t length)
{
    (void)context;
    if (data == NULL || length == 0u || s_dma_active != 0u) return -1;
    if (((uintptr_t)data & 3u) != 0u) return -1;
    GPIOA_SetBits(EPD_PIN_DC);
    GPIOA_ResetBits(EPD_PIN_CS);
    s_dma_data = data;
    s_dma_length = length;
    s_dma_offset = 0u;
    s_dma_active = 1u;
    if (epd_spi_start_chunk() != 0) {
        s_dma_active = 0u;
        GPIOA_SetBits(EPD_PIN_CS);
        return -1;
    }
    return 0;
}

static int epd_write_data_poll(void *context)
{
    (void)context;
    if (s_dma_active == 0u) return -1;
    if (s_dma_done == 0u &&
        (R8_SPI0_INT_FLAG & RB_SPI_IF_CNT_END) != 0u) {
        epd_spi_finish_dma();
    }
    if (s_dma_done == 0u) return 1;
    if (s_dma_offset < s_dma_length) {
        if (epd_spi_start_chunk() != 0) {
            s_dma_active = 0u;
            GPIOA_SetBits(EPD_PIN_CS);
            return -1;
        }
        return 1;
    }
    s_dma_active = 0u;
    GPIOA_SetBits(EPD_PIN_CS);
    return 0;
}

static void epd_write_data_abort(void *context)
{
    (void)context;
    R8_SPI0_CTRL_CFG &= (uint8_t)~RB_SPI_DMA_ENABLE;
    R8_SPI0_INT_FLAG = RB_SPI_IF_CNT_END | RB_SPI_IF_DMA_END;
    SPI0_ITCfg(DISABLE, SPI0_IT_CNT_END);
    PFIC_DisableIRQ(SPI0_IRQn);
    s_dma_active = 0u;
    s_dma_done = 0u;
    GPIOA_SetBits(EPD_PIN_CS);
}

static int epd_write_command(void *context, uint8_t command)
{
    return epd_spi_write(context, &command, 1u, 0);
}

static int epd_write_data(void *context, const uint8_t *data, size_t length)
{
    return epd_spi_write(context, data, length, 1);
}

static int epd_set_reset(void *context, int level)
{
    (void)context;
    if (level != 0) GPIOA_SetBits(EPD_PIN_RST);
    else GPIOA_ResetBits(EPD_PIN_RST);
    return 0;
}

static int epd_read_busy(void *context)
{
    (void)context;
    return GPIOA_ReadPortPin(EPD_PIN_BUSY) ? 1 : 0;
}

/* 只有未使用的 gray16 / 屏休眠路径会用到阻塞延时；刷屏用 now_ms + 轮询 */
static void epd_delay_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    while (milliseconds > 0u) {
        const uint16_t delay = milliseconds > 65535u ? 65535u : (uint16_t)milliseconds;
        DelayMs(delay);
        milliseconds -= delay;
    }
}

static uint32_t epd_now_ms(void *context)
{
    const uint32_t units = TMOS_GetSystemClock();
    (void)context;
    /* TMOS 时钟 625us 一格：先除后乘，避免 *5 之后溢出 */
    return (units / 8u) * 5u + ((units % 8u) * 5u) / 8u;
}

epd_result_t EPD_Init(void)
{
    const epd_io_t io = {
        .context = NULL,
        .write_command = epd_write_command,
        .write_data = epd_write_data,
        .set_reset = epd_set_reset,
        .read_busy = epd_read_busy,
        .delay_ms = epd_delay_ms,
        .now_ms = epd_now_ms,
        .write_data_start = epd_write_data_start,
        .write_data_poll = epd_write_data_poll,
        .write_data_abort = epd_write_data_abort,
    };

    if (s_ready) {
        epd_busy_wake();
        return EPD_OK;
    }
    GPIOA_SetBits(EPD_PIN_CS | EPD_PIN_DC | EPD_PIN_RST);
    GPIOA_ModeCfg(EPD_PIN_SCLK | EPD_PIN_MOSI | EPD_PIN_CS |
                  EPD_PIN_DC | EPD_PIN_RST, GPIO_ModeOut_PP_5mA);
    epd_busy_wake();
    SPI0_MasterDefInit();
    SPI0_CLKCfg(EPD_SPI_CLOCK_DIV);
    SPI0_DataMode(Mode0_HighBitINFront);
    R8_SPI0_CTRL_CFG &= (uint8_t)~RB_SPI_DMA_ENABLE;
    R8_SPI0_INT_FLAG = RB_SPI_IF_CNT_END | RB_SPI_IF_DMA_END;
    SPI0_ITCfg(DISABLE, SPI0_IT_CNT_END);
    PFIC_DisableIRQ(SPI0_IRQn);
    if (epd_ssd1619a_init(&s_panel, &io) != EPD_OK) return EPD_IO_ERROR;
    s_job.state = EPD_JOB_IDLE;
    s_ready = 1;
    return EPD_OK;
}

epd_result_t EPD_BeginFull(const uint8_t *frame, size_t frame_size)
{
    if (EPD_Init() != EPD_OK) return EPD_IO_ERROR;
    if (s_job.state == EPD_JOB_RUNNING) return EPD_BUSY;
    return epd_ssd1619a_job_full(&s_job, &s_panel, frame, frame_size);
}

epd_result_t EPD_Poll(void)
{
    const epd_result_t result = epd_ssd1619a_job_step(&s_job);
    if (result == EPD_OK && s_job.state == EPD_JOB_DONE &&
        s_panel.sleeping != false) {
        epd_busy_sleep();
    }
    return result;
}

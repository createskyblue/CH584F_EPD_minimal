#ifndef HAL_AHT20_H
#define HAL_AHT20_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AHT20_ADDRESS 0x38u

enum {
    AHT20_OK = 0u,
    AHT20_ERR_INVALID = 1u,
    AHT20_ERR_IO = 2u,
    AHT20_ERR_BUSY = 3u,
    AHT20_ERR_CRC = 4u,
};

typedef struct {
    void *context;
    void (*delay_ms)(void *context, uint32_t milliseconds);
    int (*write)(void *context, uint8_t address,
                 const uint8_t *data, size_t length);
    int (*read)(void *context, uint8_t address,
                uint8_t *data, size_t length);
} aht20_io_t;

typedef struct {
    int16_t temperature_tenths;
    int16_t humidity_tenths;
} aht20_data_t;

typedef struct {
    const aht20_io_t *io;
    uint8_t initialized;
} aht20_t;

void AHT20_Init(aht20_t *sensor, const aht20_io_t *io);
/* Non-blocking transaction: start/finish never call delay_ms. */
uint32_t AHT20_StartMeasurement(aht20_t *sensor);
uint32_t AHT20_FinishMeasurement(aht20_t *sensor, aht20_data_t *out);
uint32_t AHT20_Read(aht20_t *sensor, aht20_data_t *out);

#ifdef __cplusplus
}
#endif

#endif

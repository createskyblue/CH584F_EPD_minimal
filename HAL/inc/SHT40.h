#ifndef HAL_SHT40_H
#define HAL_SHT40_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHT40_ADDRESS 0x44u
#define SHT40_ALTERNATE_ADDRESS 0x45u

enum {
    SHT40_OK = 0u,
    SHT40_ERR_INVALID = 1u,
    SHT40_ERR_IO = 2u,
    SHT40_ERR_CRC = 4u,
};

typedef struct {
    void *context;
    void (*delay_ms)(void *context, uint32_t milliseconds);
    int (*write)(void *context, uint8_t address,
                 const uint8_t *data, size_t length);
    int (*read)(void *context, uint8_t address,
                uint8_t *data, size_t length);
} sht40_io_t;

typedef struct {
    int16_t temperature_tenths;
    int16_t humidity_tenths;
} sht40_data_t;

typedef struct {
    const sht40_io_t *io;
    uint8_t address;
    uint8_t initialized;
} sht40_t;

void SHT40_Init(sht40_t *sensor, const sht40_io_t *io, uint8_t address);
/* Non-blocking transaction: start/finish never call delay_ms. */
uint32_t SHT40_StartMeasurement(sht40_t *sensor);
uint32_t SHT40_FinishMeasurement(sht40_t *sensor, sht40_data_t *out);
uint32_t SHT40_Read(sht40_t *sensor, sht40_data_t *out);

#ifdef __cplusplus
}
#endif

#endif

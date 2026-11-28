#ifndef HAL_SOFT_I2C_H
#define HAL_SOFT_I2C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t sda_pin;
    uint32_t scl_pin;
} soft_i2c_t;

void SoftI2C_Init(soft_i2c_t *bus);
int SoftI2C_Write(soft_i2c_t *bus, uint8_t address,
                  const uint8_t *data, size_t length);
int SoftI2C_Read(soft_i2c_t *bus, uint8_t address,
                 uint8_t *data, size_t length);

#ifdef __cplusplus
}
#endif

#endif

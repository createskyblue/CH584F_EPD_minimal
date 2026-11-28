#include "SoftI2C.h"

#include "CH58x_common.h"
#include "CH58x_gpio.h"

#define SOFT_I2C_SDA_PIN GPIO_Pin_12
#define SOFT_I2C_SCL_PIN GPIO_Pin_13
#define SOFT_I2C_HALF_PERIOD_US 3u

static void soft_i2c_delay(void)
{
    DelayUs(SOFT_I2C_HALF_PERIOD_US);
}

static void soft_i2c_release(uint32_t pin)
{
    GPIOB_ModeCfg(pin, GPIO_ModeIN_PU);
}

static void soft_i2c_low(uint32_t pin)
{
    GPIOB_ResetBits(pin);
    GPIOB_ModeCfg(pin, GPIO_ModeOut_PP_5mA);
}

static uint8_t soft_i2c_read_pin(uint32_t pin)
{
    return GPIOB_ReadPortPin(pin) != 0u ? 1u : 0u;
}

static void soft_i2c_start(soft_i2c_t *bus)
{
    soft_i2c_release(bus->sda_pin);
    soft_i2c_release(bus->scl_pin);
    soft_i2c_delay();
    soft_i2c_low(bus->sda_pin);
    soft_i2c_delay();
    soft_i2c_low(bus->scl_pin);
    soft_i2c_delay();
}

static void soft_i2c_stop(soft_i2c_t *bus)
{
    soft_i2c_low(bus->sda_pin);
    soft_i2c_delay();
    soft_i2c_release(bus->scl_pin);
    soft_i2c_delay();
    soft_i2c_release(bus->sda_pin);
    soft_i2c_delay();
}

static uint8_t soft_i2c_write_byte(soft_i2c_t *bus, uint8_t value)
{
    for (unsigned bit = 0; bit < 8u; ++bit) {
        if ((value & 0x80u) != 0u) soft_i2c_release(bus->sda_pin);
        else soft_i2c_low(bus->sda_pin);
        soft_i2c_delay();
        soft_i2c_release(bus->scl_pin);
        soft_i2c_delay();
        soft_i2c_low(bus->scl_pin);
        value <<= 1u;
    }
    soft_i2c_release(bus->sda_pin);
    soft_i2c_delay();
    soft_i2c_release(bus->scl_pin);
    soft_i2c_delay();
    const uint8_t acknowledged = soft_i2c_read_pin(bus->sda_pin) == 0u ? 1u : 0u;
    soft_i2c_low(bus->scl_pin);
    return acknowledged;
}

static uint8_t soft_i2c_read_byte(soft_i2c_t *bus, uint8_t acknowledge)
{
    uint8_t value = 0u;
    soft_i2c_release(bus->sda_pin);
    for (unsigned bit = 0; bit < 8u; ++bit) {
        value <<= 1u;
        soft_i2c_release(bus->scl_pin);
        soft_i2c_delay();
        if (soft_i2c_read_pin(bus->sda_pin) != 0u) value |= 1u;
        soft_i2c_low(bus->scl_pin);
        soft_i2c_delay();
    }
    if (acknowledge != 0u) soft_i2c_low(bus->sda_pin);
    else soft_i2c_release(bus->sda_pin);
    soft_i2c_delay();
    soft_i2c_release(bus->scl_pin);
    soft_i2c_delay();
    soft_i2c_low(bus->scl_pin);
    soft_i2c_release(bus->sda_pin);
    return value;
}

int SoftI2C_Write(soft_i2c_t *bus, uint8_t address,
                  const uint8_t *data, size_t length)
{
    if (bus == NULL || (data == NULL && length != 0u)) return -1;
    soft_i2c_start(bus);
    if (!soft_i2c_write_byte(bus, (uint8_t)(address << 1u))) goto failed;
    for (size_t index = 0; index < length; ++index) {
        if (!soft_i2c_write_byte(bus, data[index])) goto failed;
    }
    soft_i2c_stop(bus);
    return 0;
failed:
    soft_i2c_stop(bus);
    return -1;
}

int SoftI2C_Read(soft_i2c_t *bus, uint8_t address,
                 uint8_t *data, size_t length)
{
    if (bus == NULL || data == NULL || length == 0u) return -1;
    soft_i2c_start(bus);
    if (!soft_i2c_write_byte(bus, (uint8_t)((address << 1u) | 1u))) goto failed;
    for (size_t index = 0; index < length; ++index) {
        data[index] = soft_i2c_read_byte(bus, index + 1u < length ? 1u : 0u);
    }
    soft_i2c_stop(bus);
    return 0;
failed:
    soft_i2c_stop(bus);
    return -1;
}

void SoftI2C_Init(soft_i2c_t *bus)
{
    if (bus == NULL) return;
    bus->sda_pin = SOFT_I2C_SDA_PIN;
    bus->scl_pin = SOFT_I2C_SCL_PIN;
    soft_i2c_release(bus->sda_pin);
    soft_i2c_release(bus->scl_pin);
}

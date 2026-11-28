#include "CONFIG.h"
#include "HAL.h"
#include "Board.h"
#include "AppSensor.h"
#include "AHT20.h"
#include "SHT40.h"
#include "SoftI2C.h"

#define SENSOR_STATE_IDLE         0u
#define SENSOR_STATE_AHT_INIT     1u
#define SENSOR_STATE_AHT_MEASURE  2u
#define SENSOR_STATE_SHT_MEASURE  3u

typedef enum { SENSOR_NONE, SENSOR_AHT20, SENSOR_SHT40 } sensor_kind_t;
static sensor_kind_t s_sensor_kind;
static soft_i2c_t s_sensor_bus;
static aht20_t s_aht20;
static aht20_io_t s_aht20_io;
static sht40_t s_sht40;
static sht40_io_t s_sht40_io;
static uint8_t s_sensor_state;
static uint32_t s_sensor_state_clock;
static uint32_t s_sensor_started;

static void sensor_delay_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    DelayMs(milliseconds);
}

static int sensor_write(void *context, uint8_t address,
                       const uint8_t *data, size_t length)
{
    return SoftI2C_Write((soft_i2c_t *)context, address, data, length);
}

static int sensor_read(void *context, uint8_t address,
                      uint8_t *data, size_t length)
{
    return SoftI2C_Read((soft_i2c_t *)context, address, data, length);
}

static void sensor_detect(void)
{
    const uint8_t aht20_found =
        SoftI2C_Write(&s_sensor_bus, AHT20_ADDRESS, NULL, 0u) == 0;
    PRINT("I2C probe AHT20 address=0x%02x %s\n", (unsigned)AHT20_ADDRESS,
          aht20_found != 0u ? "found" : "not found");
    s_sensor_kind = aht20_found != 0u ? SENSOR_AHT20 : SENSOR_NONE;

    const uint8_t sht40_addresses[] = {SHT40_ADDRESS, SHT40_ALTERNATE_ADDRESS};
    for (unsigned index = 0u; index < sizeof(sht40_addresses); ++index) {
        const uint8_t address = sht40_addresses[index];
        const uint8_t found = SoftI2C_Write(&s_sensor_bus, address, NULL, 0u) == 0;
        PRINT("I2C probe SHT40 address=0x%02x %s\n", (unsigned)address,
              found != 0u ? "found" : "not found");
        if (found != 0u && s_sensor_kind != SENSOR_SHT40) {
            SHT40_Init(&s_sht40, &s_sht40_io, address);
            s_sensor_kind = SENSOR_SHT40;
        }
    }
    if (s_sensor_kind == SENSOR_SHT40) {
        PRINT("Sensor selected: SHT40 address=0x%02x\n", (unsigned)s_sht40.address);
    } else if (s_sensor_kind == SENSOR_AHT20) {
        PRINT("Sensor selected: AHT20 address=0x%02x\n", (unsigned)AHT20_ADDRESS);
    } else {
        PRINT("Sensor selected: none\n");
    }
}

uint8_t AppSensor_Step(uint32_t *sensor_result, sensor_sample_t *sample)
{
    const uint32_t now = TMOS_GetSystemClock();
    const uint32_t elapsed = Board_ElapsedMs(s_sensor_state_clock);
    uint32_t result;
    if (s_sensor_state != SENSOR_STATE_IDLE && Board_ElapsedMs(s_sensor_started) >= 2000u) {
        s_sensor_state = SENSOR_STATE_IDLE;
        *sensor_result = AHT20_ERR_BUSY;
        return 1u;
    }
    if (s_sensor_state == SENSOR_STATE_IDLE) {
        s_sensor_started = now;
        Board_SetActiveClock(1u);
        if (s_sensor_kind == SENSOR_SHT40) {
            result = SHT40_StartMeasurement(&s_sht40);
            if (result != SHT40_OK) {
                *sensor_result = result;
                return 1u;
            }
            s_sensor_state = SENSOR_STATE_SHT_MEASURE;
            s_sensor_state_clock = now;
            return 0u;
        }
        if (s_sensor_kind == SENSOR_AHT20) {
            result = AHT20_StartMeasurement(&s_aht20);
            if (result == AHT20_OK) {
                s_sensor_state = SENSOR_STATE_AHT_MEASURE;
                s_sensor_state_clock = now;
                return 0u;
            }
            if (result == AHT20_ERR_BUSY) {
                s_sensor_state = SENSOR_STATE_AHT_INIT;
                s_sensor_state_clock = now;
                return 0u;
            }
            *sensor_result = result;
            return 1u;
        }
        *sensor_result = AHT20_ERR_INVALID;
        return 1u;
    }
    if (s_sensor_state == SENSOR_STATE_AHT_INIT && elapsed >= 10u) {
        result = AHT20_StartMeasurement(&s_aht20);
        if (result == AHT20_OK) {
            s_sensor_state = SENSOR_STATE_AHT_MEASURE;
            s_sensor_state_clock = now;
        } else if (result != AHT20_ERR_BUSY) {
            *sensor_result = result;
            s_sensor_state = SENSOR_STATE_IDLE;
            return 1u;
        } else {
            s_sensor_state_clock = now;
        }
        return 0u;
    }
    if (s_sensor_state == SENSOR_STATE_AHT_MEASURE && elapsed >= 80u) {
        aht20_data_t data;
        result = AHT20_FinishMeasurement(&s_aht20, &data);
        if (result == AHT20_ERR_BUSY) {
            s_sensor_state_clock = now;
            return 0u;
        }
        s_sensor_state = SENSOR_STATE_IDLE;
        if (result == 0u) {
            sample->temperature_tenths = data.temperature_tenths;
            sample->humidity_tenths = data.humidity_tenths;
        }
        *sensor_result = result;
        return 1u;
    }
    if (s_sensor_state == SENSOR_STATE_SHT_MEASURE && elapsed >= 10u) {
        sht40_data_t data;
        result = SHT40_FinishMeasurement(&s_sht40, &data);
        s_sensor_state = SENSOR_STATE_IDLE;
        if (result == 0u) {
            sample->temperature_tenths = data.temperature_tenths;
            sample->humidity_tenths = data.humidity_tenths;
        }
        *sensor_result = result;
        return 1u;
    }
    return 0u;
}

void AppSensor_Init(void)
{
    s_sensor_state = SENSOR_STATE_IDLE;
    SoftI2C_Init(&s_sensor_bus);
    s_aht20_io = (aht20_io_t){
        .context = &s_sensor_bus,
        .delay_ms = sensor_delay_ms,
        .write = sensor_write,
        .read = sensor_read,
    };
    AHT20_Init(&s_aht20, &s_aht20_io);
    s_sht40_io = (sht40_io_t){
        .context = &s_sensor_bus,
        .delay_ms = sensor_delay_ms,
        .write = sensor_write,
        .read = sensor_read,
    };
    DelayMs(20u);
    sensor_detect();
}

const char *AppSensor_Name(void)
{
    return s_sensor_kind == SENSOR_SHT40 ? "SHT40" :
        s_sensor_kind == SENSOR_AHT20 ? "AHT20" : "none";
}

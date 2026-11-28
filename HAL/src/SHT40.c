#include "SHT40.h"

static uint8_t sht40_crc8(const uint8_t *data)
{
    uint8_t crc = 0xffu;
    for (unsigned index = 0u; index < 2u; ++index) {
        crc ^= data[index];
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1u) ^ 0x31u) :
                                  (uint8_t)(crc << 1u);
        }
    }
    return crc;
}

void SHT40_Init(sht40_t *sensor, const sht40_io_t *io, uint8_t address)
{
    if (sensor == NULL) return;
    sensor->io = io;
    sensor->address = address;
    sensor->initialized = (io != NULL && io->delay_ms != NULL &&
                           io->write != NULL && io->read != NULL &&
                           (address == SHT40_ADDRESS ||
                            address == SHT40_ALTERNATE_ADDRESS)) ? 1u : 0u;
}

uint32_t SHT40_Read(sht40_t *sensor, sht40_data_t *out)
{
    const uint8_t command = 0xfdu;
    uint8_t response[6];
    if (sensor == NULL || out == NULL || sensor->initialized == 0u) {
        return SHT40_ERR_INVALID;
    }
    if (sensor->io->write(sensor->io->context, sensor->address, &command, 1u) != 0) {
        return SHT40_ERR_IO;
    }
    sensor->io->delay_ms(sensor->io->context, 10u);
    if (sensor->io->read(sensor->io->context, sensor->address,
                         response, sizeof(response)) != 0) {
        return SHT40_ERR_IO;
    }
    if (sht40_crc8(response) != response[2] ||
        sht40_crc8(response + 3u) != response[5]) {
        return SHT40_ERR_CRC;
    }
    const uint32_t temperature_raw = ((uint32_t)response[0] << 8u) | response[1];
    const uint32_t humidity_raw = ((uint32_t)response[3] << 8u) | response[4];
    /* Datasheet conversion, rounded to tenths; physical RH is limited to 0-100%. */
    const int32_t humidity = (int32_t)((humidity_raw * 1250u + 32767u) / 65535u) - 60;
    out->temperature_tenths =
        (int16_t)((int32_t)((temperature_raw * 1750u + 32767u) / 65535u) - 450);
    out->humidity_tenths = (int16_t)(humidity < 0 ? 0 : humidity > 1000 ? 1000 : humidity);
    return SHT40_OK;
}

uint32_t SHT40_StartMeasurement(sht40_t *sensor)
{
    const uint8_t command = 0xfdu;
    if (sensor == NULL || sensor->initialized == 0u) return SHT40_ERR_INVALID;
    return sensor->io->write(sensor->io->context, sensor->address,
                             &command, 1u) == 0 ? SHT40_OK : SHT40_ERR_IO;
}

uint32_t SHT40_FinishMeasurement(sht40_t *sensor, sht40_data_t *out)
{
    uint8_t response[6];
    if (sensor == NULL || out == NULL || sensor->initialized == 0u) return SHT40_ERR_INVALID;
    if (sensor->io->read(sensor->io->context, sensor->address,
                         response, sizeof(response)) != 0) return SHT40_ERR_IO;
    if (sht40_crc8(response) != response[2] ||
        sht40_crc8(response + 3u) != response[5]) return SHT40_ERR_CRC;
    const uint32_t temperature_raw = ((uint32_t)response[0] << 8u) | response[1];
    const uint32_t humidity_raw = ((uint32_t)response[3] << 8u) | response[4];
    const int32_t humidity = (int32_t)((humidity_raw * 1250u + 32767u) / 65535u) - 60;
    out->temperature_tenths =
        (int16_t)((int32_t)((temperature_raw * 1750u + 32767u) / 65535u) - 450);
    out->humidity_tenths = (int16_t)(humidity < 0 ? 0 : humidity > 1000 ? 1000 : humidity);
    return SHT40_OK;
}

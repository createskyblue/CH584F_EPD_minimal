#include "AHT20.h"

static uint8_t aht20_crc8(const uint8_t *data, size_t length)
{
    uint8_t crc = 0xffu;
    for (size_t index = 0; index < length; ++index) {
        crc ^= data[index];
        for (unsigned bit = 0; bit < 8u; ++bit) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1u) ^ 0x31u) :
                                  (uint8_t)(crc << 1u);
        }
    }
    return crc;
}

void AHT20_Init(aht20_t *sensor, const aht20_io_t *io)
{
    if (sensor == NULL) return;
    sensor->io = io;
    sensor->initialized = (io != NULL && io->delay_ms != NULL &&
                           io->write != NULL && io->read != NULL) ? 1u : 0u;
}

uint32_t AHT20_Read(aht20_t *sensor, aht20_data_t *out)
{
    static const uint8_t initialize_command[] = {0xbeu, 0x08u, 0x00u};
    static const uint8_t measure_command[] = {0xacu, 0x33u, 0x00u};
    uint8_t status;
    uint8_t response[7];
    uint32_t humidity_raw;
    uint32_t temperature_raw;
    if (sensor == NULL || out == NULL || !sensor->initialized) {
        return AHT20_ERR_INVALID;
    }
    if (sensor->io->read(sensor->io->context, AHT20_ADDRESS, &status, 1u) != 0) {
        return AHT20_ERR_IO;
    }
    if ((status & 0x80u) != 0u) {
        return AHT20_ERR_BUSY;
    }
    if ((status & 0x08u) == 0u) {
        if (sensor->io->write(sensor->io->context, AHT20_ADDRESS,
                               initialize_command, sizeof(initialize_command)) != 0) {
            return AHT20_ERR_IO;
        }
        sensor->io->delay_ms(sensor->io->context, 10u);
    }
    if (sensor->io->write(sensor->io->context, AHT20_ADDRESS,
                           measure_command, sizeof(measure_command)) != 0) {
        return AHT20_ERR_IO;
    }
    sensor->io->delay_ms(sensor->io->context, 80u);
    if (sensor->io->read(sensor->io->context, AHT20_ADDRESS,
                         response, sizeof(response)) != 0) {
        return AHT20_ERR_IO;
    }
    if ((response[0] & 0x80u) != 0u) {
        return AHT20_ERR_BUSY;
    }
    if (aht20_crc8(response, 6u) != response[6]) {
        return AHT20_ERR_CRC;
    }

    humidity_raw = ((uint32_t)response[1] << 12u) |
                   ((uint32_t)response[2] << 4u) |
                   ((uint32_t)response[3] >> 4u);
    temperature_raw = ((uint32_t)(response[3] & 0x0fu) << 16u) |
                      ((uint32_t)response[4] << 8u) | response[5];
    out->humidity_tenths = (int16_t)((humidity_raw * 1000u) / 1048576u);
    out->temperature_tenths = (int16_t)((temperature_raw * 2000u) /
                                        1048576u - 500);

    return AHT20_OK;
}

uint32_t AHT20_StartMeasurement(aht20_t *sensor)
{
    static const uint8_t initialize_command[] = {0xbeu, 0x08u, 0x00u};
    static const uint8_t measure_command[] = {0xacu, 0x33u, 0x00u};
    uint8_t status;
    if (sensor == NULL || !sensor->initialized) return AHT20_ERR_INVALID;
    if (sensor->io->read(sensor->io->context, AHT20_ADDRESS, &status, 1u) != 0) {
        return AHT20_ERR_IO;
    }
    if ((status & 0x80u) != 0u) return AHT20_ERR_BUSY;
    if ((status & 0x08u) == 0u) {
        if (sensor->io->write(sensor->io->context, AHT20_ADDRESS,
                              initialize_command, sizeof(initialize_command)) != 0) {
            return AHT20_ERR_IO;
        }
        /* Caller waits 10 ms, then retries this function to issue measure. */
        return AHT20_ERR_BUSY;
    }
    return sensor->io->write(sensor->io->context, AHT20_ADDRESS,
                             measure_command, sizeof(measure_command)) == 0 ?
        AHT20_OK : AHT20_ERR_IO;
}

uint32_t AHT20_FinishMeasurement(aht20_t *sensor, aht20_data_t *out)
{
    uint8_t response[7];
    if (sensor == NULL || out == NULL || !sensor->initialized) return AHT20_ERR_INVALID;
    if (sensor->io->read(sensor->io->context, AHT20_ADDRESS,
                         response, sizeof(response)) != 0) return AHT20_ERR_IO;
    if ((response[0] & 0x80u) != 0u) return AHT20_ERR_BUSY;
    if (aht20_crc8(response, 6u) != response[6]) return AHT20_ERR_CRC;
    const uint32_t humidity_raw = ((uint32_t)response[1] << 12u) |
        ((uint32_t)response[2] << 4u) | (response[3] >> 4u);
    const uint32_t temperature_raw = ((uint32_t)(response[3] & 0x0fu) << 16u) |
        ((uint32_t)response[4] << 8u) | response[5];
    out->humidity_tenths = (int16_t)((humidity_raw * 1000u) / 1048576u);
    out->temperature_tenths = (int16_t)((temperature_raw * 2000u) /
                                        1048576u - 500);
    return AHT20_OK;
}

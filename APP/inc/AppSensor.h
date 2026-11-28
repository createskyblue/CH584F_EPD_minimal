#ifndef APPSENSOR_H
#define APPSENSOR_H

#include <stdint.h>

typedef struct {
    int16_t temperature_tenths;
    int16_t humidity_tenths;
} sensor_sample_t;

void AppSensor_Init(void);
uint8_t AppSensor_Step(uint32_t *result, sensor_sample_t *sample);
const char *AppSensor_Name(void);

#endif

#ifndef HAL_H
#define HAL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "CONFIG.h"
#include "SLEEP.h"

#define HAL_REG_INIT_EVENT  0x2000u
#define HAL_TEST_EVENT      0x4000u

extern tmosTaskID halTaskID;

void HAL_Init(void);
void CH58x_BLEInit(void);
void Lib_Calibration_LSI(void);
uint16_t HAL_GetInterTempValue(void);
uint32_t CH58x_LowPower(uint32_t time);
void HAL_SleepSetInhibit(uint8_t inhibit);
void HAL_TimeInit(void);

#ifdef __cplusplus
}
#endif

#endif

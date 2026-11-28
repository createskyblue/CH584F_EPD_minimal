#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

void Board_Init(void);
void Board_CheckClock(void);
void Board_SetActiveClock(uint8_t active);
uint32_t Board_ElapsedMs(uint32_t start_clock);
uint32_t Board_UptimeMs(void);
uint8_t Board_ReadChipMac(uint8_t mac[6]);

#endif

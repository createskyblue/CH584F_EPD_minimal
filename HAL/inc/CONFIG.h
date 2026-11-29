#ifndef __CONFIG_H
#define __CONFIG_H


#define CHIP_ID								ID_CH585

/*
 * Set BOARD_MINIMAL_BOM to TRUE for a board without either crystal and
 * without the DCDC inductor. This is experimental for BLE: HSI frequency
 * accuracy does not become crystal accuracy when multiplied by the PLL.
 */
#ifndef BOARD_MINIMAL_BOM
#define BOARD_MINIMAL_BOM                   0
#endif

/* CH58x_common.h derives CAB_LSIFQ from this selection. */
#ifndef CLK_OSC32K
#if BOARD_MINIMAL_BOM
#define CLK_OSC32K                          2
#else
#define CLK_OSC32K                          0
#endif
#endif

#if BOARD_MINIMAL_BOM && (CLK_OSC32K != 2)
#error "BOARD_MINIMAL_BOM requires CLK_OSC32K=2"
#endif

#ifndef SYSCLK_FREQ
#if BOARD_MINIMAL_BOM
#define SYSCLK_FREQ                         CLK_SOURCE_HSI_PLL_62_4MHz
#else
#define SYSCLK_FREQ                         CLK_SOURCE_HSE_PLL_62_4MHz
#endif
#endif

#ifdef CH58xBLE_ROM
#include "CH58xBLE_ROM.h"
#else
#include "CH58xBLE_LIB.h"
#endif

#include "CH58x_common.h"

#if BOARD_MINIMAL_BOM
#define BOARD_PERFORMANCE_SYSCLK            CLK_SOURCE_HSI_PLL_62_4MHz
#define BOARD_ACTIVE_SYSCLK                 CLK_SOURCE_HSI_PLL_62_4MHz
#define BOARD_IDLE_SYSCLK                   CLK_SOURCE_HSI_PLL_13MHz
#else
#define BOARD_PERFORMANCE_SYSCLK            CLK_SOURCE_HSE_PLL_62_4MHz
#define BOARD_ACTIVE_SYSCLK                 CLK_SOURCE_HSE_PLL_62_4MHz
#define BOARD_IDLE_SYSCLK                   CLK_SOURCE_HSE_PLL_13MHz
#endif


#ifndef BLE_MAC
#define BLE_MAC                             FALSE
#endif
#ifndef DCDC_ENABLE
#if BOARD_MINIMAL_BOM
#define DCDC_ENABLE                         FALSE
#else
#define DCDC_ENABLE                         TRUE
#endif
#endif
#if BOARD_MINIMAL_BOM && DCDC_ENABLE
#error "BOARD_MINIMAL_BOM requires DCDC_ENABLE=FALSE"
#endif
#ifndef HAL_SLEEP
#define HAL_SLEEP                           FALSE
#endif
#ifndef SLEEP_RTC_MIN_TIME                   
#define SLEEP_RTC_MIN_TIME                  US_TO_RTC(1000)
#endif
#ifndef SLEEP_RTC_MAX_TIME                   
#define SLEEP_RTC_MAX_TIME                  (RTC_MAX_COUNT - 1000 * 1000 * 30)
#endif
#ifndef WAKE_UP_RTC_MAX_TIME
#define WAKE_UP_RTC_MAX_TIME                US_TO_RTC(1600)
#endif
#ifndef TEM_SAMPLE
#define TEM_SAMPLE                          TRUE
#endif
/* 不开射频，跳过 BLE 射频校准，省掉周期任务和相关功耗。 */
#ifndef BLE_CALIBRATION_ENABLE
#define BLE_CALIBRATION_ENABLE              FALSE
#endif
#ifndef BLE_CALIBRATION_PERIOD
#define BLE_CALIBRATION_PERIOD              120000
#endif
#ifndef BLE_SNV
#define BLE_SNV                             TRUE
#endif
#ifndef BLE_SNV_ADDR
#define BLE_SNV_ADDR                        0x77000-FLASH_ROM_MAX_SIZE
#endif
#ifndef BLE_SNV_BLOCK
#define BLE_SNV_BLOCK                       256
#endif
#ifndef BLE_SNV_NUM
#define BLE_SNV_NUM                         1
#endif
#ifndef BLE_MEMHEAP_SIZE
#define BLE_MEMHEAP_SIZE                    (1024*6)
#endif
#ifndef BLE_BUFF_MAX_LEN
#define BLE_BUFF_MAX_LEN                    251
#endif
#ifndef BLE_BUFF_NUM
#define BLE_BUFF_NUM                        5
#endif
#ifndef BLE_TX_NUM_EVENT
#define BLE_TX_NUM_EVENT                    5
#endif
#ifndef BLE_TX_POWER
#define BLE_TX_POWER                        LL_TX_POWEER_0_DBM
#endif
#ifndef PERIPHERAL_MAX_CONNECTION
#define PERIPHERAL_MAX_CONNECTION           1
#endif
#ifndef CENTRAL_MAX_CONNECTION
#define CENTRAL_MAX_CONNECTION              0
#endif

extern uint32_t MEM_BUF[BLE_MEMHEAP_SIZE / 4];
extern const uint8_t MacAddr[6];

#endif


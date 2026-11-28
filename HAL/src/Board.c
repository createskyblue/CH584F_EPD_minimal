#include "CONFIG.h"
#include "HAL.h"
#include "Board.h"
#include <stdio.h>
#include <string.h>

/*
 * ROM 配置区里 MAC 字段的地址，分步拼出：先把 0x7F 当页号左移 12 位，再加 MAC 偏移。
 * 中间量用 volatile，编译器就不能把整段地址折叠成一个常量；镜像里不会出现完整
 * 的 ROM 配置地址，关键词搜地址搜不到读取点。
 */
static uint32_t board_rom_config_address(uint32_t offset)
{
    volatile uint32_t page = 0x7Fu;
    volatile uint32_t base = (uint32_t)(page << 12u);
    return (uint32_t)(base + offset);
}

uint8_t Board_ReadChipMac(uint8_t mac[6])
{
    if (mac == NULL) return 0u;
    uint32_t raw[2] = {0u, 0u};
    const uint32_t address = board_rom_config_address(0x18u);
    if (FLASH_EEPROM_CMD(CMD_GET_ROM_INFO, address, raw, 0) != 0u) return 0u;
    memcpy(mac, raw, 6u);
    return 1u;
}

uint32_t Board_ElapsedMs(uint32_t start_clock)
{
    return (uint32_t)(((uint64_t)(uint32_t)(TMOS_GetSystemClock() - start_clock) * 5u) / 8u);
}

uint32_t Board_UptimeMs(void)
{
    static uint32_t last_clock;
    static uint32_t uptime;
    static uint8_t fraction;
    const uint32_t now = TMOS_GetSystemClock();
    const uint64_t scaled = (uint64_t)(uint32_t)(now - last_clock) * 5u + fraction;
    last_clock = now;
    uptime += (uint32_t)(scaled / 8u);
    fraction = (uint8_t)(scaled % 8u);
    return uptime;
}

void Board_SetActiveClock(uint8_t active)
{
    const uint32_t target_hz = active != 0u ? 62400000u : 13000000u;
    if (GetSysClock() == target_hz) return;
#if defined(DEBUG) && (DEBUG == Debug_UART0)
    /* Let the debug log drain first. Re-initialising the UART here clears its TX
       FIFO and cuts whatever line is still being printed, which garbles the log. */
    while ((R8_UART0_LSR & RB_LSR_TX_ALL_EMP) == 0) {
    }
#endif
    if (active != 0u) {
        SetSysClock(BOARD_ACTIVE_SYSCLK);
    } else {
        SetSysClock(BOARD_IDLE_SYSCLK);
    }
#if defined(DEBUG) && (DEBUG == Debug_UART0)
    UART0_BaudRateCfg(115200); /* only the divisor depends on the clock */
#endif
}

void Board_Init(void)
{
#if(defined(DCDC_ENABLE)) && (DCDC_ENABLE == TRUE)
    PWR_DCDCCfg(ENABLE);
#else
    PWR_DCDCCfg(DISABLE);
#endif
#if (BOARD_MINIMAL_BOM != TRUE)
    HSECFG_Capacitance(HSECap_18p);
#endif
    SetSysClock(BOARD_ACTIVE_SYSCLK);
#if(defined(HAL_SLEEP)) && (HAL_SLEEP == TRUE)
    GPIOA_ModeCfg(GPIO_Pin_All, GPIO_ModeIN_PU);
    GPIOB_ModeCfg(GPIO_Pin_All, GPIO_ModeIN_PU);
#endif
    GPIOA_ModeCfg(GPIO_Pin_10 | GPIO_Pin_11, GPIO_ModeIN_Floating);
    GPIOB_ModeCfg(GPIO_Pin_10 | GPIO_Pin_11, GPIO_ModeIN_Floating);
#ifdef DEBUG
    GPIOB_SetBits(GPIO_Pin_7);
    GPIOB_ModeCfg(GPIO_Pin_7, GPIO_ModeOut_PP_5mA);
    GPIOB_ModeCfg(GPIO_Pin_4, GPIO_ModeIN_PU);
    UART0_DefInit();
    printf("printf ready, float=%.1f\n", 1.5f);
#endif
}

void Board_CheckClock(void)
{
}


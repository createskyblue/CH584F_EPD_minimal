#ifndef HAL_BUTTON_H
#define HAL_BUTTON_H

#include <stdint.h>

typedef enum {
    BUTTON_EVENT_NONE = 0,
    BUTTON_EVENT_SINGLE,
    BUTTON_EVENT_DOUBLE,
    BUTTON_EVENT_LONG,
} button_event_t;

typedef void (*button_callback_t)(button_event_t event);

/* callback 在 TMOS 任务上下文里被调用：短按 / 长按（>=3s） */
void Button_Init(button_callback_t callback);
/* 主循环调用：中断捕获双边沿，RTC 消抖，10ms 任务派发事件。 */
void Button_Poll(void);
/* Pending IRQ, latched press or active debounce/hold: sleep must wait. */
uint8_t Button_IsActive(void);

#endif

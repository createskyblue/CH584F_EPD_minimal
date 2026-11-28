#include "Button.h"
#include "CONFIG.h"
#include "RTC.h"
#include "lwbtn/lwbtn.h"

/*
 * One BOOT button, three gestures:
 *
 *   single click -> BUTTON_EVENT_SINGLE
 *   double click -> BUTTON_EVENT_DOUBLE
 *   hold >= 3s   -> BUTTON_EVENT_LONG
 *
 * lwbtn owns the click state machine: the single/double decision is only made
 * when the 400ms multi-click window closes, so a double click can never also
 * report a single. The hold timer is ours because it has to fire while the
 * button is still down; it swallows the release so a hold is not also a click.
 *
 * Time comes from the RTC (it keeps running through sleep) and is always
 * measured from the last moment the button was completely idle, so a gesture
 * is resolved inside a small wrap-free window even after hours of sleep.
 *
 * Low power: a GPIO edge wakes the chip and is timestamped inside the IRQ
 * (nothing is queued from interrupt context). Button_Poll() re-queues the task
 * afterwards, so the debounce/window logic still runs in TMOS context when the
 * main loop was busy - that is what keeps the first click after a wake.
 */

#define BUTTON_PIN          GPIO_Pin_22
/* R16_PB_INT_IF carries PB0..PB15 directly and PB22/PB23 as bit 13/14. */
#define BUTTON_INT_FLAG     ((uint16_t)((BUTTON_PIN & 0xFFFFu) | \
                              ((BUTTON_PIN & (GPIO_Pin_22 | GPIO_Pin_23)) >> 14)))
#define BUTTON_HOLD_MS      3000u
#define BUTTON_POLL_MS      10u
#define BUTTON_POLL_EVT     0x0001u
#define BUTTON_QUEUE_SIZE   16u

typedef struct {
    tmosTaskID task;
    button_callback_t notify;
    lwbtn_t group;
    lwbtn_btn_t btn;
    uint8_t level;                 /* last sampled level, 1 = pressed */
    uint8_t hold_sent;             /* long press already reported for this press */
    uint8_t busy;                  /* a poll pass is queued or running */
    volatile uint8_t wake_latched; /* IRQ saw an edge, poll the task again */
    uint8_t read;
    uint8_t write;
    uint32_t edge_ms;              /* when `level` last changed */
    uint32_t press_ms;             /* start of the current press, hold base */
    uint32_t origin;               /* RTC tick that `now_ms` counts from */
    uint32_t now_ms;
    button_event_t events[BUTTON_QUEUE_SIZE];
} button_state_t;

static button_state_t s_btn;

static tmosEvents button_task(tmosTaskID task_id, tmosEvents events);

/* Event queue: the IRQ samples state, only the task delivers events. */

static void button_enqueue(button_event_t event)
{
    const uint8_t next = (uint8_t)((s_btn.write + 1u) % BUTTON_QUEUE_SIZE);
    if (next == s_btn.read) return; /* full: drop, never overwrite older events */
    s_btn.events[s_btn.write] = event;
    s_btn.write = next;
}

static button_event_t button_dequeue(void)
{
    button_event_t event = BUTTON_EVENT_NONE;
    if (s_btn.read != s_btn.write) {
        event = s_btn.events[s_btn.read];
        s_btn.read = (uint8_t)((s_btn.read + 1u) % BUTTON_QUEUE_SIZE);
    }
    return event;
}

/* lwbtn callbacks: translate its click count into our gestures. */

static void button_on_lwbtn_event(lwbtn_t *group, lwbtn_btn_t *button, lwbtn_evt_t event)
{
    (void)group;
    if (event == LWBTN_EVT_ONPRESS) {
        s_btn.press_ms = s_btn.edge_ms; /* hold counts from the physical edge */
        s_btn.hold_sent = 0u;
    } else if (event == LWBTN_EVT_ONCLICK && s_btn.hold_sent == 0u) {
        const uint8_t clicks = lwbtn_click_get_count(button);
        if (clicks == 1u) button_enqueue(BUTTON_EVENT_SINGLE);
        else if (clicks == 2u) button_enqueue(BUTTON_EVENT_DOUBLE);
    }
}

static uint8_t button_idle(void)
{
    return s_btn.level == 0u && lwbtn_is_btn_active(&s_btn.btn) == 0u &&
        lwbtn_click_get_count(&s_btn.btn) == 0u && s_btn.read == s_btn.write;
}

static uint8_t button_wants_poll(void)
{
    return s_btn.level != 0u || lwbtn_is_btn_active(&s_btn.btn) != 0u ||
        lwbtn_click_get_count(&s_btn.btn) != 0u || s_btn.read != s_btn.write;
}

/* Milliseconds since the button was last fully idle. */
static uint32_t button_now_ms(void)
{
    const uint32_t rtc = RTC_GetCycle32k();
    if (button_idle() != 0u) s_btn.origin = rtc;
    const uint32_t ticks = rtc >= s_btn.origin ? rtc - s_btn.origin :
        RTC_MAX_COUNT - s_btn.origin + rtc;
    return (ticks / FREQ_RTC) * 1000u + ((ticks % FREQ_RTC) * 1000u) / FREQ_RTC;
}

/* Advance lwbtn and the hold timer to the currently sampled time. */
static void button_service(void)
{
    lwbtn_process_ex(&s_btn.group, s_btn.now_ms);
    if (s_btn.level != 0u && s_btn.hold_sent == 0u &&
        lwbtn_is_btn_active(&s_btn.btn) != 0u &&
        (uint32_t)(s_btn.now_ms - s_btn.press_ms) >= BUTTON_HOLD_MS) {
        s_btn.hold_sent = 1u;
        button_enqueue(BUTTON_EVENT_LONG);
        lwbtn_reset(&s_btn.group, NULL); /* swallow the release */
    }
}

/*
 * Feed one level sample: let pending click windows expire against the previous
 * level first, then hand the new edge to lwbtn.
 */
static void button_sample(uint8_t pressed)
{
    s_btn.now_ms = button_now_ms();
    button_service();
    if (s_btn.level != pressed) {
        s_btn.level = pressed;
        s_btn.edge_ms = s_btn.now_ms;
        lwbtn_set_btn_state(&s_btn.btn, pressed);
        button_service();
    }
}

void Button_Init(button_callback_t callback)
{
    s_btn = (button_state_t){0};
    s_btn.notify = callback;
    lwbtn_init_ex(&s_btn.group, &s_btn.btn, 1u, NULL, button_on_lwbtn_event);
    lwbtn_set_btn_state(&s_btn.btn, 0u);
    lwbtn_process_ex(&s_btn.group, 0u); /* lwbtn needs one inactive sample */
    s_btn.origin = RTC_GetCycle32k();
    s_btn.task = TMOS_ProcessEventRegister(button_task);
    GPIOPinRemap(ENABLE, RB_PIN_INTX);
    GPIOB_ModeCfg(BUTTON_PIN, GPIO_ModeIN_PU);
    GPIOB_ITModeCfg(BUTTON_PIN, GPIO_ITMode_FallEdge);
    PFIC_EnableIRQ(GPIO_B_IRQn);
    PWR_PeriphWakeUpCfg(ENABLE, RB_SLP_GPIO_WAKE | RB_GPIO_EDGE_WAKE | RB_SLP_RTC_WAKE,
                        Long_Delay);
    if (GPIOB_ReadPortPin(BUTTON_PIN) == 0u) {
        /* Booted with the button already down: start the hold timer now. */
        s_btn.busy = 1u;
        tmos_set_event(s_btn.task, BUTTON_POLL_EVT);
    }
}

void Button_Poll(void)
{
    uint8_t wake = 0u;
    unsigned long irq_status;

    SYS_DisableAllIrq(&irq_status);
    if (s_btn.task != INVALID_TASK_ID && s_btn.busy == 0u) {
        const uint8_t pressed = GPIOB_ReadPortPin(BUTTON_PIN) == 0u;
        if (s_btn.wake_latched != 0u) {
            s_btn.wake_latched = 0u; /* edge already timestamped by the IRQ */
            wake = 1u;
        } else if ((R16_PB_INT_IF & BUTTON_INT_FLAG) != 0u || pressed != 0u) {
            /* Woken with a pending flag/level that no IRQ got to handle. */
            R16_PB_INT_IF = BUTTON_INT_FLAG;
            GPIOB_ITModeCfg(BUTTON_PIN, pressed != 0u ? GPIO_ITMode_RiseEdge
                                                      : GPIO_ITMode_FallEdge);
            wake = 1u;
        }
        if (wake != 0u) s_btn.busy = 1u;
    }
    SYS_RecoverIrq(irq_status);
    if (wake != 0u) tmos_set_event(s_btn.task, BUTTON_POLL_EVT);
}

__HIGH_CODE
uint8_t Button_IsActive(void)
{
    if (s_btn.task == INVALID_TASK_ID) return 0u;
    return s_btn.wake_latched != 0u || s_btn.busy != 0u ||
        (R16_PB_INT_IF & BUTTON_INT_FLAG) != 0u ||
        GPIOB_ReadPortPin(BUTTON_PIN) == 0u;
}

static tmosEvents button_task(tmosTaskID task_id, tmosEvents events)
{
    if ((events & BUTTON_POLL_EVT) == 0u) return events;

    unsigned long irq_status;
    uint8_t keep;
    SYS_DisableAllIrq(&irq_status);
    const uint8_t pressed = GPIOB_ReadPortPin(BUTTON_PIN) == 0u;
    GPIOB_ITModeCfg(BUTTON_PIN, pressed != 0u ? GPIO_ITMode_RiseEdge : GPIO_ITMode_FallEdge);
    button_sample(pressed);
    s_btn.wake_latched = 0u;
    const button_event_t event = button_dequeue();
    keep = button_wants_poll(); /* after the dequeue: no idle tail tick */
    s_btn.busy = keep;
    SYS_RecoverIrq(irq_status);

    if (keep != 0u) {
        tmos_start_task(task_id, BUTTON_POLL_EVT, MS1_TO_SYSTEM_TIME(BUTTON_POLL_MS));
    }
    if (event != BUTTON_EVENT_NONE && s_btn.notify != NULL) s_btn.notify(event);
    return events ^ BUTTON_POLL_EVT;
}

__INTERRUPT
__HIGH_CODE
void GPIOB_IRQHandler(void)
{
    if ((R16_PB_INT_IF & BUTTON_INT_FLAG) == 0u) return;
    R16_PB_INT_IF = BUTTON_INT_FLAG; /* write-one-to-clear */
    const uint8_t pressed = GPIOB_ReadPortPin(BUTTON_PIN) == 0u;
    GPIOB_ITModeCfg(BUTTON_PIN, pressed != 0u ? GPIO_ITMode_RiseEdge : GPIO_ITMode_FallEdge);
    button_sample(pressed); /* timestamp the edge now, deliver from the task */
    s_btn.wake_latched = 1u;
}

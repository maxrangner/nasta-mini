#ifndef BUTTON_DRIVER_H
#define BUTTON_DRIVER_H

#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BTN_PRESS_START,    // pressed (after debounce)
    BTN_SHORT_PRESS,    // released before short_press_max
    BTN_PRESS_CANCEL,   // released between short_press_max and long_press_dur
    BTN_LONG_PRESS,     // released after long_press_dur or more
} button_event_t;

// The event for a press that lasted held_ms (pure, host-tested).
static inline button_event_t button_classify_release(uint64_t held_ms, uint16_t short_press_max,
                                                     uint16_t long_press_dur)
{
    if (held_ms >= long_press_dur) {
        return BTN_LONG_PRESS;
    }
    if (held_ms < short_press_max) {
        return BTN_SHORT_PRESS;
    }
    return BTN_PRESS_CANCEL;
}

typedef struct {
    uint8_t gpio_num;
    bool pressed_level;
    bool current_edge;
    uint16_t short_press_max;
    uint16_t long_press_dur;
    void (*btn_callback)(button_event_t event, uint8_t gpio_num, void* user_data);
    void* user_data;
    TimerHandle_t timer;
    uint64_t press_time;
} button_t;

typedef struct {
    uint8_t gpio_num;
    bool hasPullup;
    uint16_t debounce;
    uint16_t short_press_max;
    uint16_t long_press_dur;
    void (*btn_callback)(button_event_t event, uint8_t gpio_num, void* user_data);
    void* user_data;
} button_cfg_t;

void button_service_init();
void button_init(const button_cfg_t* cfg, button_t* button_handle);

#ifdef __cplusplus
}

#endif
#endif
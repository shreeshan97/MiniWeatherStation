#pragma once

typedef enum {
    BUTTON_EVENT_NONE = 0,
    BUTTON_EVENT_CLICK,
    BUTTON_EVENT_LONG,
} button_event_t;

/** Configure the BOOT button (GPIO9, active low). */
void button_init(void);

/**
 * Debounced poll; call regularly.
 * CLICK: debounced press released after >= 500 ms and before the long press.
 * LONG: debounced press held >= 3 s (fired once per press).
 */
button_event_t button_poll(void);

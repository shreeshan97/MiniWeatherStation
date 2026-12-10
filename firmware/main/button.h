#pragma once

#include <stdbool.h>

typedef enum {
    BUTTON_EVENT_NONE = 0,
    BUTTON_EVENT_LONG,
} button_event_t;

/** Configure the BOOT button (GPIO9, active low). */
void button_init(void);

/** Debounced poll; call regularly. Long = held >= 3 s. */
button_event_t button_poll(void);

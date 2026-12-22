#include "button.h"

#include <stdbool.h>

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BUTTON_GPIO         GPIO_NUM_9 /* BOOT button, active low */
#define BUTTON_DEBOUNCE_MS  30
#define BUTTON_SHORT_MS     500
#define BUTTON_LONG_MS      3000

static bool s_last_raw;
static TickType_t s_last_change;
static bool s_stable;
static bool s_down;
static bool s_long_fired;
static TickType_t s_press_start;

void button_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);

    bool raw = gpio_get_level(BUTTON_GPIO) == 0;
    s_last_raw = raw;
    s_stable = raw;
    s_last_change = xTaskGetTickCount();
    s_down = false;
    s_long_fired = false;
}

button_event_t button_poll(void)
{
    TickType_t now = xTaskGetTickCount();
    bool raw = gpio_get_level(BUTTON_GPIO) == 0;

    if (raw != s_last_raw) {
        s_last_raw = raw;
        s_last_change = now;
    }

    if ((now - s_last_change) >= pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS) &&
        s_stable != raw) {
        s_stable = raw;
        if (s_stable) {
            s_down = true;
            s_long_fired = false;
            s_press_start = now;
        } else {
            bool was_down = s_down;
            s_down = false;
            if (was_down && !s_long_fired &&
                (now - s_press_start) >= pdMS_TO_TICKS(BUTTON_SHORT_MS)) {
                return BUTTON_EVENT_CLICK;
            }
        }
    }

    if (s_down && !s_long_fired &&
        (now - s_press_start) >= pdMS_TO_TICKS(BUTTON_LONG_MS)) {
        s_long_fired = true;
        return BUTTON_EVENT_LONG;
    }

    return BUTTON_EVENT_NONE;
}

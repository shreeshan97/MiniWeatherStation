#include "splash.h"

#include <stdio.h>

#include "app_config.h"
#include "display.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static TickType_t s_start;
static bool s_active;

void splash_start(const char *version)
{
    s_active = display_ready();
    s_start = xTaskGetTickCount();
    if (!s_active) {
        return;
    }

    display_clear();

    /* Title bar: 16 px tall, double-height inverted text. */
    display_fill_rect(0, 0, OLED_WIDTH, 16, true);
    display_text_tall_inverted(4, 0, "Weather Station");

    char buf[24];
    snprintf(buf, sizeof(buf), "v%s", version != NULL ? version : "?");
    display_text(4, 24, buf, 1);

    display_flush();
}

void splash_status(const char *message)
{
    if (!s_active) {
        return;
    }

    display_fill_rect(0, 16, OLED_WIDTH, 8, false);
    if (message != NULL) {
        display_text(4, 16, message, 1);
    }
    display_flush();

    vTaskDelay(pdMS_TO_TICKS(250));
}

void splash_finish(void)
{
    if (!s_active) {
        return;
    }

    TickType_t minimum = pdMS_TO_TICKS(SPLASH_MIN_MS);
    TickType_t elapsed = xTaskGetTickCount() - s_start;
    if (elapsed < minimum) {
        vTaskDelay(minimum - elapsed);
    }
}

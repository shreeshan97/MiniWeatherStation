#include "ui.h"

#include <stdio.h>

#include "app_config.h"
#include "display.h"

void ui_render(ui_page_t page, const bme680_reading_t *reading)
{
    char buf[32];

    display_clear();

    if (reading == NULL) {
        ui_render_error("NO DATA", "PLEASE WAIT");
        return;
    }

    if (page == UI_PAGE_CLIMATE) {
        display_text(0, 0, "TEMPERATURE", 1);

        snprintf(buf, sizeof(buf), "%.1fC", reading->temperature_c);
        display_text(0, 8, buf, 2);

        snprintf(buf, sizeof(buf), "RH %.1f%%", reading->humidity_pct);
        display_text(0, 24, buf, 1);
    } else {
        display_text(0, 0, "PRESSURE", 1);

        snprintf(buf, sizeof(buf), "%.0f", reading->pressure_hpa);
        display_text(0, 8, buf, 2);
        display_text(72, 18, "hPa", 1);

        if (reading->gas_valid) {
            snprintf(buf, sizeof(buf), "GAS %.1fk", reading->gas_kohm);
        } else {
            snprintf(buf, sizeof(buf), "GAS --");
        }
        display_text(0, 24, buf, 1);
    }

    display_flush();
}

void ui_render_error(const char *line1, const char *line2)
{
    display_clear();
    if (line1 != NULL) {
        display_text_centered(4, line1, 1);
    }
    if (line2 != NULL) {
        display_text_centered(20, line2, 1);
    }
    display_flush();
}

void ui_render_boot(void)
{
    display_clear();
    display_text_centered(4, "MINI WEATHER", 1);
    display_text_centered(20, "STATION", 1);
    display_flush();
}

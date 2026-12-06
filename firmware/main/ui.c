#include "ui.h"

#include <stdio.h>

#include "display.h"

void ui_render(ui_page_t page, const bme680_reading_t *reading, float altitude_m)
{
    char buf[24];

    display_clear();

    if (reading == NULL) {
        ui_render_error("NO DATA", "PLEASE WAIT");
        return;
    }

    if (page == UI_PAGE_CLIMATE) {
        snprintf(buf, sizeof(buf), "TMP %.1fC", reading->temperature_c);
        display_text_large(0, 0, buf);

        snprintf(buf, sizeof(buf), "HUM %.1f%%", reading->humidity_pct);
        display_text_large(0, 16, buf);
    } else if (page == UI_PAGE_PRESSURE) {
        snprintf(buf, sizeof(buf), "ALT %.0fm", altitude_m);
        display_text_large(0, 0, buf);

        snprintf(buf, sizeof(buf), "PRS %.0fhPa", reading->pressure_hpa);
        display_text_large(0, 16, buf);
    } else {
        if (!reading->has_air_quality || reading->iaq_accuracy == 0) {
            display_text_large(0, 0, "IAQ --");
            display_text_large(0, 16, "VOC --");
        } else {
            snprintf(buf, sizeof(buf), "IAQ %.0f%s", reading->iaq,
                     reading->iaq_accuracy < 3 ? "*" : "");
            display_text_large(0, 0, buf);

            snprintf(buf, sizeof(buf), "VOC %.1fppm", reading->voc_ppm);
            display_text_large(0, 16, buf);
        }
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

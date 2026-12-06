#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "display.h"
#include "font_large.h"

/* Draw a large value and a small 8x8 unit suffix. */
static void draw_value(int y, const char *value, const char *unit)
{
    display_text_large(0, y, value);
    if (unit != NULL) {
        int width = (int)strlen(value) * FONT_LARGE_ADVANCE - 2;
        display_text_medium(width + 3, y + 5, unit);
    }
}

/* IAQ line with an optional medium '*' before the value. */
static void draw_iaq(int y, float iaq, bool provisional)
{
    char buf[16];

    display_text_large(0, y, "IAQ ");

    int x = 4 * FONT_LARGE_ADVANCE; /* after "IAQ " */
    if (provisional) {
        display_text_medium(x + 2, y + 5, "*");
        x += 2 + 8 + 2;
    }

    snprintf(buf, sizeof(buf), "%.0f", iaq);
    display_text_large(x, y, buf);
}

/* VOC line: large value + medium ppm suffix. */
static void draw_voc(int y, float voc_ppm)
{
    char buf[16];

    display_text_large(0, y, "VOC ");

    int x = 4 * FONT_LARGE_ADVANCE; /* after "VOC " */
    snprintf(buf, sizeof(buf), voc_ppm >= 10.0f ? "%.0f" : "%.1f", voc_ppm);
    display_text_large(x, y, buf);

    int width = (int)strlen(buf) * FONT_LARGE_ADVANCE - 2;
    display_text_medium(x + width + 3, y + 5, "ppm");
}

void ui_render(ui_page_t page, const bme680_reading_t *reading, float altitude_m)
{
    char buf[24];

    display_clear();

    if (reading == NULL) {
        ui_render_error("NO DATA", "PLEASE WAIT");
        return;
    }

    if (page == UI_PAGE_CLIMATE) {
        snprintf(buf, sizeof(buf), "TMP %.1f", reading->temperature_c);
        draw_value(0, buf, "C");

        snprintf(buf, sizeof(buf), "HUM %.1f", reading->humidity_pct);
        draw_value(16, buf, "%");
    } else if (page == UI_PAGE_PRESSURE) {
        snprintf(buf, sizeof(buf), "ALT %.0f", altitude_m);
        draw_value(0, buf, "m");

        snprintf(buf, sizeof(buf), "PRS %.0f", reading->pressure_hpa);
        draw_value(16, buf, "hPa");
    } else {
        if (!reading->has_air_quality || reading->iaq_accuracy == 0) {
            display_text_large(0, 0, "IAQ --");
            display_text_large(0, 16, "VOC --");
        } else {
            draw_iaq(0, reading->iaq, reading->iaq_accuracy < 3);
            draw_voc(16, reading->voc_ppm);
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

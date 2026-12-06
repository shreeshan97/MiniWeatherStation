#pragma once

#include <stdbool.h>
#include "bme680.h"

typedef enum {
    UI_PAGE_CLIMATE = 0, /* temperature + humidity */
    UI_PAGE_PRESSURE,    /* altitude + pressure */
    UI_PAGE_AIR,         /* IAQ + VOC */
    UI_PAGE_COUNT,
} ui_page_t;

/** Render one data page and push it to the panel. */
void ui_render(ui_page_t page, const bme680_reading_t *reading, float altitude_m);

/** Render a two-line status/error message. */
void ui_render_error(const char *line1, const char *line2);

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

bool display_init(uint8_t i2c_addr);

void display_clear(void);
void display_flush(void);

/** Draw 8x8-font text at (x, y). scale=1 -> 8px cell, scale=2 -> 16px cell. */
void display_text(int x, int y, const char *text, int scale);

/** Draw 8x8-font text in inverse video (clears pixels), scale 1. */
void display_text_inverted(int x, int y, const char *text);

/** Draw 8x8-font text at 1.5x height (8x12) in inverse video. */
void display_text_title_inverted(int x, int y, const char *text);

/** Draw 8x8-font text at 1.5x height (8x12), normal video. */
void display_text_medium(int x, int y, const char *text);

/** Draw 10x16 large text (5x7 font at 2x), 12 px advance. */
void display_text_large(int x, int y, const char *text);

/** Draw text horizontally centred on the 128px-wide panel. */
void display_text_centered(int y, const char *text, int scale);

/** Fill (on=true) or clear (on=false) a rectangle. */
void display_fill_rect(int x, int y, int width, int height, bool on);

/** True once display_init() has succeeded. */
bool display_ready(void);
bool display_is_on(void);

/** Turn the panel on/off (SSD1306 display enable). */
void display_set_on(bool on);

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

bool display_init(uint8_t i2c_addr);

void display_clear(void);
void display_flush(void);

/** Draw 8x8-font text at (x, y). scale=1 -> 8px cell, scale=2 -> 16px cell. */
void display_text(int x, int y, const char *text, int scale);

/** Draw text horizontally centred on the 128px-wide panel. */
void display_text_centered(int y, const char *text, int scale);

/** True once display_init() has succeeded. */
bool display_ready(void);

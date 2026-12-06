#pragma once

#include <stdint.h>

/*
 * 5x7 glyphs rendered at 2x -> 10x14 pixels, in a 10x16 cell.
 * Advance = 12 px (10 px glyph + 2 px gap).
 */
#define FONT_LARGE_GLYPH_COLS  5
#define FONT_LARGE_GLYPH_ROWS  7
#define FONT_LARGE_SCALE       2
#define FONT_LARGE_ADVANCE     12
#define FONT_LARGE_CELL_H      16

/* ASCII 0x20..0x7E; bit 0 = top row, one byte per column. */
extern const uint8_t font5x7[95][FONT_LARGE_GLYPH_COLS];

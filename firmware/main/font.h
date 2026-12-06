#pragma once

#include <stdint.h>

/*
 * 8x8 monochrome bitmap font, ASCII 0x00..0x7F.
 * Author: Daniel Hepper <daniel@hepper.net>, public domain.
 * Based on Marcel Sondaar / IBM public-domain VGA fonts.
 */
extern const uint8_t font8x8_basic[128][8];

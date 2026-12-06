#pragma once

#include <stddef.h>
#include <stdint.h>

/* Serialized BSEC configuration blob (BME680, 3.3 V, 3 s LP, 4-day calibration). */
extern const uint8_t bsec_config_iaq[];
extern const size_t bsec_config_iaq_len;

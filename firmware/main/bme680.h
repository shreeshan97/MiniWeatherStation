#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"

typedef struct {
    float temperature_c;
    float humidity_pct;
    float pressure_hpa;
    float gas_kohm;
    bool gas_valid;

    /* BSEC outputs (valid once has_air_quality is set) */
    float iaq;
    float voc_ppm;
    float co2_ppm;
    uint8_t iaq_accuracy;
    bool has_air_quality;
} bme680_reading_t;

/** Add the sensor to the bus, initialise BSEC and restore its state. */
bool bme680_begin(i2c_master_bus_handle_t bus, uint8_t addr);

/**
 * Poll BSEC. Returns 1 when new outputs were produced, 0 when nothing is due,
 * and -1 on a bus/BSEC error.
 */
int bme680_poll(bme680_reading_t *out);

/** True once the BSEC library and configuration were accepted. */
bool bme680_air_quality_ready(void);

/** Report the last known BSEC calibration level (0-3). */
bool bme680_bsec_calibration(uint8_t *accuracy);

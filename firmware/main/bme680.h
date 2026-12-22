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

    /* BSEC outputs (valid once has_air_quality is set) */
    float iaq;
    float voc_ppm;
    float co2_ppm;
    uint8_t iaq_accuracy;
    bool has_air_quality;
} bme680_reading_t;

/** Add the sensor to the bus and start T/P/H-only measurements (heater off). */
bool bme680_begin(i2c_master_bus_handle_t bus, uint8_t addr);

/**
 * Initialise BSEC, restore its saved state and switch the sensor to mixed
 * LP (T/P/H, 3 s) + ULP (gas/IAQ, 300 s) operation.
 */
bool bme680_enable_air_quality(void);

/** Stop BSEC and return to T/P/H-only measurements with the heater off. */
void bme680_disable_air_quality(void);

/** Read or update the NVS-persisted Gas/IAQ enabled flag. */
bool bme680_gas_enabled(void);
bool bme680_save_gas_enabled(bool enabled);

/**
 * Poll the sensor. Returns 1 when new outputs were produced, 0 when nothing
 * is due, and -1 on a bus/BSEC error.
 */
int bme680_poll(bme680_reading_t *out);

/** True once BSEC air-quality operation is active. */
bool bme680_air_quality_ready(void);

/** Last stored/restored BSEC calibration level (0-3). */
uint8_t bme680_calibration_level(void);

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/i2c_master.h"

typedef struct {
    float temperature_c;
    float humidity_pct;
    float pressure_hpa;
    float gas_kohm;
    bool gas_valid;
} bme680_reading_t;

/** Add the sensor to the bus and run initialisation + configuration. */
bool bme680_begin(i2c_master_bus_handle_t bus, uint8_t addr);

/** Trigger one forced-mode measurement (~200 ms, blocking) and convert it. */
bool bme680_read(bme680_reading_t *out);

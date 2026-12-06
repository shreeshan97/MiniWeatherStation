#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

/** Create the shared I2C master bus. Safe to call more than once. */
esp_err_t i2c_bus_init(void);

/** Bus handle, or NULL if i2c_bus_init() has not succeeded. */
i2c_master_bus_handle_t i2c_bus_get(void);

/** Probe a single 7-bit address. */
bool i2c_bus_probe(uint8_t addr);

/** Return addr_a if present, else addr_b if present, else 0. */
uint8_t i2c_bus_find(uint8_t addr_a, uint8_t addr_b);

/** Probe 0x08..0x77 and log every device that responds. */
void i2c_bus_log_scan(void);

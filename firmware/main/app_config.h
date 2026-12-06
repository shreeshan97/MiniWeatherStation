#pragma once

#include "driver/gpio.h"

/* Shared I2C bus (see hardware/docs/hardware-map.md) */
#define APP_I2C_SDA_GPIO     GPIO_NUM_5
#define APP_I2C_SCL_GPIO     GPIO_NUM_6
#define APP_I2C_SPEED_HZ     400000

/* 0.91" 128x32 SSD1306 OLED */
#define OLED_WIDTH           128
#define OLED_HEIGHT          32
#define OLED_ADDR_PRIMARY    0x3C
#define OLED_ADDR_ALT        0x3D

/* BME680 breakout */
#define BME680_ADDR_PRIMARY  0x76
#define BME680_ADDR_ALT      0x77
#define BME680_HEATER_TEMP_C 320
#define BME680_HEATER_DUR_MS 150

/* Altitude: ISA pressure altitude referenced to standard sea level. */
#define SEA_LEVEL_PRESSURE_HPA 1013.25f

/* Timing */
#define SENSOR_PERIOD_MS     1000
#define PAGE_PERIOD_MS       3000
#define SENSOR_RETRY_MS      5000
#define SPLASH_MIN_MS        2500

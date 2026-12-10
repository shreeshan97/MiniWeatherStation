#include "app_config.h"

#include <stdio.h>

#include "altitude.h"
#include "bme680.h"
#include "button.h"
#include "display.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"
#include "splash.h"
#include "ui.h"

static const char *TAG = "app";

void app_main(void)
{
    const char *version = esp_app_get_description()->version;
    ESP_LOGI(TAG, "MiniWeatherStation v%s", version);

    button_init();

    if (i2c_bus_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus init failed, halting");
        return;
    }
    i2c_bus_log_scan();

    uint8_t oled_addr = i2c_bus_find(OLED_ADDR_PRIMARY, OLED_ADDR_ALT);
    bool display_ok = false;
    if (oled_addr != 0) {
        display_ok = display_init(oled_addr);
    } else {
        ESP_LOGE(TAG, "OLED not found (0x%02X/0x%02X)",
                 OLED_ADDR_PRIMARY, OLED_ADDR_ALT);
    }

    splash_start(version);
    splash_status("I2C OK");

    uint8_t bme_addr = i2c_bus_find(BME680_ADDR_PRIMARY, BME680_ADDR_ALT);
    bool sensor_ok = false;
    if (bme_addr != 0) {
        sensor_ok = bme680_begin(i2c_bus_get(), bme_addr);
    } else {
        ESP_LOGE(TAG, "BME680 not found (0x%02X/0x%02X)",
                 BME680_ADDR_PRIMARY, BME680_ADDR_ALT);
    }

    char status[24];
    if (sensor_ok) {
        snprintf(status, sizeof(status), "BME680 0x%02X OK", bme_addr);
    } else {
        snprintf(status, sizeof(status), "BME680 FAIL");
    }
    splash_status(status);

    char bsec_status[24];
    uint8_t cal;
    if (bme680_bsec_calibration(&cal)) {
        snprintf(bsec_status, sizeof(bsec_status), "BSEC CAL %u", cal);
    } else {
        snprintf(bsec_status, sizeof(bsec_status), "BSEC CAL --");
    }
    splash_status(bsec_status);
    splash_status("READY");
    splash_finish();

    if (display_ok && !sensor_ok) {
        ui_render_error("BME680 MISSING", "CHECK I2C WIRING");
    }

    bme680_reading_t reading = {0};
    float altitude_m = 0.0f;
    bool have_data = false;
    ui_page_t page = UI_PAGE_CLIMATE;
    bool need_render = true;

    TickType_t last_page = xTaskGetTickCount();
    TickType_t last_retry = last_page;

    while (true) {
        TickType_t now = xTaskGetTickCount();

        button_event_t ev = button_poll();
        if (ev == BUTTON_EVENT_LONG) {
            if (display_ok) {
                if (display_is_on()) {
                    display_set_on(false);
                } else {
                    display_set_on(true);
                    need_render = true;
                }
            }
        }

        if (sensor_ok) {
            int rc = bme680_poll(&reading);
            if (rc > 0) {
                altitude_m = pressure_to_altitude_m(reading.pressure_hpa);
                have_data = true;
                need_render = true;
            } else if (rc < 0) {
                ESP_LOGW(TAG, "BME680 poll failed, will retry");
                sensor_ok = false;
                last_retry = now;
                need_render = true;
            }
        } else if (bme_addr != 0 &&
                   (now - last_retry) >= pdMS_TO_TICKS(SENSOR_RETRY_MS)) {
            last_retry = now;
            sensor_ok = bme680_begin(i2c_bus_get(), bme_addr);
            if (sensor_ok) {
                ESP_LOGI(TAG, "BME680 re-initialised");
                have_data = false;
                need_render = true;
            }
        }

        if ((now - last_page) >= pdMS_TO_TICKS(PAGE_PERIOD_MS)) {
            last_page = now;
            page = (ui_page_t)((page + 1) % UI_PAGE_COUNT);
            need_render = true;
        }

        if (display_ok && need_render && display_is_on()) {
            if (!sensor_ok) {
                ui_render_error("BME680 MISSING", "CHECK I2C WIRING");
            } else if (!bme680_air_quality_ready()) {
                ui_render_error("BSEC FAIL", "CHECK CONFIG");
            } else if (!have_data) {
                ui_render_error("BSEC STARTING", "PLEASE WAIT");
            } else {
                ui_render(page, &reading, altitude_m);
            }
            need_render = false;
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_PERIOD_MS));
    }
}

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

static void splash_show_status_sequence(bool sensor_ok, uint8_t bme_addr)
{
    char status[24];

    splash_status("I2C OK");
    if (sensor_ok) {
        snprintf(status, sizeof(status), "BME680 0x%02X OK", bme_addr);
    } else {
        snprintf(status, sizeof(status), "BME680 FAIL");
    }
    splash_status(status);

    if (bme680_air_quality_ready()) {
        snprintf(status, sizeof(status), "BSEC CAL %u", bme680_calibration_level());
    } else {
        snprintf(status, sizeof(status), "IAQ OFF");
    }
    splash_status(status);
    splash_status("READING...");
}

static int poll_sensor_once(bme680_reading_t *reading, float *altitude_m,
                            bool *have_data, bool *sensor_ok,
                            TickType_t *last_retry)
{
    if (!*sensor_ok) {
        return 0;
    }
    int rc = bme680_poll(reading);
    if (rc > 0) {
        *altitude_m = pressure_to_altitude_m(reading->pressure_hpa);
        *have_data = true;
    } else if (rc < 0) {
        ESP_LOGW(TAG, "BME680 poll failed, will retry");
        *sensor_ok = false;
        *last_retry = xTaskGetTickCount();
    }
    return rc;
}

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

    uint8_t bme_addr = i2c_bus_find(BME680_ADDR_PRIMARY, BME680_ADDR_ALT);
    bool sensor_ok = false;
    if (bme_addr != 0) {
        sensor_ok = bme680_begin(i2c_bus_get(), bme_addr);
    } else {
        ESP_LOGE(TAG, "BME680 not found (0x%02X/0x%02X)",
                 BME680_ADDR_PRIMARY, BME680_ADDR_ALT);
    }

    bool air_quality_wanted = false;
    if (sensor_ok && bme680_gas_enabled()) {
        if (bme680_enable_air_quality()) {
            air_quality_wanted = true;
        } else {
            ESP_LOGW(TAG, "Saved Gas/IAQ enable failed");
        }
    }

    bme680_reading_t reading = {0};
    float altitude_m = 0.0f;
    bool have_data = false;
    TickType_t last_retry = xTaskGetTickCount();

    /* Kick off the first measurement before the splash status delays so the
     * reading time overlaps the animation instead of following it. */
    poll_sensor_once(&reading, &altitude_m, &have_data, &sensor_ok, &last_retry);

    splash_show_status_sequence(sensor_ok, bme_addr);
    bool splash_waiting_ready = true;
    ui_page_t page = UI_PAGE_CLIMATE;
    bool need_render = true;

    TickType_t last_page = xTaskGetTickCount();

    while (true) {
        TickType_t now = xTaskGetTickCount();

        button_event_t ev = button_poll();
        if (ev == BUTTON_EVENT_CLICK) {
            if (display_ok) {
                if (display_is_on()) {
                    display_set_on(false);
                } else {
                    display_set_on(true);
                    need_render = true;
                }
            }
        } else if (ev == BUTTON_EVENT_LONG) {
            if (bme680_air_quality_ready()) {
                bme680_disable_air_quality();
                air_quality_wanted = false;
                bme680_save_gas_enabled(false);
                ESP_LOGI(TAG, "Gas/IAQ disabled");
                have_data = false;
                splash_start(version);
                poll_sensor_once(&reading, &altitude_m, &have_data, &sensor_ok,
                                 &last_retry);
                splash_show_status_sequence(sensor_ok, bme_addr);
                splash_waiting_ready = true;
                page = UI_PAGE_CLIMATE;
                need_render = true;
            } else if (sensor_ok && bme680_enable_air_quality()) {
                air_quality_wanted = true;
                bme680_save_gas_enabled(true);
                ESP_LOGI(TAG, "Gas/IAQ enabled (300 s cycle)");
                have_data = false;
                splash_start(version);
                poll_sensor_once(&reading, &altitude_m, &have_data, &sensor_ok,
                                 &last_retry);
                splash_show_status_sequence(sensor_ok, bme_addr);
                splash_waiting_ready = true;
                page = UI_PAGE_CLIMATE;
                need_render = true;
            } else if (!sensor_ok) {
                ESP_LOGW(TAG, "Gas/IAQ enable failed: sensor not ready");
            }
        }

        if (sensor_ok) {
            int rc = poll_sensor_once(&reading, &altitude_m, &have_data,
                                      &sensor_ok, &last_retry);
            if (rc != 0) {
                need_render = true;
            }
        } else if (bme_addr != 0 &&
                   (now - last_retry) >= pdMS_TO_TICKS(SENSOR_RETRY_MS)) {
            last_retry = now;
            sensor_ok = bme680_begin(i2c_bus_get(), bme_addr);
            if (sensor_ok) {
                ESP_LOGI(TAG, "BME680 re-initialised");
                have_data = false;
                if (air_quality_wanted) {
                    if (!bme680_enable_air_quality()) {
                        ESP_LOGW(TAG, "Gas/IAQ re-enable failed");
                    }
                }
                if (!splash_waiting_ready) {
                    splash_start(version);
                    poll_sensor_once(&reading, &altitude_m, &have_data,
                                     &sensor_ok, &last_retry);
                    splash_show_status_sequence(sensor_ok, bme_addr);
                    splash_waiting_ready = true;
                    page = UI_PAGE_CLIMATE;
                }
                need_render = true;
            }
        }

        if (splash_waiting_ready && sensor_ok && have_data) {
            splash_status("READY");
            splash_finish();
            splash_waiting_ready = false;
            page = UI_PAGE_CLIMATE;
            now = xTaskGetTickCount();
            last_page = now;
        }

        if (!splash_waiting_ready &&
            (now - last_page) >= pdMS_TO_TICKS(PAGE_PERIOD_MS)) {
            last_page = now;
            if (bme680_air_quality_ready()) {
                page = (ui_page_t)((page + 1) % UI_PAGE_COUNT);
            } else {
                page = (page == UI_PAGE_CLIMATE) ? UI_PAGE_PRESSURE : UI_PAGE_CLIMATE;
            }
            need_render = true;
        }

        if (!splash_waiting_ready && display_ok && need_render && display_is_on()) {
            if (!sensor_ok) {
                ui_render_error("BME680 MISSING", "CHECK I2C WIRING");
            } else if (have_data) {
                ui_render(page, &reading, altitude_m);
            }
            need_render = false;
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_PERIOD_MS));
    }
}

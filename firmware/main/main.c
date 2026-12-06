#include "app_config.h"
#include "bme680.h"
#include "display.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"
#include "ui.h"

static const char *TAG = "app";

void app_main(void)
{
    ESP_LOGI(TAG, "MiniWeatherStation booting");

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

    uint8_t bme_addr = i2c_bus_find(BME680_ADDR_PRIMARY, BME680_ADDR_ALT);
    bool sensor_ok = false;
    if (bme_addr != 0) {
        sensor_ok = bme680_begin(i2c_bus_get(), bme_addr);
    } else {
        ESP_LOGE(TAG, "BME680 not found (0x%02X/0x%02X)",
                 BME680_ADDR_PRIMARY, BME680_ADDR_ALT);
    }

    if (display_ok) {
        if (sensor_ok) {
            ui_render_boot();
            vTaskDelay(pdMS_TO_TICKS(1200));
        } else {
            ui_render_error("BME680 MISSING", "CHECK I2C WIRING");
        }
    }

    bme680_reading_t reading = {0};
    bool have_data = false;
    ui_page_t page = UI_PAGE_CLIMATE;
    bool need_render = true;

    TickType_t last_page = xTaskGetTickCount();
    TickType_t last_retry = last_page;

    while (true) {
        TickType_t now = xTaskGetTickCount();

        if (sensor_ok) {
            if (bme680_read(&reading)) {
                have_data = true;
            } else {
                ESP_LOGW(TAG, "BME680 read failed, will retry");
                sensor_ok = false;
                last_retry = now;
            }
            need_render = true;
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
            page = (page == UI_PAGE_CLIMATE) ? UI_PAGE_PRESSURE : UI_PAGE_CLIMATE;
            need_render = true;
        }

        if (display_ok && need_render) {
            if (!sensor_ok) {
                ui_render_error("BME680 MISSING", "CHECK I2C WIRING");
            } else if (!have_data) {
                ui_render_error("BME680 STARTING", "PLEASE WAIT");
            } else {
                ui_render(page, &reading);
            }
            need_render = false;
        }

        vTaskDelay(pdMS_TO_TICKS(SENSOR_PERIOD_MS));
    }
}

/*
 * Minimal I2C bus scanner for the MiniWeatherStation bring-up.
 *
 * Probes every 7-bit address on the shared bus (SDA=GPIO5, SCL=GPIO6) and
 * reports which devices answer, together with the addresses we expect:
 *   - SSD1306 OLED : 0x3C or 0x3D
 *   - BME680       : 0x76 or 0x77
 *
 * Build/flash:
 *   idf.py set-target esp32c3
 *   idf.py build flash monitor -p /dev/ttyACM0
 */

#include <stdbool.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_SDA_GPIO   GPIO_NUM_5
#define I2C_SCL_GPIO   GPIO_NUM_6
#define I2C_FREQ_HZ    100000
#define PROBE_TIMEOUT  50  /* ms */

#define OLED_ADDR_A    0x3C
#define OLED_ADDR_B    0x3D
#define BME680_ADDR_A  0x76
#define BME680_ADDR_B  0x77

static const char *TAG = "i2c-scan";

static bool addr_found(uint8_t addr, const uint8_t *found, int count)
{
    for (int i = 0; i < count; i++) {
        if (found[i] == addr) {
            return true;
        }
    }
    return false;
}

static void scan_once(i2c_master_bus_handle_t bus)
{
    uint8_t found[128];
    int count = 0;

    ESP_LOGI(TAG, "Scanning 7-bit addresses 0x08..0x77 ...");

    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(bus, addr, PROBE_TIMEOUT) == ESP_OK) {
            ESP_LOGI(TAG, "  device responded at 0x%02X", addr);
            if (count < (int)sizeof(found)) {
                found[count++] = addr;
            }
        }
    }

    if (count == 0) {
        ESP_LOGW(TAG, "No devices found. Check wiring, 3V3 power and pull-ups.");
    } else {
        ESP_LOGI(TAG, "Scan complete: %d device(s) on the bus", count);
    }

    bool oled = addr_found(OLED_ADDR_A, found, count) ||
                addr_found(OLED_ADDR_B, found, count);
    bool bme = addr_found(BME680_ADDR_A, found, count) ||
               addr_found(BME680_ADDR_B, found, count);

    ESP_LOGI(TAG, "OLED (0x%02X/0x%02X): %s", OLED_ADDR_A, OLED_ADDR_B,
             oled ? "DETECTED" : "MISSING");
    ESP_LOGI(TAG, "BME680 (0x%02X/0x%02X): %s", BME680_ADDR_A, BME680_ADDR_B,
             bme ? "DETECTED" : "MISSING");
}

void app_main(void)
{
    ESP_LOGI(TAG, "I2C scanner: SDA=GPIO%d SCL=GPIO%d @ %d Hz",
             I2C_SDA_GPIO, I2C_SCL_GPIO, I2C_FREQ_HZ);

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = -1, /* auto-select a free controller */
        .sda_io_num = I2C_SDA_GPIO,
        .scl_io_num = I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    i2c_master_bus_handle_t bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));

    while (true) {
        scan_once(bus);
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

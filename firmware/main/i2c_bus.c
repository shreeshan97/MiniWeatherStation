#include "i2c_bus.h"

#include "app_config.h"
#include "esp_log.h"

static const char *TAG = "i2c";

static i2c_master_bus_handle_t s_bus;

esp_err_t i2c_bus_init(void)
{
    if (s_bus != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_config_t cfg = {
        .i2c_port = -1, /* auto-select a free controller */
        .sda_io_num = APP_I2C_SDA_GPIO,
        .scl_io_num = APP_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus failed: %s", esp_err_to_name(err));
        s_bus = NULL;
    }
    return err;
}

i2c_master_bus_handle_t i2c_bus_get(void)
{
    return s_bus;
}

static bool i2c_bus_probe(uint8_t addr)
{
    if (s_bus == NULL) {
        return false;
    }
    return i2c_master_probe(s_bus, addr, 50) == ESP_OK;
}

uint8_t i2c_bus_find(uint8_t addr_a, uint8_t addr_b)
{
    if (i2c_bus_probe(addr_a)) {
        return addr_a;
    }
    if (i2c_bus_probe(addr_b)) {
        return addr_b;
    }
    return 0;
}

void i2c_bus_log_scan(void)
{
    if (s_bus == NULL) {
        return;
    }

    int found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_bus_probe(addr)) {
            ESP_LOGI(TAG, "device responded at 0x%02X", addr);
            found++;
        }
    }
    ESP_LOGI(TAG, "scan complete: %d device(s)", found);
}

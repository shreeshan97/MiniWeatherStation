#include "bme680.h"

#include <string.h>

#include "app_config.h"
#include "bme68x.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bme680";

#define BME680_TRANSFER_TIMEOUT_MS 100

static i2c_master_dev_handle_t s_i2c_dev;
static struct bme68x_dev s_dev;
static struct bme68x_conf s_conf;
static bool s_ready;

static int8_t bme680_i2c_read(uint8_t reg_addr, uint8_t *reg_data, uint32_t length,
                              void *intf_ptr)
{
    i2c_master_dev_handle_t dev = *(i2c_master_dev_handle_t *)intf_ptr;
    esp_err_t err = i2c_master_transmit_receive(dev, &reg_addr, 1, reg_data, length,
                                                BME680_TRANSFER_TIMEOUT_MS);
    return (err == ESP_OK) ? BME68X_OK : BME68X_E_COM_FAIL;
}

static int8_t bme680_i2c_write(uint8_t reg_addr, const uint8_t *reg_data, uint32_t length,
                               void *intf_ptr)
{
    i2c_master_dev_handle_t dev = *(i2c_master_dev_handle_t *)intf_ptr;
    uint8_t buf[32];

    if (length + 1 > sizeof(buf)) {
        return BME68X_E_INVALID_LENGTH;
    }

    buf[0] = reg_addr;
    memcpy(&buf[1], reg_data, length);

    esp_err_t err = i2c_master_transmit(dev, buf, length + 1, BME680_TRANSFER_TIMEOUT_MS);
    return (err == ESP_OK) ? BME68X_OK : BME68X_E_COM_FAIL;
}

static void bme680_delay_us(uint32_t period_us, void *intf_ptr)
{
    (void)intf_ptr;
    if (period_us < 1000) {
        esp_rom_delay_us(period_us);
    } else {
        vTaskDelay(pdMS_TO_TICKS((period_us + 999) / 1000));
    }
}

static void bme680_release(void)
{
    if (s_i2c_dev != NULL) {
        i2c_master_bus_rm_device(s_i2c_dev);
        s_i2c_dev = NULL;
    }
    s_ready = false;
}

bool bme680_begin(i2c_master_bus_handle_t bus, uint8_t addr)
{
    bme680_release();

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = APP_I2C_SPEED_HZ,
    };

    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_i2c_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "failed to add device 0x%02X: %s", addr, esp_err_to_name(err));
        s_i2c_dev = NULL;
        return false;
    }

    memset(&s_dev, 0, sizeof(s_dev));
    s_dev.intf = BME68X_I2C_INTF;
    s_dev.intf_ptr = &s_i2c_dev;
    s_dev.read = bme680_i2c_read;
    s_dev.write = bme680_i2c_write;
    s_dev.delay_us = bme680_delay_us;
    s_dev.amb_temp = 25;

    int8_t rslt = bme68x_init(&s_dev);
    if (rslt != BME68X_OK) {
        ESP_LOGE(TAG, "bme68x_init failed at 0x%02X (rslt=%d)", addr, rslt);
        bme680_release();
        return false;
    }

    s_conf = (struct bme68x_conf){
        .os_hum = BME68X_OS_2X,
        .os_temp = BME68X_OS_2X,
        .os_pres = BME68X_OS_4X,
        .filter = BME68X_FILTER_SIZE_3,
        .odr = BME68X_ODR_NONE, /* not used in forced mode */
    };

    rslt = bme68x_set_conf(&s_conf, &s_dev);
    if (rslt != BME68X_OK) {
        ESP_LOGE(TAG, "bme68x_set_conf failed (rslt=%d)", rslt);
        bme680_release();
        return false;
    }

    struct bme68x_heatr_conf heatr_conf = {
        .enable = BME68X_ENABLE,
        .heatr_temp = BME680_HEATER_TEMP_C,
        .heatr_dur = BME680_HEATER_DUR_MS,
    };

    rslt = bme68x_set_heatr_conf(BME68X_FORCED_MODE, &heatr_conf, &s_dev);
    if (rslt != BME68X_OK) {
        ESP_LOGE(TAG, "bme68x_set_heatr_conf failed (rslt=%d)", rslt);
        bme680_release();
        return false;
    }

    s_ready = true;
    ESP_LOGI(TAG, "BME680 ready at 0x%02X (chip id 0x%02X)", addr, s_dev.chip_id);
    return true;
}

bool bme680_read(bme680_reading_t *out)
{
    if (!s_ready || out == NULL) {
        return false;
    }

    int8_t rslt = bme68x_set_op_mode(BME68X_FORCED_MODE, &s_dev);
    if (rslt != BME68X_OK) {
        ESP_LOGW(TAG, "set_op_mode failed (rslt=%d)", rslt);
        return false;
    }

    uint32_t duration_us = bme68x_get_meas_dur(BME68X_FORCED_MODE, &s_conf, &s_dev);
    duration_us += (uint32_t)BME680_HEATER_DUR_MS * 1000u;
    s_dev.delay_us(duration_us, s_dev.intf_ptr);

    struct bme68x_data data;
    uint8_t n_data = 0;
    memset(&data, 0, sizeof(data));

    rslt = bme68x_get_data(BME68X_FORCED_MODE, &data, &n_data, &s_dev);
    if (rslt != BME68X_OK || n_data == 0) {
        ESP_LOGW(TAG, "no measurement data (rslt=%d, n=%u)", rslt, n_data);
        return false;
    }

    out->temperature_c = (float)data.temperature / 100.0f;
    out->pressure_hpa = (float)data.pressure / 100.0f;
    out->humidity_pct = (float)data.humidity / 1000.0f;
    out->gas_kohm = (float)data.gas_resistance / 1000.0f;
    out->gas_valid = (data.status & BME68X_GASM_VALID_MSK) != 0 &&
                     data.gas_resistance > 0;

    ESP_LOGI(TAG, "%.2f C, %.2f %%RH, %.1f hPa, %.1f kOhm",
             out->temperature_c, out->humidity_pct, out->pressure_hpa, out->gas_kohm);
    return true;
}

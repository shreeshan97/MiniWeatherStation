#include "bme680.h"

#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "bme68x.h"
#include "bsec_config.h"
#include "bsec_datatypes.h"
#include "bsec_interface.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "bme680";

#define BME680_TRANSFER_TIMEOUT_MS 100
#define BSEC_SAVE_PERIOD_US        (6LL * 60 * 60 * 1000000LL)
#define NVS_NAMESPACE              "weather"
#define NVS_KEY_STATE              "bsec_state"
#define NVS_KEY_ACCURACY           "bsec_acc"

static i2c_master_dev_handle_t s_i2c_dev;
static struct bme68x_dev s_dev;
static struct bme68x_conf s_conf;
static bool s_sensor_ready;

static bool s_bsec_ready;
static uint8_t s_calibration_accuracy;
static bool s_calibration_known;
static int64_t s_next_call_ns;
static bsec_output_t s_outputs[BSEC_NUMBER_OUTPUTS];
static uint8_t s_n_outputs;
static uint8_t s_last_accuracy;
static int64_t s_last_save_us;

static bool s_nvs_ready;
static nvs_handle_t s_nvs;

static uint8_t s_work[BSEC_MAX_WORKBUFFER_SIZE];

static uint32_t state_hash(const uint8_t *data, uint32_t length)
{
    uint32_t hash = 2166136261u; /* FNV-1a */
    for (uint32_t i = 0; i < length; i++) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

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
    s_sensor_ready = false;
    s_bsec_ready = false;
}

static void nvs_init_once(void)
{
    if (s_nvs_ready) {
        return;
    }

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "erasing NVS: %s", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS init failed: %s", esp_err_to_name(err));
        return;
    }

    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &s_nvs) == ESP_OK) {
        s_nvs_ready = true;
    }
}

static void bsec_restore_state(void)
{
    if (!s_nvs_ready) {
        return;
    }

    size_t length = BSEC_MAX_STATE_BLOB_SIZE;
    uint8_t state[BSEC_MAX_STATE_BLOB_SIZE];

    esp_err_t err = nvs_get_blob(s_nvs, NVS_KEY_STATE, state, &length);
    if (err == ESP_OK && length > 0) {
        ESP_LOGI(TAG, "BSEC state loaded: %u bytes, hash %08X",
                 (unsigned)length, (unsigned)state_hash(state, (uint32_t)length));
        bsec_library_return_t rslt = bsec_set_state(state, (uint32_t)length,
                                                    s_work, sizeof(s_work));
        if (rslt == BSEC_OK) {
            ESP_LOGI(TAG, "BSEC state restored (%u bytes)", (unsigned)length);
        } else {
            ESP_LOGW(TAG, "BSEC state restore failed (%d)", rslt);
        }
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "NVS state read failed: %s", esp_err_to_name(err));
    }

    uint8_t accuracy;
    if (nvs_get_u8(s_nvs, NVS_KEY_ACCURACY, &accuracy) == ESP_OK) {
        s_calibration_accuracy = accuracy;
        s_calibration_known = true;
        ESP_LOGI(TAG, "BSEC calibration level restored: %u/3", accuracy);
    }
}

static void bsec_save_state(uint8_t accuracy)
{
    if (!s_nvs_ready) {
        return;
    }

    int64_t now = esp_timer_get_time();
    bool changed = accuracy != s_last_accuracy;
    bool due = s_last_save_us == 0 || (now - s_last_save_us) >= BSEC_SAVE_PERIOD_US;
    if (!changed && !due) {
        return;
    }

    uint8_t state[BSEC_MAX_STATE_BLOB_SIZE];
    uint32_t length = BSEC_MAX_STATE_BLOB_SIZE;
    bsec_library_return_t rslt = bsec_get_state(0, state, sizeof(state),
                                                s_work, sizeof(s_work), &length);
    if (rslt == BSEC_OK) {
        uint32_t hash = state_hash(state, length);
        esp_err_t blob_err = nvs_set_blob(s_nvs, NVS_KEY_STATE, state, length);
        esp_err_t acc_err = nvs_set_u8(s_nvs, NVS_KEY_ACCURACY, accuracy);
        esp_err_t commit_err = nvs_commit(s_nvs);
        if (blob_err == ESP_OK && acc_err == ESP_OK && commit_err == ESP_OK) {
            s_calibration_accuracy = accuracy;
            s_calibration_known = true;
            ESP_LOGI(TAG, "BSEC state saved (%u bytes, hash %08X, accuracy %u)",
                     (unsigned)length, (unsigned)hash, accuracy);
            s_last_accuracy = accuracy;
            s_last_save_us = now;
        } else {
            ESP_LOGE(TAG, "BSEC state save failed: blob=%s acc=%s commit=%s",
                     esp_err_to_name(blob_err), esp_err_to_name(acc_err),
                     esp_err_to_name(commit_err));
        }
    }
}

bool bme680_air_quality_ready(void)
{
    return s_bsec_ready;
}

bool bme680_bsec_calibration(uint8_t *accuracy)
{
    if (!s_calibration_known || accuracy == NULL) {
        return false;
    }
    *accuracy = s_calibration_accuracy;
    return true;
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
    s_sensor_ready = true;

    s_conf = (struct bme68x_conf){
        .os_hum = BME68X_OS_2X,
        .os_temp = BME68X_OS_2X,
        .os_pres = BME68X_OS_4X,
        .filter = BME68X_FILTER_SIZE_3,
        .odr = BME68X_ODR_NONE,
    };

    nvs_init_once();
    s_next_call_ns = 0;
    s_n_outputs = 0;
    s_last_accuracy = 0xFF;
    s_last_save_us = 0;
    s_calibration_known = false;

    bsec_library_return_t bsec_rslt = bsec_init();
    if (bsec_rslt != BSEC_OK) {
        ESP_LOGE(TAG, "bsec_init failed (%d)", bsec_rslt);
        return true; /* sensor still works for T/P/H */
    }

    bsec_version_t version;
    if (bsec_get_version(&version) == BSEC_OK) {
        ESP_LOGI(TAG, "BSEC version %u.%u.%u", version.major, version.minor,
                 version.major_bugfix);
    }

    bsec_rslt = bsec_set_configuration(bsec_config_iaq, bsec_config_iaq_len,
                                       s_work, sizeof(s_work));
    if (bsec_rslt != BSEC_OK) {
        ESP_LOGE(TAG, "bsec_set_configuration failed (%d)", bsec_rslt);
        return true;
    }
    ESP_LOGI(TAG, "BSEC config applied: %u bytes", (unsigned)bsec_config_iaq_len);

    bsec_restore_state();

    bsec_sensor_configuration_t requested[BSEC_NUMBER_OUTPUTS];
    uint8_t n_requested = 0;
    const uint8_t ids[] = {
        BSEC_OUTPUT_IAQ,
        BSEC_OUTPUT_BREATH_VOC_EQUIVALENT,
        BSEC_OUTPUT_CO2_EQUIVALENT,
        BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE,
        BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY,
        BSEC_OUTPUT_RAW_PRESSURE,
        BSEC_OUTPUT_RAW_GAS,
    };
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        requested[n_requested].sensor_id = ids[i];
        requested[n_requested].sample_rate = BSEC_SAMPLE_RATE_LP;
        n_requested++;
    }

    bsec_sensor_configuration_t required[BSEC_MAX_PHYSICAL_SENSOR];
    uint8_t n_required = BSEC_MAX_PHYSICAL_SENSOR;
    bsec_rslt = bsec_update_subscription(requested, n_requested, required, &n_required);
    if (bsec_rslt != BSEC_OK) {
        ESP_LOGE(TAG, "bsec_update_subscription failed (%d)", bsec_rslt);
        return true;
    }

    s_bsec_ready = true;
    ESP_LOGI(TAG, "BME680 + BSEC ready at 0x%02X (chip id 0x%02X)", addr, s_dev.chip_id);
    return true;
}

static bool add_input(bsec_input_t *inputs, uint8_t *n, int64_t ts,
                      uint8_t sensor_id, float signal)
{
    inputs[*n].time_stamp = ts;
    inputs[*n].signal = signal;
    inputs[*n].signal_dimensions = 1;
    inputs[*n].sensor_id = sensor_id;
    (*n)++;
    return true;
}

int bme680_poll(bme680_reading_t *out)
{
    if (!s_sensor_ready || out == NULL) {
        return -1;
    }
    if (!s_bsec_ready) {
        return 0;
    }

    int64_t now_ns = esp_timer_get_time() * 1000;
    if (s_next_call_ns != 0 && now_ns < s_next_call_ns) {
        return 0;
    }

    bsec_bme_settings_t settings;
    memset(&settings, 0, sizeof(settings));
    bsec_library_return_t bsec_rslt = bsec_sensor_control(now_ns, &settings);
    if (bsec_rslt != BSEC_OK) {
        ESP_LOGW(TAG, "bsec_sensor_control failed (%d)", bsec_rslt);
        return -1;
    }
    s_next_call_ns = settings.next_call;

    if (!settings.trigger_measurement) {
        return 0;
    }

    s_conf.os_hum = settings.humidity_oversampling;
    s_conf.os_temp = settings.temperature_oversampling;
    s_conf.os_pres = settings.pressure_oversampling;
    s_conf.filter = BME68X_FILTER_SIZE_3;
    s_conf.odr = BME68X_ODR_NONE;

    if (bme68x_set_conf(&s_conf, &s_dev) != BME68X_OK) {
        return -1;
    }

    struct bme68x_heatr_conf heatr = {
        .enable = settings.run_gas ? BME68X_ENABLE : BME68X_DISABLE,
        .heatr_temp = settings.heater_temperature,
        .heatr_dur = settings.heater_duration,
    };
    if (bme68x_set_heatr_conf(BME68X_FORCED_MODE, &heatr, &s_dev) != BME68X_OK) {
        return -1;
    }
    if (bme68x_set_op_mode(BME68X_FORCED_MODE, &s_dev) != BME68X_OK) {
        return -1;
    }

    uint32_t duration_us = bme68x_get_meas_dur(BME68X_FORCED_MODE, &s_conf, &s_dev);
    if (settings.run_gas) {
        duration_us += (uint32_t)settings.heater_duration * 1000u;
    }
    s_dev.delay_us(duration_us, s_dev.intf_ptr);

    struct bme68x_data data;
    uint8_t n_data = 0;
    memset(&data, 0, sizeof(data));

    for (int attempt = 0; attempt < 5; attempt++) {
        if (bme68x_get_data(BME68X_FORCED_MODE, &data, &n_data, &s_dev) == BME68X_OK &&
            n_data > 0) {
            break;
        }
        s_dev.delay_us(20000, s_dev.intf_ptr);
    }
    if (n_data == 0) {
        ESP_LOGW(TAG, "no measurement data");
        return 0;
    }

    bsec_input_t inputs[BSEC_MAX_PHYSICAL_SENSOR];
    uint8_t n_inputs = 0;

    if (settings.process_data & BSEC_PROCESS_TEMPERATURE) {
        add_input(inputs, &n_inputs, now_ns, BSEC_INPUT_TEMPERATURE,
                  (float)data.temperature / 100.0f);
    }
    if (settings.process_data & BSEC_PROCESS_HUMIDITY) {
        add_input(inputs, &n_inputs, now_ns, BSEC_INPUT_HUMIDITY,
                  (float)data.humidity / 1000.0f);
    }
    if (settings.process_data & BSEC_PROCESS_PRESSURE) {
        add_input(inputs, &n_inputs, now_ns, BSEC_INPUT_PRESSURE,
                  (float)data.pressure);
    }
    if ((settings.process_data & BSEC_PROCESS_GAS) &&
        (data.status & BME68X_GASM_VALID_MSK)) {
        add_input(inputs, &n_inputs, now_ns, BSEC_INPUT_GASRESISTOR,
                  (float)data.gas_resistance);
    }
    if ((settings.process_data & BSEC_PROCESS_PROFILE_PART) &&
        (data.status & BME68X_GASM_VALID_MSK)) {
        add_input(inputs, &n_inputs, now_ns, BSEC_INPUT_PROFILE_PART, 0.0f);
    }

    if (n_inputs == 0) {
        return 0;
    }

    s_n_outputs = BSEC_NUMBER_OUTPUTS;
    bsec_rslt = bsec_do_steps(inputs, n_inputs, s_outputs, &s_n_outputs);
    if (bsec_rslt != BSEC_OK || s_n_outputs == 0) {
        ESP_LOGW(TAG, "bsec_do_steps failed (%d, n=%u)", bsec_rslt, s_n_outputs);
        return 0;
    }

    bme680_reading_t reading = *out;
    bool got_iaq = false;

    for (uint8_t i = 0; i < s_n_outputs; i++) {
        const bsec_output_t *o = &s_outputs[i];
        switch (o->sensor_id) {
        case BSEC_OUTPUT_IAQ:
            reading.iaq = o->signal;
            reading.iaq_accuracy = o->accuracy;
            reading.has_air_quality = true;
            got_iaq = true;
            break;
        case BSEC_OUTPUT_BREATH_VOC_EQUIVALENT:
            reading.voc_ppm = o->signal;
            break;
        case BSEC_OUTPUT_CO2_EQUIVALENT:
            reading.co2_ppm = o->signal;
            break;
        case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE:
            reading.temperature_c = o->signal;
            break;
        case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY:
            reading.humidity_pct = o->signal;
            break;
        case BSEC_OUTPUT_RAW_PRESSURE:
            reading.pressure_hpa = o->signal / 100.0f;
            break;
        case BSEC_OUTPUT_RAW_GAS:
            reading.gas_kohm = o->signal / 1000.0f;
            reading.gas_valid = true;
            break;
        default:
            break;
        }
    }

    /* Fall back to the raw measurement if BSEC did not provide T/P/H. */
    if (!got_iaq && !reading.has_air_quality) {
        reading.temperature_c = (float)data.temperature / 100.0f;
        reading.humidity_pct = (float)data.humidity / 1000.0f;
        reading.pressure_hpa = (float)data.pressure / 100.0f;
    }

    *out = reading;
    bsec_save_state(reading.iaq_accuracy);

    ESP_LOGI(TAG, "%.2f C, %.2f %%RH, %.1f hPa, %.1f kOhm, IAQ %.0f (acc %u), VOC %.2f ppm, CO2 %.0f ppm",
             reading.temperature_c, reading.humidity_pct, reading.pressure_hpa,
             reading.gas_kohm, reading.iaq, reading.iaq_accuracy,
             reading.voc_ppm, reading.co2_ppm);
    return 1;
}

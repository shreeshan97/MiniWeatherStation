#include "bme680.h"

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
#define NVS_KEY_GAS_ENABLED        "gas_enabled"

static i2c_master_dev_handle_t s_i2c_dev;
static struct bme68x_dev s_dev;
static struct bme68x_conf s_conf;
static bool s_sensor_ready;

static bool s_bsec_ready;
static uint8_t s_stored_accuracy;
static int64_t s_next_call_ns;
static bsec_output_t s_outputs[BSEC_NUMBER_OUTPUTS];
static int64_t s_last_save_us;
static bool s_have_temp;
static bool s_have_hum;
static bool s_have_pres;

static bool s_nvs_ready;
static nvs_handle_t s_nvs;

static uint8_t s_work[BSEC_MAX_WORKBUFFER_SIZE];

/* BSEC return codes: < 0 error, 0 OK, > 0 warning (operation still valid). */
static bool bsec_ok_or_warn(bsec_library_return_t rslt, const char *what)
{
    if (rslt > BSEC_OK) {
        ESP_LOGW(TAG, "%s warning (%d)", what, rslt);
        return true;
    }
    if (rslt < BSEC_OK) {
        ESP_LOGE(TAG, "%s failed (%d)", what, rslt);
        return false;
    }
    return true;
}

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

static void reset_bsec_tracking(void)
{
    s_stored_accuracy = 0;
    s_next_call_ns = 0;
    s_last_save_us = esp_timer_get_time();
    s_have_temp = false;
    s_have_hum = false;
    s_have_pres = false;
}

static void configure_environment_defaults(void)
{
    s_conf = (struct bme68x_conf){
        .os_hum = BME68X_OS_2X,
        .os_temp = BME68X_OS_2X,
        .os_pres = BME68X_OS_4X,
        .filter = BME68X_FILTER_SIZE_3,
        .odr = BME68X_ODR_NONE,
    };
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

    bool state_restored = false;
    size_t length = BSEC_MAX_STATE_BLOB_SIZE;
    uint8_t state[BSEC_MAX_STATE_BLOB_SIZE];

    esp_err_t err = nvs_get_blob(s_nvs, NVS_KEY_STATE, state, &length);
    if (err == ESP_OK && length > 0) {
        ESP_LOGI(TAG, "BSEC state loaded: %u bytes, hash %08X",
                 (unsigned)length, (unsigned)state_hash(state, (uint32_t)length));
        bsec_library_return_t rslt = bsec_set_state(state, (uint32_t)length,
                                                    s_work, sizeof(s_work));
        if (bsec_ok_or_warn(rslt, "BSEC state restore")) {
            state_restored = true;
            ESP_LOGI(TAG, "BSEC state restored (%u bytes)", (unsigned)length);
        }
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "NVS state read failed: %s", esp_err_to_name(err));
    }

    uint8_t accuracy;
    if (nvs_get_u8(s_nvs, NVS_KEY_ACCURACY, &accuracy) == ESP_OK) {
        ESP_LOGI(TAG, "BSEC calibration level restored: %u/3", accuracy);
        if (state_restored) {
            s_stored_accuracy = accuracy;
        }
    }
}

static void bsec_save_state(uint8_t accuracy)
{
    if (!s_nvs_ready || accuracy == 0) {
        return;
    }

    /* Never let a transient lower accuracy during post-restore revalidation
     * overwrite a higher saved calibration level. */
    if (accuracy < s_stored_accuracy) {
        return;
    }

    int64_t now = esp_timer_get_time();
    bool changed = accuracy != s_stored_accuracy;
    bool due = (now - s_last_save_us) >= BSEC_SAVE_PERIOD_US;
    if (!changed && !due) {
        return;
    }

    uint8_t state[BSEC_MAX_STATE_BLOB_SIZE];
    uint32_t length = BSEC_MAX_STATE_BLOB_SIZE;
    bsec_library_return_t rslt = bsec_get_state(0, state, sizeof(state),
                                                s_work, sizeof(s_work), &length);
    if (bsec_ok_or_warn(rslt, "BSEC get state")) {
        uint32_t hash = state_hash(state, length);
        esp_err_t blob_err = nvs_set_blob(s_nvs, NVS_KEY_STATE, state, length);
        esp_err_t acc_err = nvs_set_u8(s_nvs, NVS_KEY_ACCURACY, accuracy);
        esp_err_t commit_err = nvs_commit(s_nvs);
        if (blob_err == ESP_OK && acc_err == ESP_OK && commit_err == ESP_OK) {
            ESP_LOGI(TAG, "BSEC state saved (%u bytes, hash %08X, accuracy %u)",
                     (unsigned)length, (unsigned)hash, accuracy);
            s_stored_accuracy = accuracy;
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

uint8_t bme680_calibration_level(void)
{
    return s_stored_accuracy;
}

bool bme680_gas_enabled(void)
{
    if (!s_nvs_ready) {
        return false;
    }
    uint8_t enabled = 0;
    return nvs_get_u8(s_nvs, NVS_KEY_GAS_ENABLED, &enabled) == ESP_OK && enabled != 0;
}

bool bme680_save_gas_enabled(bool enabled)
{
    if (!s_nvs_ready) {
        return false;
    }
    esp_err_t err = nvs_set_u8(s_nvs, NVS_KEY_GAS_ENABLED, enabled ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_commit(s_nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gas_enabled save failed: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "gas_enabled=%u saved", enabled ? 1u : 0u);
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

    configure_environment_defaults();

    nvs_init_once();
    reset_bsec_tracking();

    ESP_LOGI(TAG, "BME680 ready at 0x%02X (chip id 0x%02X), T/P/H only, heater off",
             addr, s_dev.chip_id);
    return true;
}

bool bme680_enable_air_quality(void)
{
    if (!s_sensor_ready) {
        return false;
    }
    if (s_bsec_ready) {
        return true;
    }

    reset_bsec_tracking();

    bsec_library_return_t bsec_rslt = bsec_init();
    if (!bsec_ok_or_warn(bsec_rslt, "bsec_init")) {
        return false;
    }

    bsec_version_t version;
    if (bsec_get_version(&version) == BSEC_OK) {
        ESP_LOGI(TAG, "BSEC version %u.%u.%u", version.major, version.minor,
                 version.major_bugfix);
    }

    bsec_rslt = bsec_set_configuration(bsec_config_iaq, bsec_config_iaq_len,
                                       s_work, sizeof(s_work));
    if (!bsec_ok_or_warn(bsec_rslt, "bsec_set_configuration")) {
        return false;
    }
    ESP_LOGI(TAG, "BSEC config applied: %u bytes", (unsigned)bsec_config_iaq_len);

    bsec_restore_state();

    /* Mixed rates: T/P/H every 3 s (LP), gas outputs every 300 s (ULP).
     * All outputs that need the gas heater must share the ULP rate. */
    const struct {
        uint8_t id;
        float rate;
    } subs[] = {
        {BSEC_OUTPUT_IAQ, BSEC_SAMPLE_RATE_ULP},
        {BSEC_OUTPUT_BREATH_VOC_EQUIVALENT, BSEC_SAMPLE_RATE_ULP},
        {BSEC_OUTPUT_CO2_EQUIVALENT, BSEC_SAMPLE_RATE_ULP},
        {BSEC_OUTPUT_RAW_GAS, BSEC_SAMPLE_RATE_ULP},
        {BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE, BSEC_SAMPLE_RATE_LP},
        {BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY, BSEC_SAMPLE_RATE_LP},
        {BSEC_OUTPUT_RAW_PRESSURE, BSEC_SAMPLE_RATE_LP},
    };

    bsec_sensor_configuration_t requested[sizeof(subs) / sizeof(subs[0])];
    uint8_t n_requested = 0;
    for (size_t i = 0; i < sizeof(subs) / sizeof(subs[0]); i++) {
        requested[n_requested].sensor_id = subs[i].id;
        requested[n_requested].sample_rate = subs[i].rate;
        n_requested++;
    }

    bsec_sensor_configuration_t required[BSEC_MAX_PHYSICAL_SENSOR];
    uint8_t n_required = BSEC_MAX_PHYSICAL_SENSOR;
    bsec_rslt = bsec_update_subscription(requested, n_requested, required, &n_required);
    /* Warning 14 (sample-rate mismatch) is expected with mixed LP/ULP rates. */
    if (!bsec_ok_or_warn(bsec_rslt, "bsec_update_subscription")) {
        return false;
    }

    s_bsec_ready = true;
    ESP_LOGI(TAG, "BSEC ready: T/P/H LP (3 s), gas/IAQ ULP (300 s)");
    return true;
}

void bme680_disable_air_quality(void)
{
    if (!s_bsec_ready) {
        return;
    }
    s_bsec_ready = false;
    reset_bsec_tracking();
    configure_environment_defaults();
    ESP_LOGI(TAG, "BSEC disabled: T/P/H only, heater off");
}

static void add_input(bsec_input_t *inputs, uint8_t *n, int64_t ts,
                      uint8_t sensor_id, float signal)
{
    inputs[*n].time_stamp = ts;
    inputs[*n].signal = signal;
    inputs[*n].signal_dimensions = 1;
    inputs[*n].sensor_id = sensor_id;
    (*n)++;
}

/* Run one forced-mode TPH(G) measurement using the current s_conf. */
static int trigger_forced_measurement(bool run_gas, uint16_t heater_temp,
                                      uint16_t heater_dur,
                                      struct bme68x_data *data)
{
    if (bme68x_set_conf(&s_conf, &s_dev) != BME68X_OK) {
        return -1;
    }

    struct bme68x_heatr_conf heatr = {
        .enable = run_gas ? BME68X_ENABLE : BME68X_DISABLE,
        .heatr_temp = heater_temp,
        .heatr_dur = heater_dur,
    };
    if (bme68x_set_heatr_conf(BME68X_FORCED_MODE, &heatr, &s_dev) != BME68X_OK) {
        return -1;
    }
    if (bme68x_set_op_mode(BME68X_FORCED_MODE, &s_dev) != BME68X_OK) {
        return -1;
    }

    uint32_t duration_us = bme68x_get_meas_dur(BME68X_FORCED_MODE, &s_conf, &s_dev);
    if (run_gas) {
        duration_us += (uint32_t)heater_dur * 1000u;
    }
    s_dev.delay_us(duration_us, s_dev.intf_ptr);

    uint8_t n_data = 0;
    memset(data, 0, sizeof(*data));
    for (int attempt = 0; attempt < 5; attempt++) {
        if (bme68x_get_data(BME68X_FORCED_MODE, data, &n_data, &s_dev) == BME68X_OK &&
            n_data > 0) {
            return 1;
        }
        s_dev.delay_us(20000, s_dev.intf_ptr);
    }

    ESP_LOGW(TAG, "no measurement data");
    return 0;
}

static int poll_environment(bme680_reading_t *out, int64_t now_ns)
{
    s_next_call_ns = now_ns + (int64_t)SENSOR_PERIOD_MS * 1000000LL;

    struct bme68x_data data;
    int rc = trigger_forced_measurement(false, 300, 100, &data);
    if (rc <= 0) {
        return rc;
    }

    bme680_reading_t reading = *out;
    reading.temperature_c = (float)data.temperature / 100.0f;
    reading.humidity_pct = (float)data.humidity / 1000.0f;
    reading.pressure_hpa = (float)data.pressure / 100.0f;
    reading.gas_kohm = 0.0f;
    reading.iaq = 0.0f;
    reading.voc_ppm = 0.0f;
    reading.co2_ppm = 0.0f;
    reading.has_air_quality = false;
    reading.iaq_accuracy = 0;
    *out = reading;

    ESP_LOGI(TAG, "%.2f C, %.2f %%RH, %.1f hPa", reading.temperature_c,
             reading.humidity_pct, reading.pressure_hpa);
    return 1;
}

int bme680_poll(bme680_reading_t *out)
{
    if (!s_sensor_ready || out == NULL) {
        return -1;
    }

    int64_t now_ns = esp_timer_get_time() * 1000;
    if (s_next_call_ns != 0 && now_ns < s_next_call_ns) {
        return 0;
    }

    if (!s_bsec_ready) {
        return poll_environment(out, now_ns);
    }

    bsec_bme_settings_t settings;
    memset(&settings, 0, sizeof(settings));
    bsec_library_return_t bsec_rslt = bsec_sensor_control(now_ns, &settings);
    if (!bsec_ok_or_warn(bsec_rslt, "bsec_sensor_control")) {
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

    struct bme68x_data data;
    int rc = trigger_forced_measurement(settings.run_gas != 0,
                                        settings.heater_temperature,
                                        settings.heater_duration, &data);
    if (rc <= 0) {
        return rc;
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

    uint8_t n_outputs = BSEC_NUMBER_OUTPUTS;
    bsec_rslt = bsec_do_steps(inputs, n_inputs, s_outputs, &n_outputs);
    if (!bsec_ok_or_warn(bsec_rslt, "bsec_do_steps") || n_outputs == 0) {
        return 0;
    }

    bme680_reading_t reading = *out;

    for (uint8_t i = 0; i < n_outputs; i++) {
        const bsec_output_t *o = &s_outputs[i];
        switch (o->sensor_id) {
        case BSEC_OUTPUT_IAQ:
            reading.iaq = o->signal;
            reading.iaq_accuracy = o->accuracy;
            reading.has_air_quality = true;
            break;
        case BSEC_OUTPUT_BREATH_VOC_EQUIVALENT:
            reading.voc_ppm = o->signal;
            break;
        case BSEC_OUTPUT_CO2_EQUIVALENT:
            reading.co2_ppm = o->signal;
            break;
        case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE:
            reading.temperature_c = o->signal;
            s_have_temp = true;
            break;
        case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY:
            reading.humidity_pct = o->signal;
            s_have_hum = true;
            break;
        case BSEC_OUTPUT_RAW_PRESSURE:
            reading.pressure_hpa = o->signal / 100.0f;
            s_have_pres = true;
            break;
        case BSEC_OUTPUT_RAW_GAS:
            reading.gas_kohm = o->signal / 1000.0f;
            break;
        default:
            break;
        }
    }

    /* Fall back to the raw measurement until BSEC provides each T/P/H output. */
    if (!s_have_temp) {
        reading.temperature_c = (float)data.temperature / 100.0f;
    }
    if (!s_have_hum) {
        reading.humidity_pct = (float)data.humidity / 1000.0f;
    }
    if (!s_have_pres) {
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

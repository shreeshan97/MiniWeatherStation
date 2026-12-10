#include "display.h"

#include <string.h>

#include "app_config.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_ssd1306.h"
#include "esp_log.h"
#include "font.h"
#include "font_large.h"
#include "i2c_bus.h"

static const char *TAG = "display";

#define FB_PAGES   (OLED_HEIGHT / 8)
#define FB_SIZE    (OLED_WIDTH * FB_PAGES)

static esp_lcd_panel_handle_t s_panel;
static bool s_on;
static uint8_t s_fb[FB_SIZE];

static void fb_set_px(int x, int y)
{
    if (x < 0 || x >= OLED_WIDTH || y < 0 || y >= OLED_HEIGHT) {
        return;
    }
    s_fb[(y / 8) * OLED_WIDTH + x] |= (uint8_t)(1u << (y % 8));
}

static void fb_clear_px(int x, int y)
{
    if (x < 0 || x >= OLED_WIDTH || y < 0 || y >= OLED_HEIGHT) {
        return;
    }
    s_fb[(y / 8) * OLED_WIDTH + x] &= (uint8_t)~(1u << (y % 8));
}

bool display_ready(void)
{
    return s_panel != NULL;
}

bool display_is_on(void)
{
    return s_panel != NULL && s_on;
}

void display_set_on(bool on)
{
    if (s_panel == NULL || on == s_on) {
        return;
    }
    esp_lcd_panel_disp_on_off(s_panel, on);
    s_on = on;
}

bool display_init(uint8_t i2c_addr)
{
    i2c_master_bus_handle_t bus = i2c_bus_get();
    if (bus == NULL) {
        ESP_LOGE(TAG, "I2C bus not initialised");
        return false;
    }

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_config = {
        .dev_addr = i2c_addr,
        .scl_speed_hz = APP_I2C_SPEED_HZ,
        .transaction_timeout_ms = 1000,
        .control_phase_bytes = 1, /* SSD1306 control byte */
        .dc_bit_offset = 6,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };

    esp_err_t err = esp_lcd_new_panel_io_i2c(bus, &io_config, &io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "panel IO init failed: %s", esp_err_to_name(err));
        return false;
    }

    esp_lcd_panel_ssd1306_config_t ssd1306_config = {
        .height = OLED_HEIGHT,
        .contrast = 0x7F,
    };
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = -1, /* no dedicated reset pin on the module */
        .bits_per_pixel = 1,
        .vendor_config = &ssd1306_config,
    };

    err = esp_lcd_new_panel_ssd1306(io, &panel_config, &s_panel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SSD1306 panel init failed: %s", esp_err_to_name(err));
        return false;
    }

    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));
    s_on = true;

    display_clear();
    display_flush();

    ESP_LOGI(TAG, "SSD1306 %dx%d ready at 0x%02X", OLED_WIDTH, OLED_HEIGHT, i2c_addr);
    return true;
}

void display_clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
}

void display_flush(void)
{
    if (!display_is_on()) {
        return;
    }
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, OLED_WIDTH, OLED_HEIGHT, s_fb);
}

static void draw_char_8x8(int x, int y, unsigned char c, int scale, bool invert)
{
    const uint8_t *glyph = font8x8_basic[c];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if ((bits & (1u << col)) == 0) {
                continue;
            }
            for (int dy = 0; dy < scale; dy++) {
                for (int dx = 0; dx < scale; dx++) {
                    if (invert) {
                        fb_clear_px(x + col * scale + dx, y + row * scale + dy);
                    } else {
                        fb_set_px(x + col * scale + dx, y + row * scale + dy);
                    }
                }
            }
        }
    }
}

void display_text(int x, int y, const char *text, int scale)
{
    if (s_panel == NULL || text == NULL || scale < 1) {
        return;
    }

    int cursor_x = x;
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c > 126) {
            c = ' ';
        }
        draw_char_8x8(cursor_x, y, c, scale, false);
        cursor_x += 8 * scale;
    }
}

void display_text_inverted(int x, int y, const char *text)
{
    if (s_panel == NULL || text == NULL) {
        return;
    }

    int cursor_x = x;
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c > 126) {
            c = ' ';
        }
        draw_char_8x8(cursor_x, y, c, 1, true);
        cursor_x += 8;
    }
}

void display_text_title_inverted(int x, int y, const char *text)
{
    if (s_panel == NULL || text == NULL) {
        return;
    }

    /* 8 source rows -> 12 output rows (1.5x, nearest neighbour). */
    static const uint8_t row_map[12] = {0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 7, 7};

    int cursor_x = x;
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c > 126) {
            c = ' ';
        }
        const uint8_t *glyph = font8x8_basic[c];
        for (int row = 0; row < 12; row++) {
            uint8_t bits = glyph[row_map[row]];
            for (int col = 0; col < 8; col++) {
                if ((bits & (1u << col)) == 0) {
                    continue;
                }
                fb_clear_px(cursor_x + col, y + row);
            }
        }
        cursor_x += 8;
    }
}

void display_text_medium(int x, int y, const char *text)
{
    if (s_panel == NULL || text == NULL) {
        return;
    }

    /* 8 source rows -> 12 output rows (1.5x, nearest neighbour). */
    static const uint8_t row_map[12] = {0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 7, 7};

    int cursor_x = x;
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c > 126) {
            c = ' ';
        }
        const uint8_t *glyph = font8x8_basic[c];
        for (int row = 0; row < 12; row++) {
            uint8_t bits = glyph[row_map[row]];
            for (int col = 0; col < 8; col++) {
                if (bits & (1u << col)) {
                    fb_set_px(cursor_x + col, y + row);
                }
            }
        }
        cursor_x += 8;
    }
}

void display_text_large(int x, int y, const char *text)
{
    if (s_panel == NULL || text == NULL) {
        return;
    }

    int cursor_x = x;
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c > 126) {
            c = ' ';
        }
        const uint8_t *glyph = font5x7[c - 32];
        for (int col = 0; col < FONT_LARGE_GLYPH_COLS; col++) {
            uint8_t bits = glyph[col];
            for (int row = 0; row < FONT_LARGE_GLYPH_ROWS; row++) {
                if ((bits & (1u << row)) == 0) {
                    continue;
                }
                for (int dy = 0; dy < FONT_LARGE_SCALE; dy++) {
                    for (int dx = 0; dx < FONT_LARGE_SCALE; dx++) {
                        /* 14 px glyph centred in the 16 px row */
                        fb_set_px(cursor_x + col * FONT_LARGE_SCALE + dx,
                                  y + 1 + row * FONT_LARGE_SCALE + dy);
                    }
                }
            }
        }
        cursor_x += FONT_LARGE_ADVANCE;
    }
}

void display_fill_rect(int x, int y, int width, int height, bool on)
{
    for (int dy = 0; dy < height; dy++) {
        for (int dx = 0; dx < width; dx++) {
            if (on) {
                fb_set_px(x + dx, y + dy);
            } else {
                fb_clear_px(x + dx, y + dy);
            }
        }
    }
}

void display_text_centered(int y, const char *text, int scale)
{
    if (text == NULL) {
        return;
    }
    int width = (int)strlen(text) * 8 * scale;
    int x = (OLED_WIDTH - width) / 2;
    if (x < 0) {
        x = 0;
    }
    display_text(x, y, text, scale);
}

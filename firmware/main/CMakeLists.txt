idf_component_register(
    SRCS "main.c"
         "i2c_bus.c"
         "display.c"
         "font.c"
         "font_large.c"
         "bme680.c"
         "button.c"
         "altitude.c"
         "splash.c"
         "ui.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_lcd bme68x bsec esp_app_format nvs_flash esp_timer
)

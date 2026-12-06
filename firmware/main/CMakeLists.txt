idf_component_register(
    SRCS "main.c"
         "i2c_bus.c"
         "display.c"
         "font.c"
         "bme680.c"
         "ui.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_lcd bme68x
)

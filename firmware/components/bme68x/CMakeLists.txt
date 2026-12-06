idf_component_register(SRCS "bme68x.c"
                       INCLUDE_DIRS ".")

# ESP32-C3 has no hardware FPU. Use the integer variant of the Bosch driver
# so struct bme68x_data carries fixed-point values (x100 / x1000).
target_compile_definitions(${COMPONENT_LIB} PUBLIC BME68X_DO_NOT_USE_FPU)

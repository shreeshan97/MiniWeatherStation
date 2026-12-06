# Firmware

ESP-IDF firmware for the MiniWeatherStation: ESP32-C3 Super Mini + BME680 +
0.91" 128x32 SSD1306 OLED on a shared I2C bus.

## Prerequisites

ESP-IDF v6.1.x is expected at `/home/ssn/esp/esp-idf`:

```bash
. /home/ssn/esp/esp-idf/export.sh
```

The native USB-Serial/JTAG interface enumerates as `/dev/ttyACM0`. The user must
be in the `dialout` group (already the case on this machine).

## Hardware check (I2C scanner)

Flash the bring-up scanner first and confirm both devices respond:

```bash
cd firmware/bringup/i2c_scan
idf.py set-target esp32c3
idf.py build flash monitor -p /dev/ttyACM0
```

Expected log lines:

```
device responded at 0x3C      <- OLED (0x3D is also accepted)
device responded at 0x76      <- BME680 (0x77 is also accepted)
OLED (0x3C/0x3D): DETECTED
BME680 (0x76/0x77): DETECTED
```

Exit the monitor with `Ctrl+]`.

## Main firmware

```bash
cd firmware
idf.py set-target esp32c3
idf.py build flash monitor -p /dev/ttyACM0
```

## Behaviour

- Scans the I2C bus at boot and auto-selects the OLED/BME680 addresses.
- Reads the BME680 in forced mode once per second (320 °C / 150 ms heater).
- Two pages alternate every 3 seconds:
  - **Climate**: large temperature, humidity below.
  - **Pressure**: large pressure in hPa, gas resistance in kΩ below.
- If the BME680 is missing or a read fails, the display shows an error and the
  firmware retries initialisation every 5 seconds.

## Layout

```
firmware/
  CMakeLists.txt
  sdkconfig.defaults
  main/
    main.c        app loop + page rotation
    i2c_bus.c/.h  shared bus, probing, boot scan
    display.c/.h  SSD1306 panel + framebuffer + text
    font.c/.h     8x8 public-domain bitmap font
    bme680.c/.h   Bosch BME68x SensorAPI glue
    ui.c/.h       two-page renderer
  components/
    bme68x/       vendored Bosch BME68x SensorAPI (BSD-3, see LICENSE)
  bringup/
    i2c_scan/     standalone bus scanner
```

## Wiring

See [`../hardware/docs/hardware-map.md`](../hardware/docs/hardware-map.md).
SDA = GPIO5, SCL = GPIO6, both devices on 3V3.

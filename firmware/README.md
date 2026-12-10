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

- Boot splash: 12 px title, live I2C / BME680 / BSEC status (BSEC calibration
  level), and firmware version (1.0.0); minimum 3 s, status line every 0.5 s.
- Scans the I2C bus at boot and auto-selects the OLED/BME680 addresses.
- Bosch BSEC2 runs the BME680 at the LP rate (3 s) with the 3.3 V / 4-day IAQ
  configuration.
- Three pages alternate every 3 seconds, each with two large 10x16 rows and
  smaller 8x12 units:
  - **Climate**: `TMP 30.1 C`, `HUM 40.9 %`
  - **Altitude/pressure**: `ALT 879 m`, `PRS 912 hPa`
  - **Air**: `IAQ *72`, `VOC 0.8 ppm` (`*` before IAQ while accuracy < 3,
    `--` at accuracy 0)
- Altitude is ISA pressure altitude referenced to 1013.25 hPa; it is not true
  ground elevation and drifts with weather.
- BSEC calibration state is stored in NVS on accuracy changes and every 6 hours,
  and restored at boot. Full accuracy takes ~4 days of continuous operation;
  afterwards boots resume from the saved state.
- CO2 equivalent, accuracy, raw gas and compensated T/H are logged over serial.
- If the BME680 is missing or a read fails, the display shows an error and the
  firmware retries initialisation every 5 seconds.

## Air-quality interpretation

- **IAQ** is 0–500: 0–50 excellent, 51–100 good, 101–150 lightly polluted,
  151–200 moderately polluted, 201–250 heavily polluted, 251–350 severely
  polluted, 351–500 extremely polluted.
- **bVOCe** (breath-VOC equivalent) typically reads ~0.5–10+ ppm: ~0.5–1.0 low,
  1.0–3.0 elevated, 3.0–10 high, >10 very high. It is an estimate, not a
  calibrated selective VOC measurement.

See the top-level [`README.md`](../README.md#air-quality-ranges) for the full
tables and caveats.

## Controls

- **Long press BOOT (3 s)**: turn the OLED off; long press again to turn it on.
- Press **RESET** to reboot; the display comes back on at boot.
- BOOT is GPIO9 (active low). Holding it during reset/power-up enters download
  mode, so only press it after boot.

## Version

`firmware/version.txt` is the single source of truth (currently `1.0.0`).
ESP-IDF embeds it as the app version; it is printed at boot and shown on the
splash screen. `idf.py app-info` reports the same value.

## Layout

```
firmware/
  CMakeLists.txt
  sdkconfig.defaults
  version.txt
  main/
    main.c          app loop + page rotation
    i2c_bus.c/.h    shared bus, probing, boot scan
    display.c/.h    SSD1306 panel + framebuffer + text
    font.c/.h       8x8 bitmap font
    font_large.c/.h 5x7 glyphs rendered at 2x (10x16 cells)
    splash.c/.h     boot splash + status lines
    altitude.c/.h   ISA pressure altitude
    bme680.c/.h     Bosch BME68x SensorAPI glue
    ui.c/.h         data page renderer
  components/
    bme68x/         vendored Bosch BME68x SensorAPI (BSD-3, see LICENSE)
    bsec/           Bosch BSEC2 binary + 3.3 V/3 s/4-day config (Bosch licence)
  bringup/
    i2c_scan/       standalone bus scanner
```

## Wiring

See [`../hardware/docs/hardware-map.md`](../hardware/docs/hardware-map.md).
SDA = GPIO5, SCL = GPIO6, both devices on 3V3.

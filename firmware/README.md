# Firmware

ESP-IDF firmware for the MiniWeatherStation: ESP32-C3 Super Mini + BME680 +
0.91" 128x32 SSD1306 OLED on a shared I2C bus.

## Prerequisites

ESP-IDF v6.1.x is expected at `/home/ssn/esp/esp-idf`:

```bash
. /home/ssn/esp/esp-idf/export.sh
```

The native USB-Serial/JTAG interface enumerates as `/dev/ttyACM0` or
`/dev/ttyACM1` (check with `ls /dev/ttyACM*`). The user must be in the `dialout`
group (already the case on this machine).

## Hardware check (I2C scanner)

Flash the bring-up scanner first and confirm both devices respond:

```bash
cd firmware/bringup/i2c_scan
idf.py set-target esp32c3
idf.py build flash monitor -p /dev/ttyACM1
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
idf.py build flash monitor -p /dev/ttyACM1
```

## Behaviour

- Boot splash: 12 px title, live I2C / BME680 status, `BSEC CAL <0-3>` when
  Gas/IAQ is on or `IAQ OFF` otherwise, and firmware version (1.0.0); minimum
  3 s, status line every 0.5 s, followed by `READING...`. The first measurement
  starts immediately after BME680/BSEC initialization so it overlaps the
  splash. The splash stays up until a valid reading arrives, then shows `READY`
  and switches to the `TMP/HUM` page. If the BME680 is missing, initialization
  is retried every 5 s while the splash stays up. Toggling Gas/IAQ with a long
  press (on or off) runs the same splash sequence, waits for a fresh reading,
  then shows `READY` and restarts at `TMP/HUM`.
- Scans the I2C bus at boot and auto-selects the OLED/BME680 addresses.
- With Gas/IAQ off, the BME680 measures only T/P/H in forced mode every 3 s
  with the gas heater disabled. Two pages alternate every 3 seconds, each with
  two large 10x16 rows and smaller 8x12 units:
  - **Climate**: `TMP 30.1 C`, `HUM 40.9 %`
  - **Altitude/pressure**: `ALT 879 m`, `PRS 912 hPa`
- Long-pressing BOOT (3 s) toggles Bosch BSEC2 with the 3.3 V / 4-day IAQ
  configuration and the third **Air** page: `IAQ *72`, `VOC 0.8 ppm`
  (`*` before IAQ while accuracy < 3, `--` at accuracy 0). The `gas_enabled`
  flag is persisted in NVS and restored at boot.
- When air quality is enabled, BSEC runs T/P/H at LP (3 s) and IAQ/bVOCe/CO2e/
  raw gas at ULP (300 s), so the gas heater runs only every ~5 minutes.
- Altitude is ISA pressure altitude referenced to 1013.25 hPa; it is not true
  ground elevation and drifts with weather.
- BSEC calibration state is stored in NVS on upward accuracy changes and every
  6 hours, and restored when air quality is enabled. Accuracy-0 and transient
  lower values during post-boot revalidation are never saved over a stored
  calibration. Full accuracy takes ~4 days of continuous operation.
- CO2 equivalent, accuracy, raw gas and compensated T/H are logged over serial.
- A runtime BME680 read failure shows `BME680 MISSING / CHECK I2C WIRING`; the
  firmware retries initialization every 5 seconds and returns through the
  splash when the sensor recovers.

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

- Button polling uses a 30 ms debounce.
- **Short press BOOT (hold 500 ms, release before 3 s)**: toggle the OLED
  on/off.
- **Long press BOOT (hold 3 s)**: toggle Gas/IAQ and the `IAQ/VOC` page.
  Both enabling and disabling show the splash sequence (`BSEC CAL <0-3>` or
  `IAQ OFF`, then `READING...`), wait for a fresh reading before `READY`, and
  restart at the `TMP/HUM` page. The `gas_enabled` flag is saved in NVS, so
  the choice survives reset and firmware download; calibration is never erased
  by toggling.
- Press **RESET** to reboot; the display comes back on, Gas/IAQ resumes its
  saved state, and saved BSEC calibration remains in NVS.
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
    bme680.c/.h     Bosch BME68x SensorAPI + optional BSEC glue
    button.c/.h     debounced BOOT gesture detection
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

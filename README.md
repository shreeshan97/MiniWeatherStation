# MiniWeatherStation

A compact indoor weather station built around an **ESP32-C3 Super Mini**, a
**Bosch BME680** environmental sensor, and a **0.91" 128x32 SSD1306 OLED**.

Temperature, humidity, pressure and gas resistance come from the BME680. Bosch
**BSEC2** turns the raw gas resistance into an **Indoor Air Quality index (IAQ)**
and a **breath-VOC equivalent** estimate, both shown on the OLED.

## Features

- Temperature, humidity, barometric pressure and gas resistance.
- IAQ (0–500) and breath-VOC equivalent (bVOCe, ppm) via Bosch BSEC2.
- ISA pressure altitude referenced to 1013.25 hPa.
- Three auto-rotating screens on a 128x32 OLED (3 s each).
- Boot splash with live I2C / BME680 / BSEC status and firmware version.
- BSEC calibration state persisted in NVS: reboots resume calibration instead of
  restarting the ~4-day profile.
- BOOT button: long press (3 s) blanks the OLED; press RESET to reboot and
  restore the display.
- Standalone operation — any USB power source works; no host or serial
  connection is needed after flashing.

## Hardware

| Part | Notes |
|---|---|
| ESP32-C3 Super Mini | 4 MB embedded flash, native USB-Serial/JTAG |
| BME680 breakout | I2C, `0x77` on the current unit (`0x76`/`0x77` supported) |
| 0.91" 128x32 OLED | SSD1306, I2C, `0x3C` (`0x3D` supported) |

Shared 4-wire I2C bus at 3.3 V:

| Signal | ESP32-C3 |
|---|---|
| SDA | GPIO5 |
| SCL | GPIO6 |

Full wiring details: [`hardware/docs/hardware-map.md`](hardware/docs/hardware-map.md).

## Screens

The display cycles every 3 seconds:

```
TMP 30.1 C          ALT 879 m           IAQ *72
HUM 40.9 %          PRS 912 hPa         VOC 0.8 ppm
```

- Values are drawn with a large 10x16 font; units use a smaller 8x12 font.
- `*` before the IAQ value means BSEC accuracy is below 3 (still calibrating).
- `IAQ --` / `VOC --` are shown until BSEC has a usable output (accuracy 0).
- Altitude is **pressure altitude**, not true ground elevation; it moves with
  weather.

## Air quality ranges

### IAQ (Indoor Air Quality, 0–500)

BSEC auto-calibrates so that IAQ ≈ 50 represents typical good air and ≈ 200
typical polluted air.

| IAQ | Air quality |
|:---:|---|
| 0–50 | Excellent |
| 51–100 | Good |
| 101–150 | Lightly polluted |
| 151–200 | Moderately polluted |
| 201–250 | Heavily polluted |
| 251–350 | Severely polluted |
| 351–500 | Extremely polluted |

### Breath-VOC equivalent (bVOCe, ppm)

Typical BSEC output is roughly **0.5–10+ ppm**. It is an *estimate* derived from
the MOX gas resistance, not a selective or calibrated VOC measurement.

| bVOCe | Interpretation |
|:---:|---|
| ~0.5–1.0 ppm | Low / typical indoor air |
| 1.0–3.0 ppm | Elevated |
| 3.0–10 ppm | High |
| > 10 ppm | Very high |

Values can spike far higher (hundreds of ppm) near alcohol, solvents, fresh
paint or other strong VOC sources. The same sensor also responds to CO, H₂ and
other reducing gases, so treat bVOCe as a trend indicator rather than a
measurement.

Full BSEC accuracy takes **~4 days of continuous operation**; the saved state
means later reboots resume from where calibration left off.

## Build

Requires ESP-IDF v6.1.x:

```bash
. "$IDF_PATH/export.sh"
cd firmware
idf.py set-target esp32c3
idf.py build flash monitor -p /dev/ttyACM0
```

There is also a standalone I2C scanner under `firmware/bringup/i2c_scan` for
hardware bring-up. See [`firmware/README.md`](firmware/README.md) for details.

## Repository layout

```
firmware/                  ESP-IDF application + bring-up scanner
hardware/docs/             physical wiring map
```

## Version

Firmware **1.0.0** — single source of truth in
[`firmware/version.txt`](firmware/version.txt).

## Licence

- Project firmware: MIT (see [`LICENSE`](LICENSE)).
- Bosch BME68x SensorAPI: BSD-3-Clause (see
  `firmware/components/bme68x/LICENSE`).
- Bosch BSEC2: prebuilt binary under Bosch's BSEC licence (see
  `firmware/components/bsec/README.md`).
- Bitmap fonts: public domain / BSD-3-Clause (see source headers).

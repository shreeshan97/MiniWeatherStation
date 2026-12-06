# Hardware Map

Physical wiring for the MiniWeatherStation: an **ESP32-C3 Super Mini**, a **0.91" 128×32 OLED**, and a **BME680** sensor, all sharing a single 4-wire I2C bus.

## Wiring

| Wire # | Color (suggested) | ESP32-C3 Super Mini | 0.91" 128×32 OLED | BME680 Breakout |
|:------:|:------------------|:--------------------|:------------------|:----------------|
| 1 | Red | 3V3 (right side, 3rd pin down) | VCC (or VDD) | VIN (or VCC) |
| 2 | Black | GND (right side, 2nd pin down) | GND | GND |
| 3 | Blue | GPIO5 (left side, 1st pin down) | SDA | SDA (or SDI) |
| 4 | Yellow | GPIO6 (left side, 2nd pin down) | SCL | SCL (or SCK) |

## I2C Bus

| Signal | ESP32-C3 pin | Notes |
|:-------|:-------------|:------|
| SDA | GPIO5 | Data line, shared by both devices |
| SCL | GPIO6 | Clock line, shared by both devices |

## Device Addresses

Both devices sit on the same bus and are distinguished by their I2C address.

| Device | Typical address | Notes |
|:-------|:----------------|:------|
| OLED (SSD1306) | `0x3C` | Some modules use `0x3D` |
| BME680 | `0x76` | `0x77` if the SDO pin is tied high |

## Notes

- Both devices are 3.3 V parts, so they can share the ESP32-C3's 3V3 rail directly.
- The OLED and BME680 breakouts usually include their own I2C pull-up resistors. If both boards have them populated, the bus may be over-terminated; if readings are unstable, check the combined pull-up resistance.
- Keep the wire runs short and route SDA/SCL together to reduce noise.

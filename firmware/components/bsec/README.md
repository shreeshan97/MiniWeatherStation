# Bosch BSEC2 (binary)

This component vendors the Bosch Sensortec BSEC2 algorithm:

- `lib/esp32c3/libalgobsec.a` — prebuilt closed-source algorithm
- `include/bsec_interface.h`, `include/bsec_datatypes.h` — Bosch headers
- `bsec_config.c` — serialized 3.3 V / 3 s LP / 4-day IAQ configuration
  (`bme680_iaq_33v_3s_4d`), with the 4-byte length header stripped.

The prebuilt library and headers are distributed by Bosch Sensortec under the
BSEC licence terms. They are used here only with a Bosch BME680 sensor. See
<https://www.bosch-sensortec.com/software-tools/software/bme680-software-bsec>.

Upstream packaging: <https://github.com/mauriciobarroso/bsec2>.

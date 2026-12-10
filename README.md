# Aurora Borealis Monitor for ESP32

A Wi-Fi monitor for aurora alerts using the built-in LED, no display or server required. It reads NOAA SWPC's one-minute [estimated planetary Kp feed](https://services.swpc.noaa.gov/json/planetary_k_index_1m.json). Kp is a global activity indicator, not a local forecast or a sighting. For Helsinki, also check local cloud cover, darkness and [FMI's aurora service](https://en.ilmatieteenlaitos.fi/auroras-and-space-weather).

## Install

1. Install the **esp32 by Espressif Systems** board package (tested with **3.3.5**) and **ArduinoJson 6.21.5** from the Arduino IDE Library Manager.
2. In the `Esp32_Aurora` folder, copy `Settings.example.h` to `Settings.h` and set your 2.4 GHz Wi-Fi credentials. The local file is ignored by Git; do not share firmware built with real credentials.
3. Open `Esp32_Aurora/Esp32_Aurora.ino`, select your ESP32 board and serial port, and upload. The default LED is active-high GPIO 2; change `LedPin` and `LedActiveHigh` for boards wired differently. Addressable RGB LEDs are not supported.
4. Open Serial Monitor at **115200 baud**. Once Wi-Fi and time sync work, the first Kp reading appears. A short flash every two seconds means the latest fresh reading meets the configured threshold (default **Kp 5**). LED off means no active alert, including when no fresh data is available; check serial output to distinguish these cases.

The ESP32 clocks itself via NTP before using HTTPS with certificate validation. It polls every 15 minutes by default, retries failed HTTP/data requests after one minute, and attempts to reconnect after Wi-Fi loss. It ignores readings older than 30 minutes or more than two minutes in the future. If NOAA changes its TLS chain, update the trusted public roots in `NoaaTrustRoots.h` rather than disabling validation. Allow outbound HTTPS and NTP on your network.

## Build and test

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.5 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib install ArduinoJson@6.21.5
arduino-cli compile --fqbn esp32:esp32:esp32 Esp32_Aurora

g++ -std=c++17 -Wall -Wextra -Werror -I /path/to/ArduinoJson/src tests/feed_test.cpp -o /tmp/aurora-feed-test
/tmp/aurora-feed-test
```

The sketch reads the response incrementally into a bounded per-record buffer and uses a fixed-capacity JSON document; it does not allocate a buffer for the full NOAA feed. The tests cover time parsing, record ordering, stale/future data, invalid fields, malformed/truncated responses, and size limits. Use the partition layout selected for your board when checking the final app size.

Measured with the generic ESP32 Dev Module target (`esp32:esp32:esp32`), its default partition layout and dummy Wi-Fi credentials: **1,042,627 of 1,310,720 bytes (79%)** of application flash and **47,136 of 327,680 bytes (14%)** of statically allocated RAM. Wi-Fi/TLS heap usage is not included in the static RAM figure. The firmware was compiled, and the parser was tested with a live NOAA response, but no physical board was available for a Wi-Fi, TLS or LED test.

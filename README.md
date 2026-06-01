# LR1121 ESP32-S3 Web Bench

This repository contains Arduino examples and a browser-based bench for the Waveshare ESP32-S3 board with the LR1121 transceiver. The bench merges the useful parts of the read, write, and spectrum examples into one ESP32 SoftAP web application so a phone or laptop can configure LoRa parameters, transmit payloads, receive packets, and visualize RSSI scans.

The current bench is optimized for the LR1121 2.0-2.4 GHz use case. Defaults are set to 2.400 GHz, SF7, 203 kHz bandwidth, coding rate 4/5, and 13 dBm TX power.

## Project layout

- `mainlib/` - Waveshare/Semtech LR1121 Arduino library and original examples.
- `lora1121_webbench/lora1121_webbench.ino` - ESP32 Arduino sketch with Wi-Fi hotspot, HTTP routes, and API handlers.
- `lora1121_webbench/webbench_radio.*` - LR1121 backend that applies LoRa settings, sends payloads, receives packets, and performs RSSI spectrum scans.
- `lora1121_webbench/data/` - SPIFFS-hosted multi-file web UI (`index.html`, `style.css`, `app.js`).

## Web bench features

- ESP32 SoftAP hotspot: SSID `LR1121-WebBench`, password `lr1121bench`.
- Static HTML/CSS/JS served from SPIFFS.
- REST-style ESP32 API for:
  - reading and applying LoRa settings (`frequency`, `SF`, `BW`, `CR`, power, preamble, CRC, IQ, sync word),
  - writing text payloads to LoRa,
  - starting/stopping continuous RX and reading recent packets,
  - scanning a frequency range and returning browser-plotted RSSI points.
- Browser visualization with a canvas spectrum plot.

## Arduino IDE setup

1. Install the ESP32 Arduino core.
2. Install the Arduino ESP32 filesystem upload tool if your IDE needs a separate SPIFFS upload step.
3. Open `lora1121_webbench/lora1121_webbench.ino`.
4. Ensure `mainlib/src` is available as a library source. The simplest options are:
   - copy or symlink `mainlib` into your Arduino `libraries` directory, or
   - keep this repo as a sketchbook-style project where the IDE can resolve `mainlib/library.properties`.
5. Select an ESP32-S3 board profile matching the Waveshare board.
6. Choose a partition scheme with SPIFFS/LittleFS space large enough for the files in `lora1121_webbench/data`.

## Compile and flash

### Arduino IDE

1. Upload the SPIFFS data folder from `lora1121_webbench/data`.
2. Build and upload `lora1121_webbench/lora1121_webbench.ino`.
3. Open the serial monitor at `115200` baud.
4. Join Wi-Fi network `LR1121-WebBench` with password `lr1121bench`.
5. Open the printed SoftAP URL, typically `http://192.168.4.1/`.

### Arduino CLI example

Adjust `--fqbn` and `--port` for your local ESP32-S3 board package and serial port:

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3 lora1121_webbench
arduino-cli upload --fqbn esp32:esp32:esp32s3 --port /dev/ttyACM0 lora1121_webbench
```

Upload SPIFFS using the filesystem uploader provided by your ESP32 Arduino installation. For Arduino IDE users this is usually a menu action that uploads the sketch `data/` folder.

## HTTP API

All endpoints are served by the ESP32 on the SoftAP IP.

- `GET /api/status` - runtime counters, RX state, last error, and active config.
- `GET /api/config` - active LoRa config.
- `POST /api/config` - form fields: `freq`, `sf`, `bw`, `cr`, `power`, `preamble`, `sync`, `crc`, `iq`.
- `POST /api/tx` - form field: `payload` (1-255 bytes).
- `POST /api/rx/start` - enter continuous RX mode.
- `POST /api/rx/stop` - leave RX mode and put the radio in standby.
- `GET /api/rx/packets` - recent RX packet ring buffer with text, hex, RSSI, and SNR.
- `POST /api/rx/clear` - clear the packet ring buffer.
- `GET /api/scan?start=2390000000&stop=2410000000&step=200000&samples=4` - RSSI spectrum scan.

## Notes

- Confirm the legal transmit power and allowed channels for your country before transmitting in the 2.4 GHz band.
- Spectrum scan uses instant RSSI sampling while stepping the LR1121 frequency; it is intended as a bench visualization, not a calibrated spectrum analyzer.
- The sketch uses Arduino `WebServer` and SPIFFS to keep dependencies minimal.

# Parking Sensor (M5Stack Core2 + TFmini Plus)

This project turns an **M5Stack Core2 (ESP32)** into a simple garage parking aid using a **Benewake TFmini Plus** distance sensor. It shows a big **GO / SLOW / STOP** state on the Core2 screen, drives a **10‑LED SK6812/NeoPixel strip**, and plays audible feedback on the Core2 speaker. Calibration is stored persistently using ESP32 `Preferences`.

## Hardware

- **Controller**: M5Stack Core2 (uses [`M5Unified`](https://github.com/m5stack/M5Unified))
- **Distance sensor**: TFmini Plus (UART, 115200 baud)
- **LED strip**: 10× SK6812 / WS2812-compatible (NeoPixel)

## Wiring

### TFmini Plus → Core2 (PORT.C)

The sketch is set up for **Core2 PORT.C** (comment in code: `Core2 AWS PORT.C`):

- **TFmini TX** → **Core2 GPIO13** (`TFM_RX`)
- **TFmini RX** → **Core2 GPIO14** (`TFM_TX`)
- **TFmini 5V** → **Core2 5V**
- **TFmini GND** → **Core2 GND**

Pins in code:

- `TFM_RX = 13`
- `TFM_TX = 14`

### LED strip (SK6812/NeoPixel)

- **DIN** → **GPIO25** (`LED_PIN`)
- **5V** → external 5V supply (recommended if the strip draws significant current)
- **GND** → common ground with Core2

Pins in code:

- `LED_PIN = 25`
- `LED_COUNT = 10`

**Note**: If the LED colors look wrong, the code comments suggest trying different NeoPixel color orders (e.g. `NEO_RGB`, `NEO_BRG`, `NEO_RBG`) in the `Adafruit_NeoPixel` constructor.

## Libraries / Dependencies

Install these through the Arduino Library Manager (or your preferred method):

- **M5Unified**
- **Adafruit NeoPixel**

The sketch also uses ESP32 built-ins:

- `HardwareSerial` (UART)
- `Preferences` (NVS storage)

## Build / Upload

1. Open `parking_sensor.ino` in the Arduino IDE (or PlatformIO with Arduino framework).
2. Select a board target compatible with **M5Stack Core2 (ESP32)**.
3. Ensure the required libraries are installed.
4. Upload to the device.

## How it works

### States

Based on TFmini distance (cm):

- **GO**: `dist_cm > slow_cm`
- **SLOW**: `stop_cm < dist_cm <= slow_cm`
- **STOP**: `dist_cm <= stop_cm`
- **NO TARGET**: invalid reading (distance out of range or low signal strength)

### LED colors

- **GO**: green
- **SLOW**: amber/orange
- **STOP**: red
- **NO TARGET**: off

### Sound

- **SLOW**: beeps (faster as you get closer)
- **STOP**: continuous tone
- **Timeout behavior**: beeping/tone stops after ~2 seconds (`BEEP_DURATION = 2000`) to avoid being annoying, and will restart if you get significantly closer (distance drops by >10 cm).

## Calibration (on-device)

The UI draws two touch “buttons” at the top:

- **SET**: sets the current measured distance as `stop_cm`, and sets `slow_cm = stop_cm + 30`
- **RESET**: restores default calibration (`stop_cm = 30`, `slow_cm = 60`)

Calibration is saved to NVS using `Preferences` namespace `"park"` with keys:

- `"stop"`
- `"slow"`

**Button mapping note**: the display uses `setRotation(3)`, so physical button positions vs. on-screen labels are intentionally remapped in code:

- `SET` uses `M5.BtnC.wasPressed()` (physical right button)
- `RESET` uses `M5.BtnB.wasPressed()` (physical middle button)

## Configuration knobs

Edit these in `parking_sensor.ino`:

- **Stop / slow distances**:
  - `int stop_cm = 100;`
  - `int slow_cm = 150;`
- **Sensor max range**:
  - `int far_cm = 1200;`
- **LED strip**:
  - `LED_PIN`, `LED_COUNT`, and NeoPixel color order (`NEO_GRB` etc.)
- **Update rate**:
  - `UPDATE_INTERVAL = 50;` (ms)

## Troubleshooting

- **Always shows “NO TARGET”**:
  - Check TFmini wiring (TX/RX swapped is common).
  - Ensure baud rate is **115200**.
  - Ensure power and ground are correct.
- **LEDs flicker / random colors**:
  - Make sure the strip ground is tied to Core2 ground.
  - Consider powering the strip from a separate 5V supply.
  - Consider a level shifter if the strip is picky about 3.3V data.
- **Colors are swapped**:
  - Change the NeoPixel color order in the `Adafruit_NeoPixel` constructor.

## Files

- `parking_sensor.ino`: main firmware
- `debug.cfg`, `debug_custom.json`, `esp32.svd`: debug configuration artifacts (optional)


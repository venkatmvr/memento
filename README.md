# PicoMate

Pico W food menu display with a REST API backend. The firmware shows a daily randomized menu on an OLED display; pressing the encoder button fetches live data from the server over WiFi.

## Architecture

```
Pico W (C SDK + lwIP)               macOS / Linux Server (Rust + Axum)
├─ SSD1306 OLED (I2C)               ├─ REST API on :9091
├─ Rotary encoder (PIO)             ├─ SQLite database
├─ RGB LED (PIO/WS2812)             └─ Web UI at http://localhost:9091
├─ Buzzer (PWM)
└─ Button → WiFi fetch on press
```

## Prerequisites

| Tool | Purpose |
|------|---------|
| `cmake` + `make` | Firmware build |
| `arm-none-eabi-gcc` | ARM cross-compiler (`brew install --cask gcc-arm-embedded`) |
| Pico C SDK 2.2.0 | at `~/.pico-sdk/sdk/2.2.0` |
| `python3` | UF2 flash script |
| `cargo` (Rust) | Server build |
| `sqlite3` | Database init (first time only) |

## First-Time Setup

Initialize the SQLite database (only needed once):

```bash
sqlite3 data/food.db < data/init_db.sql
```

## flash.sh Commands

All operations go through `flash.sh`:

```
./flash.sh              — build firmware + flash to Pico W
./flash.sh build        — build firmware only (no flash)
./flash.sh server       — start REST API server on :9091
./flash.sh help         — show usage
```

Credentials are passed as environment variables:

| Variable | Default | Description |
|----------|---------|-------------|
| `WIFI_SSID` | `myssid` | Your WiFi network name |
| `WIFI_PASS` | `mypassword` | Your WiFi password |
| `HOST_IP` | `192.168.1.100` | Your machine's LAN IP |
| `HOST_PORT` | `9091` | Server port |

Get your LAN IP:
```bash
ifconfig | grep "inet 192"
```

## Build Firmware

```bash
WIFI_SSID="MyNetwork" WIFI_PASS="secret" HOST_IP="192.168.1.42" ./flash.sh build
```

Output: `firmware/build/picomate.uf2`

## Flash Firmware

```bash
WIFI_SSID="MyNetwork" WIFI_PASS="secret" HOST_IP="192.168.1.42" ./flash.sh
```

The script will:
1. Build the firmware
2. Wait for `/Volumes/RPI-RP2` (prompt you to enter BOOTSEL mode if not detected)
3. Copy the `.uf2` file and wait for the Pico W to reboot

To enter BOOTSEL mode: hold the BOOTSEL button, plug in USB, then release.

## Start the Server

```bash
./flash.sh server
```

- Runs in the background, logs to `server/manager.log`
- Web UI: http://localhost:9091
- API base: http://localhost:9091/api

To stop it:
```bash
pkill -f food-manager
```

## Typical Workflow

```bash
# 1. Start the server
./flash.sh server

# 2. Build + flash firmware (Pico W in BOOTSEL mode)
WIFI_SSID="MyNet" WIFI_PASS="pass" HOST_IP="$(ipconfig getifaddr en0)" ./flash.sh
```

After reboot the Pico W shows a randomized menu. Press the encoder button to fetch live menu data from the server.

## API Endpoints

| Method | Path | Description |
|--------|------|-------------|
| GET | `/api/foods/:category` | List foods (`breakfast`, `curries`, `snacks`, `desserts`) |
| POST | `/api/foods/:category` | Add food (name ≤ 18 chars, optional notes) |
| PUT | `/api/foods/:category/:id` | Update food |
| DELETE | `/api/foods/:category/:id` | Delete food |
| GET | `/api/condiments` | List condiments |
| POST | `/api/condiments` | Add condiment |
| DELETE | `/api/condiments/:id` | Delete condiment |
| GET | `/api/menu/packed` | Packed menu for firmware |
| GET | `/health` | Health check |

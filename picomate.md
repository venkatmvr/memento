# DeskPi PicoMate — Hardware Reference

## Features

- Designed for Raspberry Pi Pico and Pico W
- All modules are pre-wired, no soldering and wiring required, out-of-box
- 12 detachable and easy-to-use modules
- All Pico GPIOs available via headers and up to 11 Grove connectors
- Built-in battery connector for on-the-go projects
- MicroPython libraries support for all modules
- 3.3V IO operating voltage

## GPIO Pinout

| Module | Signal | GPIO | Notes |
|--------|--------|------|-------|
| Rotary Encoder | CLK (A) | GP7 | PIO base+1 |
| Rotary Encoder | DT (B) | GP6 | PIO base |
| Rotary Encoder | SW (push) | GP26 | **Active HIGH, use pull-down** |
| Push Button | SW | GP26 | Same pin as encoder SW |
| WS2812 RGB LED | DATA | GP22 | PIO WS2812 |
| Buzzer | PWM | GP27 | PWM slice 5B |
| OLED Display (SSD1315) | SDA | GP16 | I2C0, addr 0x3C |
| OLED Display (SSD1315) | SCL | GP17 | I2C0, addr 0x3C |
| PDM Microphone (ZTS6531S) | CLK | GP9 | |
| PDM Microphone (ZTS6531S) | DATA | GP8 | |
| PIR Sensor (AS312) | OUT | GP28 | |
| 6-Axis IMU (LSM6DS3TR-C) | SDA | GP14 | I2C1 |
| 6-Axis IMU (LSM6DS3TR-C) | SCL | GP15 | I2C1 |

## Firmware Notes

### Encoder SW — Active HIGH (GP26)

The encoder push switch reads **active high** — pressed = HIGH, released = LOW.

**Correct driver setup:**
```c
gpio_pull_down(BUTTON_PIN);       // pull-down, not pull-up
return gpio_get(BUTTON_PIN);      // active-high, no inversion
```

**Wrong (original mistake):**
```c
gpio_pull_up(BUTTON_PIN);         // wrong — leaves pin floating high
return !gpio_get(BUTTON_PIN);     // inverted — press never detected
```

The push button module and encoder SW share GP26. Removing the push button
module and using only the encoder SW requires no code changes — same GPIO,
same active-high behaviour.

### Initialization Order (Pico W)

`cyw43_arch_init()` must be called FIRST in `main()`, before any peripheral
init (`i2c_init`, `gpio`, `pio`), otherwise the board hangs.

### Buzzer

GP27 maps to PWM slice 5, channel B. `pwm_gpio_to_slice_num(27)` returns 5
automatically — no hardcoding needed.

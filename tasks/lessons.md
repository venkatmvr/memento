# Lessons Learned

## DeskPi PicoMate — Encoder SW is Active HIGH

**Bug:** Encoder push button (GP26) never triggered WiFi fetch.

**Root cause:** The encoder SW on PicoMate is active high — pressed reads HIGH,
released reads LOW. The driver was configured active-low (pull-up + `!gpio_get`),
so the logic was inverted and presses were never detected.

**Fix:**
```c
// button.c
gpio_pull_down(BUTTON_PIN);     // was: gpio_pull_up
return gpio_get(BUTTON_PIN);    // was: !gpio_get
```

**Rule:** Always verify active-high vs active-low from the hardware datasheet
before assuming active-low (common default for buttons). On PicoMate, the
encoder SW and push button share GP26 and are both active HIGH.

---

## Buzzer Pin Mismatch

**Bug:** Buzzer silent after init.

**Root cause:** Buzzer was hardcoded to GP15 but PicoMate wires it to GP27.

**Fix:** `#define BUZZER_PIN 27`

**Rule:** When using a pre-wired board like PicoMate, verify all pin assignments
against the official wiki/schematic before writing drivers. Don't assume pin
numbers from generic examples.

---

## WiFi Credentials Must Be PUBLIC on the Drivers Library Target

CMake `target_compile_definitions` for `WIFI_SSID`/`WIFI_PASS` must be set
`PUBLIC` on the `drivers` library target, not `PRIVATE` on the executable.
Otherwise the credentials don't propagate to `wifi.c` inside the library.

Verify with: `strings picomate.elf | grep <your_ssid>`

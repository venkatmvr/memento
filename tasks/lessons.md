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

---

## WiFi "failed err=2" After Clean Build = Placeholder Credentials Baked In

**Symptom:** WiFi fails with `err=2` (NOIP/DHCP timeout), `netif=ok`. Looks like
a DHCP bug. It's not — the Pico is connecting with `myssid`/`mypassword`.

**Root cause:** Running `./flash.sh` without env vars silently uses placeholder
defaults. The Pico associates to some AP (or fails silently) and DHCP never
completes because the credentials are wrong.

**How to flash correctly:**
```bash
WIFI_SSID="hunter-2.4" WIFI_PASS="<password>" HOST_IP="192.168.1.195" ./flash.sh
```

**Verify before chasing firmware bugs:**
```bash
strings firmware/build/picomate.elf | grep hunter
```
If it prints nothing, the binary has wrong credentials — rebuild with env vars.

**Prevention:** CMakeLists.txt now hard-errors if placeholder credentials are
used, so a bare `./flash.sh` will fail at configure time rather than silently
shipping wrong credentials.

---

## WiFi Fast Reconnect — Skip Scan + Skip DHCP for Battery Power

**Problem:** Cold-boot WiFi connect takes ~35s (scan + DHCP). On a battery device
waking from dormant every few minutes, this kills power budget and UX.

**Root cause of slow DHCP:** `cyw43_arch_wifi_connect_timeout_ms` returns `ret=2`
(joined AP, DHCP still pending) after 10s. Our DHCP wait adds 15-25s more.
On cold boot, first attempt often fails with `-7` (AP timing) requiring a retry,
pushing total to 35s+. Second user attempt always succeeds instantly because DHCP
completed in background — the device was connected all along, just our timeout fired.

**Solution — two-level cache in wifi.c:**

1. **Skip AP scan** — cache the AP's BSSID after first join. Use `cyw43_wifi_join()`
   with BSSID + `CYW43_CHANNEL_NONE` directly, bypassing the SSID scan. Saves 2-4s.

2. **Skip DHCP** — cache IP/netmask/gateway after first successful DHCP. On reconnect,
   call `dhcp_stop()` + `netif_set_addr()` to set IP statically. Saves 25-30s.

Combined result: reconnect drops from ~35s → ~1-2s (WPA2 handshake only).

**Flash persistence** — cache also written to last 4KB flash sector so it survives
power resets. Written at dormant entry (WiFi already torn down — safe to disable
interrupts for flash erase/program). Loaded at boot before first connect.

```c
// Boot sequence
cyw43_arch_init();
wifi_cache_load();      // reads flash → if valid, first connect is also fast

// Dormant entry (after wifi_disconnect + cyw43_arch_deinit)
wifi_cache_persist();   // ~50ms flash write, safe with interrupts disabled
cyw43_arch_deinit();
```

**Cache lifecycle:**

| Event | Connect time |
|---|---|
| First ever power-on (no flash cache) | ~35s — full scan + DHCP |
| First successful connect | Cache written to flash immediately |
| **Any power-on after first connect** | **~1-2s** — flash cache valid |
| PIR wake from dormant (same session) | ~1-2s — RAM cache valid |
| OLED timeout → dormant | `wifi_cache_persist()` also written at dormant entry |
| Server unreachable | `wifi_cache_clear()` wipes RAM + flash → next is full DHCP |

**The 35s cold start only ever happens once** — the very first time the device
connects to WiFi. After that, power it off at any time and it comes back fast.

**Gotcha:** Originally cache was only written at dormant entry. Power cycling
before dormant still caused 35s on next boot. Fix: call `wifi_cache_persist()`
immediately after every successful slow-path connect.

**Key SDK APIs used:**
- `cyw43_wifi_join(&cyw43_state, ssid_len, ssid, key_len, key, auth, bssid, CYW43_CHANNEL_NONE)` — direct BSSID join
- `cyw43_wifi_get_bssid(&cyw43_state, bssid[6])` — read connected AP MAC
- `dhcp_stop(netif_default)` + `netif_set_addr(netif, &ip, &mask, &gw)` — static IP
- `flash_range_erase(offset, FLASH_SECTOR_SIZE)` + `flash_range_program(offset, buf, FLASH_PAGE_SIZE)` — persist to flash
- Flash offset: `PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE` (last 4KB sector)
- **Interrupts must be disabled during flash write** — only safe when WiFi is torn down

**Rule:** Never write to flash while WiFi background arch is active — CYW43 uses
hardware alarms/IRQs that will be blocked for the ~50ms erase+program duration,
risking dropped beacons and connection loss.

---

## ESP32-S3 Deep Sleep — GPIO0 Is the Only Reliable Wakeup Button on Memento

**Board:** Adafruit Memento (#5420)

**Problem:** Trying to use OK button (AW9523, GPIO expander) for deep sleep wakeup.

**Root cause:** AW9523 buttons are behind I2C — I2C powers down during deep sleep.
GPIO3 (shared IRQ net: AW9523 /INT + LIS3DH INT1) cannot be used because:
- LIS3DH INT1 is **push-pull active-high** (not open-drain)
- Not asserting = drives GPIO3 **LOW** — so GPIO3 is always LOW at rest
- AW9523 open-drain INT cannot override LIS3DH push-pull LOW

**Only option:** GPIO0 (Shutter/cheese button, front face of board) — the only
direct RTC-capable GPIO wired to a user button on Memento.

**Spurious wake fix:** GPIO0 has no external pull-up. USB JTAG disconnect during
sleep entry can glitch GPIO0 LOW, triggering immediate wake. Fix:
1. Enable internal pull-up + keep RTC peripherals on during sleep
2. On EXT0 wake: check GPIO0 level. If HIGH → spurious, re-enter sleep immediately

```c
// sleep_init() — called at top of app_main() before any other init
case ESP_SLEEP_WAKEUP_EXT0:
    gpio0_input_pullup();
    vTaskDelay(pdMS_TO_TICKS(5));
    if (gpio_get_level(GPIO_NUM_0) == 1) {
        // Spurious wake — skip full boot, go back to sleep
        esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
        esp_deep_sleep_start();
    }
```

**"Error: read failed: Device not configured"** in monitor after sleep entry is normal —
USB serial drops when chip powers down. Not a firmware error.

**Rule:** On Memento, accept GPIO0 (Shutter) as the sleep wakeup button.
ULP-RISC-V polling AW9523 is the only path to using other buttons, but it is
significantly more complex.

---

## WS2812 NeoPixel — LED Latches Across Deep Sleep (Known Bug, Low Priority)

**Board:** Adafruit Memento — NeoPixel on GPIO1 (back face, not user-visible)

**Symptom:** LED shows residual color (yellow → green) after entering deep sleep,
despite `neopixel_off()` bit-banging 24 zero bits before sleep.

**Root cause (layered):**

1. **DFS timing bug (fixed):** Cycle counts for WS2812 bit-bang were hardcoded for
   240 MHz. ESP-IDF DFS clocks CPU to 80 MHz when WiFi is idle. At 80 MHz,
   96 cycles = 1.2 µs → looks like T1H → all bits read as 1 → white.
   **Fix:** Use `ets_get_cpu_frequency()` from ROM to scale cycle counts to actual MHz.

2. **gpio_config race (fixed):** `gpio_config()` takes ~8–10 µs during which GPIO1
   floats HIGH. WS2812 picks this up as 8 garbage bits in the Green channel → green.
   **Fix:** Add 100 µs LOW reset after gpio_config to flush garbage before transmission.

3. **Deep sleep GPIO float (open bug):** After the zero frame is sent correctly,
   `esp_deep_sleep_start()` shuts down digital GPIO drivers. GPIO1 (non-RTC GPIO)
   floats HIGH. WS2812 latches ghost data → shows green during sleep.
   `gpio_hold_en(GPIO_NUM_1)` was tried but did not resolve the issue.

**Why it's low priority:** NeoPixel is on the **back face** of Memento — not
visible during normal use. The device wakes correctly; LED clears on next boot.

**Fix paths to investigate:**
- Use `RTC_GPIO` hold: GPIO1 is not an RTC GPIO on ESP32-S3 — requires ULP or
  routing data line through an RTC-capable GPIO
- Use `led_strip` managed component (idf_component.yml) + send zeros via RMT
  *before* WiFi connects (no GDMA conflict at boot) and *after* WiFi disconnects
  (no conflict at sleep entry)
- Tie GPIO1 LOW via hardware (series resistor + FET) controlled by another GPIO
  that IS RTC-capable and can be held LOW during sleep

**Reference:** `firmware/components/sleep/sleep.c` → `neopixel_off()` + `sleep_enter()`

---

## BLE HID (HOGP) Keyboard — macOS Pairing Never Completes ❌

**Status:** Not working. Extensive attempts made, issue unresolved.

**What was built:** NimBLE HOGP keyboard on ESP32-S3 (`firmware/components/ble_hid/`).
Advertising works, LE connection establishes, but pairing with macOS never completes.

**Symptoms observed:**
- LE connects (`conn=1`) then disconnects `reason=531` (0x13 = Remote User Terminated) ~1s later
- macOS Bluetooth shows spinner that never resolves, no Connect button appears
- macOS eventually stops trying without adding the device to paired list
- No `BLE_GAP_EVENT_ENC_CHANGE` (encryption) ever fires

**Things tried:**
- `sm_sc=0` (legacy pairing) + `security_initiate()` on CONNECT → disconnect reason=531
- `sm_sc=1` (Secure Connections) + `security_initiate()` on CONNECT → collision, disconnect
- `sm_sc=1`, no `security_initiate()` → macOS sits idle, never initiates
- `sm_sc=1`, `security_initiate()` on `BLE_GAP_EVENT_SUBSCRIBE` → no LE connect events
- `BLE_GATT_CHR_F_READ_ENC` on Input Report only → disconnect reason=531
- `BLE_GATT_CHR_F_READ_ENC | WRITE_ENC` on ALL HID characteristics (per `ble_svc_hid.c`) → macOS spinner, no LE connect events
- `BLE_SM_PAIR_KEY_DIST_ID` added to key distribution
- NimBLE task stack increased 4096 → 6144 (crypto overflow fix)
- Cleared NVS bonds, cleared macOS Bluetooth plist, verified device not in paired list

**Root cause (suspected):** macOS HOGP security exchange incompatibility with NimBLE
"Just Works" (no I/O) pairing. macOS may require either:
1. A passkey display (MITM) flow rather than "Just Works"
2. A specific sequence: service discovery → ATT_INSUFFICIENT_ENCRYPTION → macOS-initiated pairing

**Files:**
- `firmware/components/ble_hid/ble_hid.c` — NimBLE GATT + GAP implementation
- `firmware/components/ble_hid/ble_hid.h` — public API
- `firmware/main/app_deck.c` — Stream Deck app (UI, slot table, BLE callbacks)

**If revisiting:**
- Study `~/esp/esp-idf/components/bt/host/nimble/nimble/nimble/host/services/hid/src/ble_svc_hid.c` — the official NimBLE HID service
- Reference `~/esp/esp-idf/examples/bluetooth/esp_hid_device/` — esp_hid example (uses Bluedroid, not NimBLE, but pairing flow is documented)
- Consider switching to Bluedroid stack (not NimBLE) — `esp_hid_device` example uses Bluedroid for BLE and is a known-working reference
- Consider using `BLE_SM_IO_CAP_DISP_ONLY` + `sm_mitm=1` + passkey display on Memento TFT — more reliable pairing than "Just Works"
- Use `blueutil` CLI for macOS BLE management: `blueutil --paired`, `blueutil --unpair <addr>`, `blueutil --power 0 && blueutil --power 1`

# PicoMate — Project Specification

**Version:** 1.0
**Status:** Feature complete (v1)
**Hardware:** DeskPi PicoMate + Raspberry Pi Pico W
**Stack:** Pico C SDK 2.2.0 + lwIP / Rust + Axum + SQLite

---

## 1. Project Overview

A battery-powered personal food menu assistant. The device displays a daily randomised
meal plan on a small OLED screen. The user can browse the live food database by
ingredient and override individual meal slots. The system is designed for always-on
low-power operation — it spends most of its life in deep sleep and wakes on motion.

---

## 2. Goals

| Goal | Description |
|------|-------------|
| **Daily guidance** | Show a full day's menu (breakfast, lunch, snack, dessert) at a glance |
| **Live sync** | Pull current food database from a home server over WiFi on demand |
| **Ingredient browse** | Let user find meals containing a specific ingredient |
| **Override** | Let user pin a specific dish to a meal slot for today |
| **Battery life** | Run for months on a small battery or solar panel |
| **Zero friction** | No phone, no app, no login — one button does everything |

---

## 3. Functional Requirements

### FR-01 — Daily Menu Display
- The device shall display a daily menu on boot without any user action
- The menu shall include: Breakfast, Lunch (curry + condiment), Snack, Dessert
- The menu shall be generated deterministically from a seed value
- Different seeds shall produce different menus from the same food database

### FR-02 — Seed Cycling
- Rotating the encoder shall cycle through different menus (increment/decrement seed)
- Each rotary step shall produce a visibly different menu
- The seed shall persist across display refreshes within a session

### FR-03 — Live Menu Fetch
- A short encoder button press shall trigger a WiFi connection and fetch the live menu
- The device shall display connection status during fetch ("Connecting...", "Fetch 1/3...")
- On success the device shall display the live menu immediately
- On failure the device shall display an error and fall back to the offline menu
- Fetch shall retry up to 3 times before declaring failure

### FR-04 — Offline Fallback
- When WiFi is unavailable or server is unreachable the device shall continue operating
- The offline menu shall be generated from food data compiled into the firmware
- The offline menu shall be visually indistinguishable from the live menu
- Every compilation the latest food database from sqlite.db would be incorporated into binary

### FR-05 — Ingredient Browser
- A long encoder button press shall enter the ingredient browser
- The browser shall show an alphabetical list of all ingredients from the server
- The user shall be able to scroll the list with the encoder
- Selecting an ingredient shall show the meal categories (Breakfast, Curries, Snacks, Desserts)
- Selecting a category shall show all dishes containing that ingredient in that category
- Selecting a dish shall assign it to the corresponding meal slot in today's menu
- After selection the device shall return to the daily menu showing the updated slot

### FR-06 — Browse Timeout
- Any browse sub-screen shall return to the daily menu after 30 seconds of inactivity
- The daily menu is the idle/home state — it never auto-navigates away

### FR-07 — Long Press Navigation
- A long encoder button press from any browse sub-screen shall return to the daily menu
- A long encoder button press from the daily menu shall enter the ingredient browser

### FR-08 — Audible Feedback
- Every button press (short or long) shall produce a short audible beep
- Beep duration: 80ms

### FR-09 — Motion-Activated Wake
- The device shall wake from sleep on detected motion (PIR sensor)
- On wake the daily menu shall be displayed

### FR-10 — Display Timeout and Dormant Sleep
- The display shall enter dormant sleep after 2 minutes of no user activity
- During dormant sleep power draw shall be minimised (~1mA target)
- All peripherals shall be shut down during dormant sleep
- WiFi shall be disconnected before dormant entry

### FR-11 — WiFi Fast Reconnect
- After the first successful WiFi connection the device shall cache the AP's BSSID
  and the assigned IP address
- The cache shall survive dormant sleep (RAM retained)
- The cache shall survive a full power cycle (persisted to non-volatile flash)
- On reconnect the device shall use the cache to skip AP scan and DHCP negotiation
- Target reconnect time after first connect: ≤ 2 seconds
- If the fast path fails the device shall fall back to a full connect automatically

### FR-12 — Server Food Management
- The server shall expose a REST API to manage food items by category
- Categories: Breakfast, Curries, Snacks, Desserts, Condiments
- Each item shall have: name (≤ 18 chars), optional notes
- The server shall expose a packed endpoint optimised for firmware consumption
- The server shall provide a web UI for adding, editing, deleting food items

---

## 4. Non-Functional Requirements

### NFR-01 — Power
- Average current draw in dormant sleep: ≤ 1 mA
- Target battery life on 1000mAh cell: months (assuming intermittent use)
- WiFi shall only be powered when actively needed (lazy init)

### NFR-02 — Responsiveness
- Menu display on boot: immediate (no WiFi required)
- Encoder rotation response: < 50ms
- Button press acknowledgement (beep): < 100ms
- WiFi reconnect (with cache): ≤ 2 seconds
- WiFi cold connect (first ever): ≤ 35 seconds

### NFR-03 — Reliability
- The device shall recover from WiFi failure without requiring a reboot
- The device shall recover from server unavailability and continue offline
- The device shall recover cleanly from repeated dormant sleep/wake cycles

### NFR-04 — Display Constraints
- OLED: 128×64 pixels, 21 characters wide, 8 rows
- All menu items shall be truncated to fit one row (17 chars of content)
- The display shall never show partial or corrupted content

### NFR-05 — Memory
- Total HTTP response buffer: 10KB (resp_buf)
- Menu item max length: 20 characters
- Max items per category (live fetch): 100
- Max ingredients in browser: 30
- Max foods per ingredient+category: 20

### NFR-06 — Build
- Firmware build shall fail if WiFi credentials are left as placeholders
- Credentials shall never be hardcoded in source — passed at build time via env vars
- Build command: `WIFI_SSID="..." WIFI_PASS="..." HOST_IP="..." ./flash.sh`

---

## 5. Use Cases

### UC-01 — View Today's Menu
**Actor:** User
**Trigger:** Power on, or wake from sleep
**Flow:**
1. Device powers on / wakes
2. Daily menu is displayed immediately from compiled-in data (or last live fetch)
3. User reads the menu

**Outcome:** User sees full day's meal plan
**No WiFi required**

---

### UC-02 — Cycle to a Different Menu
**Actor:** User
**Trigger:** User rotates encoder
**Flow:**
1. User rotates encoder clockwise or counter-clockwise
2. Seed increments or decrements
3. New menu generated and displayed immediately

**Outcome:** User finds a preferred menu combination
**No WiFi required**

---

### UC-03 — Fetch Live Menu from Server
**Actor:** User
**Trigger:** Short press on encoder button
**Flow:**
1. User short-presses encoder button
2. Display shows "Connecting..." then "Fetch 1/3..."
3. Device connects to WiFi (fast path if cache exists, full connect otherwise)
4. Device fetches packed menu from server (`GET /api/menu/packed`)
5. Menu is parsed and displayed
6. Display shows "Live menu OK!" with item counts for 2 seconds
7. Returns to daily menu showing live data

**Alternate — WiFi fails:**
- Display shows "WiFi failed err=N netif=ok/null"
- Returns to offline menu after 1.5s

**Alternate — Server unreachable:**
- Display shows "Server unreach. / WiFi off / Offline menu"
- WiFi cache cleared (IP may be stale)
- Returns to offline menu after 2s

---

### UC-04 — Browse by Ingredient
**Actor:** User
**Trigger:** Long press on encoder button from daily menu
**Precondition:** Server reachable (fetches browse data if not cached)
**Flow:**
1. User long-presses encoder button
2. Display shows "Fetching..." while browse data is loaded
3. Ingredient list displayed (scrollable, up to 30 ingredients)
4. User scrolls with encoder to desired ingredient
5. User short-presses to select ingredient
6. Category list displayed (Breakfast / Curries / Snacks / Desserts)
7. User scrolls to desired category
8. User short-presses to select category
9. Food list displayed (up to 20 dishes)
10. User scrolls to desired dish
11. User short-presses to select dish
12. Dish assigned to that meal slot in today's menu
13. Returns to daily menu showing updated slot

**Alternate — 30s inactivity at any browse screen:**
- Device returns to daily menu automatically

**Alternate — Long press at any browse screen:**
- Device returns to daily menu immediately

**Alternate — No foods for ingredient+category:**
- Display shows "(none)"

---

### UC-05 — Device Goes to Sleep
**Actor:** System
**Trigger:** 2 minutes of no user interaction
**Flow:**
1. System detects inactivity timeout
2. WiFi disconnected
3. WiFi cache persisted to flash
4. All peripherals powered down (OLED off, LED off, buzzer off, PIO stopped)
5. Clock switched to XOSC
6. CPU enters XOSC dormant (~1mA)

**Outcome:** Device draws minimal power

---

### UC-06 — Device Wakes on Motion
**Actor:** PIR sensor (AS312)
**Trigger:** Motion detected in front of device
**Flow:**
1. PIR sensor fires rising edge on GP28
2. CPU wakes from dormant
3. Clocks fully restored (`clocks_init()`)
4. All peripherals re-initialised
5. WiFi cache loaded from flash into RAM
6. Daily menu displayed

**Outcome:** Device is fully operational within ~1 second of motion

---

### UC-07 — Reconnect WiFi After Wake
**Actor:** User
**Trigger:** Short or long press after waking from dormant
**Precondition:** Cache exists in flash (device connected at least once before)
**Flow:**
1. Device wakes (UC-06)
2. User presses button to fetch/browse
3. WiFi connects via BSSID direct join + static IP from cache
4. Connection established in ~1-2 seconds
5. Operation proceeds normally

**Alternate — Cache invalid (stale IP):**
- Fast path fails silently
- Falls through to full scan + DHCP (~35s)
- Cache refreshed after successful connect

---

## 6. System Architecture

```
┌─────────────────────────────────┐     WiFi (lwIP/TCP)    ┌──────────────────────────┐
│         Pico W Firmware         │ ─────────────────────► │    Food Manager Server   │
│         (C SDK 2.2.0)           │                         │    (Rust + Axum)         │
│                                 │ ◄───────────────────── │                          │
│  ┌──────────┐  ┌─────────────┐  │   packed text response │  ┌────────────────────┐  │
│  │  main.c  │  │   menu.c    │  │                         │  │   REST API :9091   │  │
│  │  FSM +   │  │  parse +    │  │                         │  │  /api/foods/:cat   │  │
│  │  event   │  │  render +   │  │                         │  │  /api/menu/packed  │  │
│  │  loop    │  │  generate   │  │                         │  │  /api/condiments   │  │
│  └────┬─────┘  └─────────────┘  │                         │  └─────────┬──────────┘  │
│       │                         │                         │            │             │
│  ┌────▼──────────────────────┐  │                         │  ┌─────────▼──────────┐  │
│  │      Driver Layer         │  │                         │  │  SQLite Database   │  │
│  │  oled / encoder / button  │  │                         │  │  foods.db          │  │
│  │  buzzer / rgb / wifi      │  │                         │  └────────────────────┘  │
│  │  http                     │  │                         │                          │
│  └───────────────────────────┘  │                         │  ┌────────────────────┐  │
│                                 │                         │  │   Web UI           │  │
│  ┌───────────────────────────┐  │                         │  │  localhost:9091    │  │
│  │   Flash (last 4KB)        │  │                         │  └────────────────────┘  │
│  │   WiFi BSSID + IP cache   │  │                         └──────────────────────────┘
│  └───────────────────────────┘  │
└─────────────────────────────────┘
```

---

## 7. UI State Machine

```
                    ┌─────────────────┐
          ┌────────►│  UI_DAILY_MENU  │◄──────────────────────────────┐
          │         │   (idle/home)   │                               │
          │         └────────┬────────┘                               │
          │                  │ long press                             │
          │                  │ (WiFi connect + fetch browse data)     │
          │                  ▼                                        │
          │     ┌────────────────────────┐                           │
          │     │  UI_INGREDIENT_LIST    │                           │
          │     │  scroll encoder        │                           │
          │     └────────────┬───────────┘                           │
          │                  │ short press                            │
          │                  ▼                                        │
          │     ┌────────────────────────┐                           │
          │     │  UI_CATEGORY_SELECT    │                           │
          │     │  scroll encoder        │                           │
          │     └────────────┬───────────┘                           │
          │                  │ short press (fetch foods)              │
          │                  ▼                                        │
          │     ┌────────────────────────┐                           │
          │     │  UI_FOOD_LIST          │                           │
          │     │  scroll encoder        ├───── short press ─────────┘
          │     └────────────────────────┘      (assign + return)
          │
          └──── long press from any sub-screen
          └──── 30s inactivity on any sub-screen
          └──── dormant wake (PIR)
```

**State timeout rules:**
- `UI_DAILY_MENU`: never auto-transitions (home state)
- All others: return to `UI_DAILY_MENU` after 30s inactivity
- All others: return to `UI_DAILY_MENU` on long press

---

## 8. Data Model

### Daily Menu (on-device)
```
DailyMenu {
    breakfast  : string[21]
    curry      : string[21]   // lunch main
    condiment  : string[21]   // lunch side
    snack      : string[21]
    dessert    : string[21]
}
```

### Live Data (fetched from server)
```
MenuData {
    breakfast[]  : up to 100 items
    curries[]    : up to 100 items
    snacks[]     : up to 100 items
    desserts[]   : up to 100 items
}
```

### Packed Wire Format (`/api/menu/packed`)
```
breakfast\n
  item1\n
  item2\n
|\n
curries\n
  item1\n
|\n
...
INGREDIENTS\n
  ingredient1\n
  ingredient2\n
|\n
ingredient1\n
BREAKFAST\n
  dish1\n
|\n
CURRIES\n
  dish1\n
|\n
...
~\n
---END---\n
```

### Menu Generation (LCG)
```
seed → LCG(seed) → s1 → breakfast[s1 % count]
                 → s2 → curry[s2 % count]
                 → s3 → snack[s3 % count]
                 → s4 → dessert[s4 % count]
```
Same algorithm in both firmware (C) and server (Rust) for consistency.

---

## 9. Hardware Pin Map (current — DeskPi PicoMate)

| Component | GPIO | Interface | Notes |
|-----------|------|-----------|-------|
| SSD1306 OLED | GP16 SDA, GP17 SCL | I2C0 @ 400kHz | addr 0x3C, 128×64 |
| Rotary Encoder | GP6 (B), GP7 (A) | PIO1 SM1 | 4 transitions/detent |
| Encoder Button | GP26 | GPIO input | **Active HIGH**, pull-down |
| WS2812 RGB LED | GP22 | PIO1 SM0 | GRB order, brightness capped at 12% |
| Buzzer | GP27 | PWM slice 5B | 2kHz, 50% duty, 80ms beep |
| PIR Sensor | GP28 | GPIO input | AS312, active-high, dormant wakeup |
| WiFi | on-module | CYW43439 | lazy init, deinit before dormant |

---

## 10. Power Management

### States

| State | Current | Trigger in | Trigger out |
|-------|---------|------------|-------------|
| Active (WiFi off) | ~25mA | Boot / PIR wake | 2min inactivity |
| Active (WiFi on) | ~80mA | Button press | Fetch complete / fail |
| Dormant (XOSC) | ~1mA | 2min inactivity | PIR motion |

### Dormant Sequence
1. Disconnect WiFi → persist BSSID+IP cache to flash
2. `cyw43_arch_deinit()`
3. OLED off, buzzer off, RGB off
4. PIO stopped + instruction memory cleared
5. `clk_sys` switched from PLL → XOSC (12MHz)
6. GP28 configured as dormant wakeup (rising edge)
7. `xosc_dormant()` — CPU halted

### Wake Sequence
1. `clocks_init()` — full PLL restore (all clock domains)
2. CYW43 re-init
3. I2C0, OLED, encoder, button, buzzer, RGB, PIR re-init
4. `wifi_cache_load()` — BSSID+IP ready for fast reconnect
5. Daily menu displayed

---

## 11. WiFi Architecture

### Connection Strategy

```
wifi_connect() called
        │
        ▼
  cache.valid?
    YES ──► cyw43_wifi_join(BSSID, CHANNEL_NONE)    ← skip AP scan
             poll link_status, max 8s
             cache_apply() → dhcp_stop + netif_set_addr ← skip DHCP
             return true  (~1-2s total)
        │
        NO / fast path failed
        │
        ▼
  Full connect: cyw43_arch_wifi_connect_timeout_ms (3 retries × 10s)
  DHCP wait: poll netif_default IP, max 25s
  cache_save_ram() + wifi_cache_persist() → flash
  return true  (~35s worst case, only on first ever connect)
```

### Cache Persistence
- **RAM:** survives dormant sleep (RP2040 SRAM powered during XOSC dormant)
- **Flash:** last 4KB sector (`PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE`)
- **Magic:** `0xC4C4E001` — invalid sector = full connect on next boot
- **Written:** immediately after every successful slow-path connect
- **Invalidated:** on server-unreachable (possible stale IP)

---

## 12. Key Design Decisions

| Decision | Choice | Rationale |
|----------|--------|-----------|
| Language | C (firmware), Rust (server) | C SDK required for reliable CYW43/lwIP on Pico W; Rust for safe server |
| WiFi stack | `pico_cyw43_arch_lwip_threadsafe_background` | Only confirmed-working TCP stack on Pico W (Embassy TCP broken) |
| Menu generation | LCG seed | Deterministic, reproducible, no RNG hardware needed |
| Offline fallback | Compiled-in food arrays | No dependency on connectivity for core function |
| Wire format | Custom packed text | Minimises payload size vs JSON; fits in 10KB buffer |
| Display driver | Custom SSD1306 | No bloat, direct I2C control, 6×8 font |
| Encoder decode | PIO quadrature | Reliable hardware decode, no interrupt bounce |
| Sleep | XOSC dormant | Deepest sleep on RP2040 without external components |
| WiFi power | Lazy init + deinit | WiFi off at boot and during sleep; only on for fetch window |

---

## 13. Repo Structure

```
picomate/
├── firmware/
│   ├── app/
│   │   ├── main.c          — FSM, event loop, dormant
│   │   ├── menu.c          — menu generation, parsing, rendering
│   │   ├── menu.h          — data types, UI state enum
│   │   └── food_data.h     — compiled-in food arrays (offline fallback)
│   ├── drivers/
│   │   ├── oled.{c,h}      — SSD1306 I2C driver
│   │   ├── encoder.{c,h}   — PIO quadrature decoder
│   │   ├── button.{c,h}    — short/long press detection
│   │   ├── buzzer.{c,h}    — PWM beep
│   │   ├── rgb.{c,h}       — WS2812 PIO driver
│   │   ├── wifi.{c,h}      — CYW43 connect + fast-reconnect cache
│   │   └── http.{c,h}      — lwIP raw TCP HTTP GET
│   ├── pio/
│   │   ├── ws2812.pio
│   │   └── quadrature_encoder.pio
│   ├── lwipopts.h          — lwIP config (must be in project root)
│   └── CMakeLists.txt
├── server/                 — Rust + Axum REST API + Web UI
├── data/
│   ├── food.db             — SQLite database
│   └── init_db.sql         — schema + seed data
├── tasks/
│   └── lessons.md          — hard-won debugging lessons
├── flash.sh                — build + flash + server launcher
├── SPEC.md                 — this document
└── README.md
```

---

## 14. Portability Notes

The use cases (UC-01 through UC-07) and functional requirements (FR-01 through FR-12)
are **hardware-agnostic**. They describe what the system does, not how.

When moving to new hardware, the following layers need replacement while the
use cases and requirements remain valid:

| Layer | Current | Portable? |
|-------|---------|-----------|
| Display | SSD1306 I2C, 128×64 | Replace driver, keep `oled_print/oled_str/oled_flush` API |
| Input | Rotary encoder + button, PIO | Replace driver, keep `encoder_get_delta()` + `button_is_pressed()` API |
| WiFi | CYW43 + lwIP + Pico C SDK | Replace with any TCP stack exposing connect/HTTP GET |
| Sleep | RP2040 XOSC dormant | Replace with platform sleep; preserve wake-on-motion trigger |
| Flash cache | RP2040 flash sector | Replace with EEPROM, NVS, or filesystem |
| Server | Rust + Axum + SQLite | Fully portable — any HTTP server with same API |
| Wire format | Custom packed text | Fully portable — independent of hardware |
| Menu logic | LCG seed, category model | Fully portable — pure C/logic, no hardware dependency |

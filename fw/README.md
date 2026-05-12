# Paperflux — Firmware

Collection of PlatformIO firmware projects for the Paperflux hardware.
Each sub-folder is an independent project targeting the same base board.

## Hardware

| Component | Details |
|---|---|
| MCU | SparkFun Pro Micro ESP32-C3 |
| USB-C PD controller | AP33772S (I2C @ 0x52) |
| Thermal printer | Adafruit-compatible, UART1 — RX: GPIO10, TX: GPIO4 @ 9600 baud |

---

## Firmware projects

### `usb-pd-test`

**Purpose:** validate the AP33772S USB-C Power Delivery sink controller.

Negotiates the best available voltage from the source by trying a user-defined priority list. Monitors voltage, current and temperature in a loop and reports them over Serial.

**Features:**
- Reads and displays all source PDO profiles on boot
- Priority-based PDO selection (first match in the list wins)
- Verifies measured VBUS against the negotiated target (±500 mV tolerance)
- Periodic Serial telemetry: `V=9040mV  I=480mA  T=25C`

**Configuration** (`src/main.cpp`):
```cpp
UsbPD pd({
  {9000, 2000},  // 9V @ 2A — preferred
  {5000, 2000},  // 5V @ 2A — fallback
});
```

**Library:** `lib/usb-pd/` — two-layer architecture:
- `AP33772S` — low-level I2C driver (register access, PDO parsing)
- `UsbPD` — high-level wrapper (negotiation logic, monitoring)

**Serial output:** 115200 baud

---

### `printer-test`

**Purpose:** validate the thermal printer independently of the rest of the stack.

Runs a one-shot test on boot, printing through each capability of the Adafruit Thermal library, then halts. No WiFi or USB-C PD negotiation involved.

**Test sequence:**

1. Centred title text (`PAPERFLUX`) in large font
2. Font styles — normal, bold, underlined, sizes S / M / L
3. Bitmap rendering — Adafruit logo (75×75 px)
4. High-resolution bitmap — QR code (135×135 px)

**Printer wiring:** UART1 — RX: GPIO10, TX: GPIO4 @ 9600 baud

**Dependencies:**

- `adafruit/Adafruit Thermal Printer Library @ ^1.4.1`

**Serial output:** 115200 baud

---

### `network-test`

**Purpose:** validate WiFi connectivity and internet access.

Connects to a WiFi network, prints connection details, then performs a lightweight HTTP connectivity check. Monitors signal quality in the loop.

**Test sequence:**

1. Connect to WiFi — dots printed while waiting
2. Print IP, gateway, DNS and RSSI once connected
3. HTTP GET to `clients3.google.com/generate_204` — expects `204 No Content`
4. Loop: print RSSI every 5 seconds

**Configuration:** copy `src/wifi-credentials-example.h` to `src/wifi-credentials.h` and fill in your SSID/password (`wifi-credentials.h` is gitignored).

**Dependencies:** WiFi and HTTPClient are built into the ESP32 Arduino core — no `lib_deps` needed.

**Serial output:** 115200 baud

---

### `paperflux`

**Purpose:** main firmware — integrates USB-C PD power, WiFi, thermal printer and periodic scheduling into a single bootable image.

On boot, initialises all subsystems then enters a loop that triggers a print job at a configurable interval. The interval and print content are the only two things to edit in `src/main.cpp`.

**Boot sequence:**

1. Negotiate USB-C PD power (9V @ 2A preferred, 5V @ 2A fallback)
2. Connect to WiFi and print IP / RSSI
3. Initialise the thermal printer
4. Sync time via NTP and report next scheduled print

**Scheduling** (`src/main.cpp`):

```cpp
Scheduler scheduler(SCHED_WEEKS(1));  // trigger every week
// other options: SCHED_HOURS(1), SCHED_DAYS(1), SCHED_MINUTES(30) …
```

The last print timestamp is persisted in the ESP32's NVS flash so the schedule survives reboots. On first run the print fires immediately.

**Configuration:** copy `src/wifi-credentials-example.h` to `src/wifi-credentials.h` and fill in your SSID/password (`wifi-credentials.h` is gitignored).

**Libraries:**

- `lib/usb-pd/` — `AP33772S` driver + `UsbPD` wrapper
- `lib/network/` — `Network` WiFi + NTP wrapper
- `lib/printer/` — `Printer` thermal printer wrapper (exposes `Adafruit_Thermal` via `printer.get()`)
- `lib/scheduler/` — `Scheduler` interval trigger (NTP time + NVS persistence)

**Dependencies:**

- `adafruit/Adafruit Thermal Printer Library @ ^1.4.1`

**Serial output:** 115200 baud

---

## Getting started

Requirements: [PlatformIO](https://platformio.org/) (CLI or VSCode extension).

```bash
# Build
cd usb-pd-test
pio run

# Flash
pio run --target upload

# Open serial monitor
pio device monitor
```

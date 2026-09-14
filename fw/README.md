# PaperFlux — Firmware

Firmware for the [PaperFlux board](../ecad/). It negotiates USB-C Power Delivery,
joins a WiFi network, fetches a PNG ticket from the [web service](../web/) over
HTTPS and prints it on a 58 mm thermal printer. By default, it prints once a week.

Built with [PlatformIO](https://platformio.org/) on the Arduino framework for the
ESP32-C3.

---

## What it does

**Boot** ([src/main.cpp](src/main.cpp)):

1. Report the reason for the last reset — `brownout` after a supply sag,
   `panic` or `task watchdog` after a crash, `power-on` after a clean plug-in
2. Negotiate USB-C PD power — 9 V @ 2 A preferred, 5 V @ 2 A fallback
3. Connect to WiFi, retrying after 5, 10, 20 and 40 s, then every 60 s, until
   it succeeds
4. Open the thermal printer's UART (UART1 @ 9600 baud). Its settings are pushed
   before the first ticket, no sooner than 2 s after VOUT came up — the
   printer drops commands while it boots
5. Sync the clock over NTP — required before any HTTPS fetch, since the
   certificate's validity dates are checked against the system time

**Loop** (one tick per minute):

- Reconnect WiFi if the link dropped
- Retry the NTP sync if it has never succeeded (nothing prints until the clock is
  trustworthy)
- If the interval has elapsed, re-read VOUT to confirm the PD output is still
  up — renegotiating and re-pushing the printer settings if it is not — then
  fetch the ticket and print it

A ticket that fails to print stays due; it is retried after 1, 2, 4 … up to 60
minutes rather than on every tick, because a failure occurring mid-image would
otherwise waste a length of paper every minute. The backoff survives a reboot:
a job that takes the board down with it — a brownout when the head fires, a
hang the timeout restarts — waits out the next level after boot instead of
printing again straight away.

The print job runs in a dedicated FreeRTOS task with a 16 KB stack. That is
sized from measurement: a complete print, TLS handshake included, uses about
5 KB — ESP-IDF's mbedTLS keeps its buffers on the heap. The stack is a static
buffer, so it cannot fail to allocate after a long uptime, and each run reports
how much of it was actually used. A job still running after 40 minutes — a
hang, since the slowest legitimate one, the tallest accepted ticket behind
three slow redirects, takes about 29 — restarts the board; the
ticket stays due and the boot report records the timeout.

The date of the last successful print is stored in NVS flash, so a reset or a power
cycle never causes a reprint — only a genuinely elapsed interval does.

---

## Hardware

The target is the PaperFlux board. Its schematic and pinout are in [ecad/](../ecad/).

| Component | Details |
|---|---|
| MCU | ESP32-C3-MINI-1 (4 MB flash, native USB on the USB-C connector) |
| USB-C PD sink | AP33772S at I²C address `0x52`, reached through a PCA9306 level shifter on SDA = GPIO5, SCL = GPIO6 (default `Wire` pins) |
| Thermal printer | DP-EH400/2, 58 mm / 384 px. Data on J2: UART1, RX = GPIO10, TX = GPIO4, 9600 baud. Power on J3, the negotiated PD voltage |
| Buttons | RESET (`EN`), BOOT (GPIO9) |

The build uses PlatformIO's `sparkfun_pro_micro_esp32c3` board definition. It
matches the module: ESP32-C3, 4 MB flash, USB CDC console, same default I²C pins.

Flashing needs a USB-C **data** cable. Many bundled cables are charge-only, and
with those the board does not enumerate.

---

## Requirements

PlatformIO Core (CLI) or the PlatformIO VSCode extension:

```bash
# CLI, via pip
pip install -U platformio

# or via Homebrew
brew install platformio
```

The toolchain, the ESP32 platform and the libraries listed in
[platformio.ini](platformio.ini) are downloaded automatically on the first build.

Dependencies pulled from the registry:

- `adafruit/Adafruit Thermal Printer Library @ 1.4.1`
- `nodaoli/ArduinoUZlib @ 1.0.2` — software DEFLATE for the PNG decoder

Both are pinned to exact versions, so a rebuild reproduces the ELF a core dump
was taken with.

---

## Configuration

### 1. WiFi credentials (required)

Credentials live in a gitignored header. Copy the example and fill it in:

```bash
cp src/wifi-credentials-example.h src/wifi-credentials.h
```

```cpp
// src/wifi-credentials.h
#pragma once

const char* ssid     = "my-network";
const char* password = "my-password";
```

[src/wifi-credentials.h](src/wifi-credentials.h) is listed in
[.gitignore](.gitignore) and will never be committed. The build fails with
`fatal error: wifi-credentials.h: No such file or directory` if the file is
missing.

Only 2.4 GHz networks are supported — the ESP32-C3 has no 5 GHz radio. The
credentials are compiled into the image and stored in plain text in flash, so
treat a flashed board as holding the password.

### 2. Ticket URL

Set in [src/main.cpp](src/main.cpp#L197):

```cpp
#define TICKET_URL "https://paperflux.albanpetit.com/ticket/albanpetit"
```

The endpoint must return a **1-bit PNG**, grayscale (color type 0) or paletted
(color type 3), non-interlaced, at most 32 KB — the real ticket is about 8 KB. Anything wider than 384 px is
cropped to the printable width. This is exactly what the [web](../web/) service
emits.

### 3. Print interval

```cpp
Scheduler scheduler(SCHED_WEEKS(1));
// also: SCHED_DAYS(n), SCHED_HOURS(n), SCHED_MINUTES(n), SCHED_SECONDS(n)
```

Prints keep their cadence: each one is recorded against the slot it was due in,
not the moment it finished, so a ticket that goes out late — a retry, a WiFi
outage — does not push the following ones back. A ticket more than a whole
interval late starts a new cadence from the moment it prints.

On a board that has never printed, the first tick fires immediately. To force a
reprint on a board that already has, erase the flash (see
[Resetting the schedule](#resetting-the-schedule)).

### 4. TLS root certificates

[lib/printer/RootCA.h](lib/printer/RootCA.h) pins the roots trusted for the ticket
endpoint. The certificate is verified, not blindly accepted.

The framework's mbedTLS is built without `MBEDTLS_HAVE_TIME_DATE`, so the
handshake itself never looks at validity dates. The firmware checks the server
certificate's `notBefore`/`notAfter` against the NTP clock after the handshake,
on every redirect hop, and refuses the response otherwise. Only the leaf is
checked: Cloudflare sends GTS Root R4 cross-signed by GlobalSign, which expires
in January 2028, while the chain actually verified ends at the self-signed R4
pinned here.

Redirects are followed by the firmware, up to three hops, HTTPS only.

Cloudflare Universal SSL issues from Google Trust Services or Let's Encrypt, and
each signs from a different root depending on the algorithm — Cloudflare picks the
intermediate, so all four are pinned (GTS Root R4 and R1, ISRG Root X1 and X2),
plus the GlobalSign root that cross-signs GTS Root R1 and R4.

If the log shows `Connection failed (-1)` and the network is otherwise fine, the
issuing CA has probably rotated. Inspect the chain and regenerate the bundle:

```bash
openssl s_client -connect paperflux.albanpetit.com:443 -showcerts
```

### 5. Printer tuning

Top of [lib/printer/Printer.cpp](lib/printer/Printer.cpp#L34) — adjust if the print
comes out too faint or too slow:

| Macro | Default | Effect |
|---|---|---|
| `HEAT_TIME` | `200` (2000 µs) | Higher = darker, slower, more heat |
| `HEAT_INTERVAL` | `40` (400 µs) | Cool-down between pulses |
| `DOT_PRINT_TIME_MS` | `20` | Wait per dot row — too low leaves white streaks |
| `PRINT_BAUD` | `9600` | Must match the printer's factory setting |

---

## Build

```bash
pio run
```

`make` does the same. The build is incremental; `pio run --target clean` starts over.

The board uses the `huge_app` partition layout (3 MB application, no OTA slot,
no filesystem) — see [platformio.ini](platformio.ini). `nvs` stays at `0x9000`
and `coredump` at `0x3f0000`, so the stored print date and any crash dump are
unaffected by a firmware update.

---

## Flashing

### Standard flow

```bash
pio run --target upload
```

or, with the Makefile:

```bash
make upload
```

PlatformIO auto-detects the serial port, resets the board into the bootloader over
DTR/RTS and uploads at 921600 baud.

### Selecting the port explicitly

Auto-detection picks the wrong device when several USB serial adapters are
connected. List the candidates and pass the right one:

```bash
pio device list                      # or: ls /dev/cu.usb*   (macOS)
pio run --target upload --upload-port /dev/cu.usbmodem101
```

On Linux the port is usually `/dev/ttyACM0`, and your user must be in the
`dialout` group. On Windows it is a `COMx` port.

To make it permanent, add to [platformio.ini](platformio.ini):

```ini
upload_port = /dev/cu.usbmodem101
monitor_port = /dev/cu.usbmodem101
```

### Manual bootloader mode

If the auto-reset fails (`Failed to connect to ESP32-C3`, or the port vanishes
mid-upload — common with native-USB boards), force the ROM bootloader by hand:

1. Hold **BOOT**
2. Tap **RESET**
3. Release **BOOT**
4. Run the upload — the port may have changed name, so re-check `pio device list`

Press **RESET** afterwards to leave the bootloader and start the firmware.

### From VSCode

With the PlatformIO extension installed, the status bar carries ✓ (build),
→ (upload) and 🔌 (monitor). Same actions as the CLI.

### With esptool directly

Useful for flashing a prebuilt image on a machine without PlatformIO:

```bash
esptool.py --chip esp32c3 --port /dev/cu.usbmodem101 --baud 921600 \
  write_flash -z --flash_mode qio --flash_freq 80m --flash_size 4MB \
  0x0     .pio/build/sparkfun_pro_micro_esp32c3/bootloader.bin \
  0x8000  .pio/build/sparkfun_pro_micro_esp32c3/partitions.bin \
  0x10000 .pio/build/sparkfun_pro_micro_esp32c3/firmware.bin
```

`pio run --target upload -v` prints the exact command PlatformIO uses, offsets
included — trust that over the snippet above if the partition layout ever changes.

---

## Serial monitor

```bash
pio device monitor        # or: make monitor
```

**115200 baud** — the USB console. The `9600` that appears in the source is the
thermal printer's UART, not this one.

Logs are tagged and levelled by [lib/logger/Log.h](lib/logger/Log.h) —
`..` info, `OK` success, `WW` warning, `EE` error:

```
[MAIN  ] ..  Boot — last reset: power-on
[USB-PD] OK  Voltage OK (9V)
[WIFI  ] OK  IP=192.168.1.42  RSSI=-58dBm
[PRINT ] OK  UART ready
[NTP   ] OK  2026-09-03 20:11:04 UTC
[SCHED ] ..  Next print in 6d 4h 12m
```

Lines from the print task and from the loop are serialised behind a mutex, so
they never interleave mid-message.

Because the board uses native USB CDC, the port disappears on every reset and the
monitor drops with it — reopen it after a reset, and expect the first log lines to
be missed if you attach late.

---

## Reading back a print you could not watch

The single USB-C connector carries both the PD contract and the USB console, so
a ticket that needs a bench supply cannot be observed over serial — printing and
watching are mutually exclusive on this hardware.

Every attempt therefore records itself in NVS, and the next boot replays it:

```
[MAIN  ] ..  Boot — last reset: power-on
[PRINT ] ..  Last attempt, 2026-09-14 16:55:51 UTC: printed after 159s
[PRINT ] ..    stack 5136 of 16384 bytes used, 11248 free
[PRINT ] ..    lowest free heap that boot: 70068 bytes
[PRINT ] ..    PD protection during the job: none
```

A job the board did not survive is reported too. The record is written as
`INTERRUPTED` before the first byte reaches the printer, so after a brownout the
boot shows it next to the reset reason instead of the previous run's figures:

```
[MAIN  ] ..  Boot — last reset: brownout — supply sagged
[PRINT ] WW  Last attempt, 2026-09-14 17:02:10 UTC: INTERRUPTED — the board reset mid-job
[MAIN  ] EE  Last attempt did not print — next attempt in 1min
```

Print on the external supply, then plug the board into a laptop and open the
monitor. The three numbers that matter — how much stack the TLS handshake
really needed, how low the heap went, how long the ticket took — are all there. So is
any protection the PD controller tripped: `UVP` means the supply sagged below
80 % of the negotiated voltage while the head fired. A job that trips any
protection, or ends with VOUT gone, is recorded as failed, and the ticket stays
due.

---

## Diagnosing a crash

The board's console is its native USB port, so a crash takes the log down with
it and the last thing you see is whatever printed just before. Two things
survive the reset.

**The reset reason**, logged on the next boot:

```
[MAIN  ] ..  Boot — last reset: brownout — supply sagged
```

`brownout` means the 3.3 V rail dropped below the detector threshold — the usual
cause is the print head firing on a supply that cannot hold it, and powering the
board from a laptop port rather than a PD charger is the common way to get there
(the single USB-C connector carries both the PD contract and the USB data, so
the host you monitor from is also the source). `power glitch` is the same story
caught by the glitch detector instead. `panic or exception` and
`task watchdog` point at firmware instead. `USB peripheral` is the reset esptool triggers when
flashing. `power-on` means the board never
reset at all, and the port simply went away under the monitor while the firmware
kept printing.

**The core dump.** Core dumps to flash are enabled in this framework build
(`CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH`, ELF format, 64 KB at `0x3f0000`), so a
panic leaves a full core file in flash. A brownout is not a panic and writes no
dump, so an empty partition alongside a `brownout` reset reason is consistent
rather than contradictory.

Close the serial monitor first — esptool opens the port exclusively and fails
with `Resource temporarily unavailable` while `pio device monitor` holds it.

Reading the partition needs nothing beyond the esptool PlatformIO already
ships. An erased partition reads back as all `0xFF`; anything else is a dump:

```bash
~/.platformio/penv/bin/python ~/.platformio/packages/tool-esptoolpy/esptool.py \
  --chip esp32c3 --port /dev/cu.usbmodem101 --baud 460800 \
  read_flash 0x3f0000 0x10000 coredump.bin
```

The first 24 bytes are an ESP-IDF header (little-endian length, then version),
followed by a standard ELF core file — `\x7fELF` at offset 24. Each task
contributes two `PT_LOAD` segments: a 348-byte TCB, then its stack saved from
the crash-time stack pointer up to the top of the stack. **A stack segment's
size is therefore that task's stack usage**, which identifies the print task at
a glance and measures how close it ran to its limit. The `ESP_EXTRA_INFO` note
holds the TCB address of the task that faulted.

For a symbolised backtrace, `esp-coredump` needs the **exact ELF of the build
that crashed** — a later build resolves addresses to the wrong functions. Keep
`firmware.elf` alongside anything you flash. Homebrew's Python refuses
`pip install` under PEP 668, so use a virtualenv:

```bash
python3 -m venv ~/.venvs/esp-tools
~/.venvs/esp-tools/bin/pip install esp-coredump
~/.venvs/esp-tools/bin/esp-coredump info_corefile --port /dev/cu.usbmodem101 \
  path/to/the/firmware.elf/that/crashed
```

---

## Resetting the schedule

The last print date is persisted in the `scheduler` NVS namespace. Wiping the flash
clears it, so the next boot prints immediately:

```bash
pio run --target erase        # erases the whole flash, firmware included
pio run --target upload
```

---

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| `fatal error: wifi-credentials.h` | The credentials header was never created — see [Configuration](#1-wifi-credentials-required) |
| `Failed to connect to ESP32-C3` | Charge-only cable, wrong port, or auto-reset failed — use manual bootloader mode |
| `[WIFI  ] EE  Connection timeout` | Wrong credentials, or a 5 GHz-only network |
| `E wifi:Association refused too many times` | Followed by `[WIFI  ] WW  Disconnected — reason 208 ASSOC_COMEBACK_TIME_TOO_LONG`: the board was reset while associated, and the access point still holds its previous PMF-protected session. It asks the board to come back later, the driver gives up immediately, and the retry 5 s later connects. It shows twice at boot because the core retries once on its own, too early. Any other reason code is a genuine refusal — see the name it logs |
| `[NTP   ] EE  Sync timeout` | No outbound UDP/123 — the firmware retries every tick and holds the print until the clock is valid |
| `[PRINT ] EE  Clock not set` | NTP has not synced yet; the certificate cannot be validated without a valid clock |
| `[PRINT ] EE  Certificate not valid now` | The server certificate is expired or not yet valid by the NTP clock — a stale certificate on the server, or a clock that NTP set wrong |
| `[PRINT ] EE  Too many redirects` | The endpoint redirected more than three times — a redirect loop on the server |
| `[PRINT ] EE  Connection failed (-1)` | TLS handshake failed — most often a rotated CA, regenerate [RootCA.h](lib/printer/RootCA.h) |
| `[PRINT ] EE  Unsupported bit depth` | The endpoint returned a colour or 8-bit PNG instead of a 1-bit one |
| `[PRINT ] EE  Download stalled` | The body did not arrive in full within 60 s of the headers — a stalled server, or a WiFi drop the socket never noticed. The attempt is abandoned and retried |
| `[PRINT ] EE  No result after 40min` | The print job hung where no timeout reaches; the board restarts, the ticket stays due, the boot report says `TIMED OUT`, and the next attempt waits out the backoff |
| `[PRINT ] WW  Last attempt, …: INTERRUPTED` | The board reset during the job — the reset reason on the line above says why, `brownout` being the usual one. The ticket is held for the backoff interval rather than reprinted at once |
| `[PRINT ] EE  Incomplete download` | The connection closed before the announced Content-Length arrived; the partial ticket is discarded rather than printed |
| `[PRINT ] EE  Truncated download` | The body carries no IEND trailer, so the PNG is incomplete whatever the transport reported |
| `[PRINT ] EE  Compressed data ends early` | The IDAT data runs out before the zlib stream ends — a malformed PNG. Rows already sent stay on paper, but nothing past the end of the data is printed |
| `[PRINT ] EE  Data continues past the last row` | The image declares fewer rows than its data carries — a malformed PNG, rejected since its checksum cannot be reached |
| `[PRINT ] EE  Checksum mismatch` | The ticket data was corrupted in transit; the adler32 trailer did not match |
| `[USB-PD] EE  PD controller unreachable` | Three failed VOUT reads in a row — the I²C link to the AP33772S is down, not just the supply |
| `[USB-PD] WW  VOUT left the … target` | The output went away after a successful negotiation — the supply was unplugged, or a protection opened the switch; the loop renegotiates before printing |
| `[USB-PD] EE  No compatible PDO found` | The charger offers neither 9 V nor 5 V @ 2 A — the printer will be underpowered |
| `[MAIN  ] EE  No USB-PD power` | Renegotiation failed, so the printer has no VOUT; the ticket is held, not marked as printed |
| `[PRINT ] EE  PD protection tripped during the job` | The AP33772S tripped UVP, OVP, OCP or OTP mid-print and opened VOUT — `UVP` points at a supply that cannot hold the print head. The ticket is held and retried even when VOUT came back on its own, as it does after OVP |
| `[PRINT ] EE  VOUT lost during the job` | The printer lost power mid-ticket; the ticket is held and retried instead of being marked as printed |
| `[SCHED ] EE  NVS write failed` | Flash wear or a full NVS partition — the schedule is held in RAM and a reboot will reprint |
| `[SCHED ] EE  Last print is …s in the future — discarding it` | The stored date is more than an interval ahead, so it was recorded under a wrong clock; it is dropped and the ticket prints now |
| Nothing prints, no error | Interval not elapsed; the log line `Next print in …` shows the remaining time |
| Faint or streaky output | Tune `HEAT_TIME` / `DOT_PRINT_TIME_MS` — see [Printer tuning](#5-printer-tuning) |

---

## Project layout

```
fw/
├── platformio.ini              # board, framework, dependencies, baud rates
├── Makefile                    # thin wrapper: all / upload / clean / monitor
├── src/
│   ├── main.cpp                # ticket URL, schedule, boot & loop
│   ├── wifi-credentials.h      # gitignored — your credentials
│   └── wifi-credentials-example.h
└── lib/
    ├── usb-pd/                 # AP33772S I²C driver + UsbPD negotiation wrapper
    ├── network/                # NetworkHelper — connect, retry, link check
    ├── printer/                # Printer — HTTPS fetch, PNG decode, bitmap output
    │   └── RootCA.h            # pinned TLS roots for the ticket endpoint
    ├── scheduler/              # Scheduler — NTP time + NVS-persisted interval
    └── logger/                 # Log — tagged, levelled serial logger
```

# CLAUDE.md

Guidance for Claude Code when working in this repository.

## What this is

A standalone Washington State Ferries monitor for the Waveshare ESP32-S3-Touch-LCD-7. The ferry logic is
ported from the MagicMirror² module [MMM-WaStateFerry](https://github.com/zchadick/MMM-WaStateFerry),
and its behavior should match that module unless a difference is listed below.

**Hardware:** ESP32-S3 (16 MB flash, 8 MB OPI PSRAM). 800×480 RGB parallel panel (ST7262) with a
GT911 touch controller on I2C (address 0x5D, shared with the CH422G). **The touch version
(ESP32-S3-Touch-LCD-7) is required:** a double tap is the only way to refresh by hand. The no-touch
ESP32-S3-LCD-7 isn't supported (the firmware starts on it, but logs that touch wasn't found and has
no manual refresh). The CH422G IO expander drives touch reset (EXIO1), the backlight (EXIO2, on/off
only), LCD reset (EXIO3) and SD chip select (EXIO4).

**Scope.** Keep it extremely simple:
- One route (default Seattle 7 → Bainbridge Island 3) and one precomputed basemap for that area.
- Settings are compile-time only (`include/config.local.h`); reflashing to change them is fine.
- The only touch feature is double tap to refresh (with a cooldown), which also wakes the screen
  during its nightly off hours.
- No other touch features, setup portal, GPIO LEDs or buttons, database logging, multi-route support
  or screen-fade/animation settings.

### Privacy and background processes

The board runs only what the ferry monitor needs, and sends as little off the device as it can.
- **No other processes.** The only tasks are the UI loop and the network task, plus what Wi-Fi and
  the system themselves need (Wi-Fi driver, lwIP, the Wi-Fi event task, esp_timer, idle). Don't add
  background services, and don't start anything the build happens to link in but doesn't use
  (Bluetooth, ESP-NOW, mDNS, a web server, OTA updates).
- **No third-party analytics, telemetry or cloud services**, such as ESP Insights or RainMaker,
  and no crash or usage reporting.
- **Only this traffic leaves the device:**
  - Wi-Fi scan, join and DHCP with the router. The network name comes from the optional
    `CONFIG_HOSTNAME` in `config.local.h`; keep the name itself out of tracked files.
  - DNS lookups through the router.
  - SNTP time sync (`pool.ntp.org`, `time.google.com`, `time.nist.gov`).
  - HTTPS to WSDOT's API.

  Anything new that would send data off the device needs the user's approval first.
- The serial log goes only to the USB cable. Nothing is logged to flash or sent over the network.

## Layout

| Path | What |
|---|---|
| `lib/ferry_core/` | Ferry logic, plain C++17 with no hardware code. Unit-tested on the host. |
| `lib/sim_support/` | Simulator replay logic (recording names, picking a recording by time). Unit-tested. |
| `src/ui/` | The LVGL screen, shared by the board and the simulator. `ui.cpp` has the clock and list; `map_layer.cpp` has the route lanes, the map and markers. `src/ui/fonts/` and `src/ui/map/` are generated (see below). |
| `tools/fonts/` | `build.mjs` turns Roboto, Roboto Condensed and Font Awesome glyphs into LVGL fonts (`npm install && npm run build`). |
| `tools/logo/` | `logo.py`, run by PlatformIO before each board and simulator build (`extra_scripts`): converts the PNG named by the optional `CONFIG_LOGO_FILE` into `src/ui/logo_image.local.c` (git-ignored; no logo without the setting). Plain Python, no packages. |
| `tools/basemap/` | `build.mjs` pre-renders the map with MMM-WaStateFerry's renderer (pinned commit, fetched into `.cache/`) into `src/ui/map/basemap.{c,h}`, and copies the route's two route tracks into `lib/ferry_core/src/route_tracks_data.cpp`. The area, style and tracks are in `map.json`. |
| `src/sim/` | Desktop simulator: headless LVGL display → PNG, curl HTTP, `main`. |
| `src/board/` | Board firmware: `display` (CH422G, RGB panel, LVGL driver), `network` (Wi-Fi, SNTP, HTTPS), `touch` (GT911 reader, first touch point only), `main` (UI loop and network task). |
| `include/` | `config.example.h` (committed), `config.local.h` (git-ignored), `lv_conf.h`, `app_settings.h`, `wsdot_root_ca.h`. |
| `test/` | Unity tests (`test_*/test_main.cpp`) and shared `fixtures.h`. |
| `sim/recordings/` | Recorded WSDOT API responses for replay. |
| `screenshot.png` | The README's picture of the screen, a simulator frame (see Conventions). |

### ferry_core modules

- `pacific_time`: Seattle time from UTC ms, with US daylight-time rules built in (independent of
  the device's time zone). `nextSeattleTimeOfDay` gives the daily reboot time.
- `wsdot_date`: parses `/Date(ms-0700)/` strings and timetable times of day.
- `feeds`: parses the WSF JSON responses (ArduinoJson with filters to keep memory low).
- `delays`: per-vessel delay tracker, cleared on a new service day and after the last sailing.
- `timetable`: the season's timetable. A sailing missing from today's schedule counts as canceled.
- `sailings`: `buildSailings`, which turns the feeds into screen rows.
- `presentation`: `presentRow` (text, tone, italic, departed or canceled for each column), with
  `delayTone`, `spaceTone` and `rowFadePercent` (the stepped fade of rows 7 and 8). All the
  display rules live here, so they're unit-tested. `src/ui`
  only maps tones to colors and lays things out.
- `map_markers`: `buildMapMarkers` (vessel state, label, heading; terminal kind), `ReferenceData`, and
  `MapView`, the basemap's projection. The projection constants come from the generated
  `src/ui/map/basemap.h`.
- `route_tracks`: `RouteTrack` (a route direction's typical path, with distance and time shares per
  point), `snap`, and the lane math (`distanceAtTime`, `timeShareNow`, `shareNow`), from
  MMM-WaStateFerry `map/routeTracks.js` and `map/laneMath.js`. `route_tracks_data.cpp` is generated
  (`builtInRouteTracks`).
- `leg_schedules`: `LegSchedules`, the schedules the route lanes need: the main schedule (reused) and
  the other direction (`scheduletoday`, every refresh), plus tomorrow's after a direction's last
  sailing (`schedule/{date}`, once per date). `parseLegSchedule` (in `feeds`) marks "Via" sailings.
- `lanes`: `buildLanes` (which boats show on each lane, their states, fixes and times), `LaneState`
  (arrivals, held 5 minutes) and `unavailableLanes`, from MMM-WaStateFerry `map/laneData.js`.
  Only boats on the configured route count (docked at one of its terminals or crossing between them).
- `lane_view`: `presentLane`, the lanes' display rules (positions, fill, direction marks, time
  texts, `laneTerminalLabel`); `src/ui/map_layer.cpp` only draws it.
- `ferry_service`: one refresh cycle plus `nextRefreshAt()` (regular interval, and one minute before
  each upcoming scheduled or estimated departure). It also loads the reference data (vessel
  abbreviations, terminal locations and abbreviations) once a day, retrying an hour after a failure,
  and fills `FerryState::map` and `FerryState::lanes` (with "N/A" times after a failed refresh).
- `manual_refresh`: `DoubleTapDetector` (two short taps close together in time and place) and
  `ManualRefreshGate` (the cooldown, counting only manual refreshes). The board polls the touch
  controller every 20 ms from the UI loop and feeds the detector.
- `screen_schedule`: the nightly off hours (`inScreenOffHours`, Seattle time, may wrap past
  midnight), `ScreenSchedule` (a double-tap wake lasts until the next off time), and `flashColorAt`
  (the color flash in the minute before the daily reboot). The board turns the backlight off and
  covers the screen in black (`ui::showCover`). Before `ESP.restart()` it leaves a note in RTC memory
  (the time and any wake), so after the 4:00 AM reboot it starts dark without waiting for SNTP.
- `wifi_problem`: why joining Wi-Fi failed (`classifyWifiFailure`, from ESP-IDF's disconnect reason
  code) and the screen text for it. Before the first data, the board shows that text under
  "Connecting to Wi-Fi…" and logs the reason; after that, the screen keeps the last data. With no
  saved network in range, `noSavedNetworkScreenText` names the saved networks and lists the ones the
  scan did see (`seenNetworksScreenText`, 2.4 GHz only; `seenNetworksLogText` for the log), to tell a
  misspelled name from a hidden, 5 GHz-only or distant network. `joinFailuresScreenText` names each
  saved network in range that couldn't be joined (up to three) and why. `noInternetScreenText` is for
  a network joined without internet (likely a sign-in page): the board shows it when SNTP hasn't set
  the clock 30 s after joining, or the first refresh got no response (`FerryState::lastRefreshNoResponse`).
  While Wi-Fi has a problem, `macAddressScreenText` goes at the bottom right (`ui::showWifiNotice`).
- `platform.h`: the injected `HttpGet`, `Clock` and `Logger`. The board, the simulator and the tests
  each supply their own. Keep hardware and network code out of `ferry_core`.

## Commands

PlatformIO runs from the project-local virtual environment, and packages download into `.pio-core/`
(set by `core_dir` in `platformio.ini`), so nothing is installed system-wide.

```bash
.venv/bin/pio test -e native                    # all unit tests
.venv/bin/pio run -e sim                        # build the simulator
.pio/build/sim/program --once                   # live: one refresh → sim_out/latest.png
.pio/build/sim/program --replay sim/recordings/sample --minutes 60   # replay with a simulated clock
.pio/build/sim/program --record sim/recordings/<name>                # live, saving responses
.venv/bin/pio run -e esp32s3 -t upload          # build and flash the board
.venv/bin/esptool --port <port> flash-id        # check the connection: chip, flash size and PSRAM
```

The full setup, build, flash and update procedure for the board is in
[Building and flashing the board](#building-and-flashing-the-board) below.

Simulator frames go to `sim_out/` (git-ignored): `latest.png`, `frames/<Seattle time>.png`, and
`index.html`, a viewer that reloads the latest frame. To check a layout, run the simulator and read
the PNG. The chat panel can't show embedded local images, so link the file for the user instead.

## Building and flashing the board

This section is written so that anyone with the board can fork the repo and build, flash and
update the firmware on their own computer, alone or with an AI assistant. Follow the steps in order.
Every command runs from the repository root.

The procedure was developed and checked on **macOS** (Intel). The Linux and Windows notes below
follow the same tools' documentation but haven't been tried on this project yet.

### The minimum, to build and flash

If you only want to put the firmware on a board (for example, to change the Wi-Fi settings), this is
all you need, on the computer the board is plugged into:

1. **Python 3.10+** and **PlatformIO Core**. If `pio --version` already works on your computer, you
   can use that `pio` in place of `.venv/bin/pio` in the commands below (6.2.0 is what was tested; if
   the platform download fails, upgrade it or use the `.venv`). Otherwise:
   `python3 -m venv .venv && .venv/bin/pip install platformio==6.2.0`.
2. **The repo**, cloned with git or downloaded as a ZIP.
3. **`include/config.local.h`**, copied from `include/config.example.h` with your Wi-Fi and WSDOT
   values (step 4 of [One-time setup](#one-time-setup-on-a-new-computer)).
4. **The board connected** (switch in UART1, data cable in the UART port; see
   [First-time hardware setup](#first-time-hardware-setup-switch-and-cable)), then
   `.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>`.

The first build downloads the board's platform and compiler (1–2 GB) into `.pio-core/` in the repo,
even if PlatformIO, Arduino or ESP-IDF is already installed elsewhere. That keeps builds identical on
every computer. Not needed for flashing: git, esptool, a C/C++ compiler for the computer (only for the
unit tests), and Node.js (only for regenerating fonts or the map).

The board doesn't keep settings separately: the firmware is one program, built from this code, the
Arduino/ESP-IDF libraries and your `config.local.h`. So even a board flashed recently needs a new
build to change its settings. What carries over between updates is on the computer: once it has
built the firmware, the tools and the download in `.venv/` and `.pio-core/` stay, and updating is
just editing `config.local.h` and running the upload command.

### What gets downloaded, from where, and which version

Nothing below is committed to this repo. It all downloads onto your computer, into folders inside the
repo that git ignores (`.venv/`, `.pio-core/`, `.pio/`). Versions are pinned so a fork builds the same
firmware that was tested here.

| What | Version | Where it comes from | Where it ends up |
|---|---|---|---|
| Python | 3.10 or newer (developed with 3.14) | [python.org](https://www.python.org/downloads/) or your OS | system-wide (you install it) |
| C/C++ compiler for your computer (only for the unit tests) | any recent clang or gcc | macOS: Xcode Command Line Tools (`xcode-select --install`); Linux: your package manager (`build-essential` or `gcc-c++`); Windows: MinGW-w64 (e.g. via MSYS2) | system-wide (you install it) |
| PlatformIO Core (the build tool, `pio`) | 6.2.0 | PyPI package [`platformio`](https://pypi.org/project/platformio/) | `.venv/` |
| esptool (talks to the chip; only needed for checks by hand) | 5.7.0 | PyPI package [`esptool`](https://pypi.org/project/esptool/) | `.venv/` |
| ESP32 platform for PlatformIO (pioarduino) | 61.04.00 | <https://github.com/pioarduino/platform-espressif32/releases/download/61.04.00/platform-espressif32.zip> (set in `platformio.ini`) | `.pio-core/platforms/espressif32/` |
| Arduino-ESP32 core (the "firmware framework": Arduino on top of ESP-IDF 6) | 4.0.0 | <https://github.com/espressif/arduino-esp32/releases/download/4.0.0/esp32-core-4.0.0.tar.xz> (chosen by the platform) | `.pio-core/packages/framework-arduinoespressif32/` |
| Arduino-ESP32 precompiled ESP-IDF libraries | 6.1.1 (sha 051e4c4eb20) | <https://github.com/espressif/arduino-esp32/releases/download/4.0.0/esp32-core-4.0.0-libs.tar.xz> | `.pio-core/packages/framework-arduinoespressif32-libs/` |
| Compiler (GCC for Xtensa ESP32 chips) | 15.2.0 (2025-12-04 build) | <https://github.com/pioarduino/registry/releases/download/0.0.1/xtensa-esp-elf-15.2.0_20251204.zip> | `.pio-core/packages/toolchain-xtensa-esp-elf/` |
| esptool used by PlatformIO's upload | 5.6.0 | <https://github.com/pioarduino/registry/releases/download/0.0.1/esptoolpy-v5.6.0.zip> | `.pio-core/packages/tool-esptoolpy/` |
| ArduinoJson (library) | ^7.4.2 (from `platformio.ini`) | [PlatformIO registry](https://registry.platformio.org/libraries/bblanchon/ArduinoJson) | `.pio/libdeps/esp32s3/` |

Why these and not the "official" ones: Espressif's own PlatformIO platform (`platformio/espressif32`)
still ships Arduino-ESP32 2.x. The community **pioarduino** platform packages the current Arduino-ESP32
releases, so `platformio.ini` points at a specific pioarduino release zip instead of a registry name.

There's no Waveshare download. The display is driven directly with ESP-IDF's `esp_lcd` RGB panel
driver, which is part of the Arduino-ESP32 core. The pins and timings in `src/board/main.cpp` were
copied from Waveshare's board definition for the ESP32-S3-Touch-LCD-7 in
[ESP32_Display_Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel)
(`src/board/supported/waveshare/BOARD_WAVESHARE_ESP32_S3_TOUCH_LCD_7.h`).

The build also uses these settings from `platformio.ini`: board definition `esp32-s3-devkitc-1` as a
base, flash 16 MB, `memory_type = qio_opi` (octal PSRAM), and the Arduino core's partition table
`app3M_fat9M_16MB.csv` (3 MB app).

**Upgrading versions** (do this deliberately, not by accident): change the platform URL in
`platformio.ini` to a newer pioarduino release from
<https://github.com/pioarduino/platform-espressif32/releases>, rebuild, flash, and re-check the screen.
Then update the table above. Don't use the `stable` URL: it moves, so builds stop being repeatable.

### One-time setup on a new computer

1. **Install Python 3.10+ and git** if they aren't already there. Check with `python3 --version`
   and `git --version`.
   The unit tests (step 6) also need a C/C++ compiler for your computer (see the table above). The
   firmware build doesn't: PlatformIO downloads its own compiler for the board. If you only want to
   flash the board, you can skip the compiler and the unit tests.
2. **Fork and clone** the repo, then `cd` into it. On **Windows**, clone to a short path such as
   `C:\esp32_ferry`: the toolchain unpacks into `.pio-core/` inside the repo, and deep folder paths
   can run into Windows' path-length limit.
3. **Create the project's own Python environment** and install the tools into it. Nothing is
   installed system-wide:
   ```bash
   python3 -m venv .venv
   .venv/bin/pip install platformio==6.2.0
   .venv/bin/pip install --only-binary=cryptography esptool==5.7.0   # optional: only for flash-id checks
   ```
   `--only-binary=cryptography` makes pip use a prebuilt `cryptography` wheel. Without it, on some
   Python and OS combinations pip tries to build it from source, which needs Rust and OpenSSL and
   usually fails.
   On **Windows**, the paths are `.venv\Scripts\pio` and `.venv\Scripts\esptool` instead of
   `.venv/bin/...`.
4. **Create your settings file** (it holds your Wi-Fi password and API key, and git ignores it):
   ```bash
   cp include/config.example.h include/config.local.h
   ```
   Then edit `include/config.local.h`:
   - `CONFIG_WIFI_NETWORKS`: your 2.4 GHz Wi-Fi networks (the ESP32-S3 has no 5 GHz), as a list of
     `{"name", "password"}` pairs: one, or several for a board that moves between places. Use `""` as
     the password for an open network, and keep the backslash at the end of each line. The board
     scans and joins the strongest saved network in range (trying the next if that fails), at
     start-up and again after a drop. A `config.local.h` still using the older `CONFIG_WIFI_SSID` /
     `CONFIG_WIFI_SSID_2` settings stops the build with a message to convert it.
   - `CONFIG_WSDOT_API_KEY`: a free WSDOT access code from <https://wsdot.wa.gov/traffic/api/>.
   - The route and display settings can stay at their defaults.

   **Never commit this file or paste its values anywhere.** A built firmware image also contains
   these values, so don't share `.bin` files either.
5. **Download the board's platform and compiler** (about 1–2 GB, a few minutes the first time). This
   also happens automatically on the first build:
   ```bash
   .venv/bin/pio pkg install -e esp32s3
   ```
6. **Check that everything works without the board:**
   ```bash
   .venv/bin/pio test -e native        # unit tests; all should pass (needs the host compiler)
   .venv/bin/pio run -e esp32s3        # builds the firmware; ends with [SUCCESS]
   ```

### First-time hardware setup (switch and cable)

Do this once, before the first flash. Getting the switch and cable right was the hardest part of
bringing this board up, so follow it exactly.

**What you need:**
- The Waveshare ESP32-S3-Touch-LCD-7 (the touch version is required; see What this is).
- **A USB-C cable that carries data.** Many USB-C cables only carry power, and they look identical.
  Use one you know transfers data (for example, one you've used to copy files to a phone). With a
  charge-only cable the board powers up and the demo runs, but the computer never sees a serial port.
- A free USB port on the computer (with an adapter if needed). The board takes all its power from
  this cable; no other power supply is needed.

**The two USB-C ports.** The board has two USB-C ports, labeled on the board:
- **UART**: goes through a WCH CH343 USB-serial chip to the ESP32-S3's serial pins. **Use this one**
  for flashing, for the log, and for power.
- **USB**: the ESP32-S3's own (native) USB. **Don't use it.** On this board it shares its pins with
  the CAN bus through a switch the firmware controls, and it didn't appear on the computer at all
  during bring-up, not even in download mode.

**The UART1/UART2 switch.** The board has several small switches and jumpers on the back. Only one
matters here: the slide switch labeled **UART1 / UART2** (item 15, "UART selection", on the board
diagram on Waveshare's wiki page). It chooses whether the chip's serial line goes to the UART USB-C
port or to the separate UART terminal header.
- It must be in **UART1** for the UART USB-C port to work.
- In **UART2** the computer still shows a serial port, but the chip never answers: esptool and the
  upload fail with "No serial data received", and the log stays silent. The board tested here came
  from the factory set to UART2.
- **Leave every other switch and jumper as shipped.** The others set things like the CAN and RS485
  termination resistors, which this project doesn't use.

**Steps:**
1. Make sure the board is **unplugged** (no power) before touching the switch.
2. Find the **UART1 / UART2** switch and slide it to **UART1**. Use a fingernail or a toothpick; it's
   small.
3. Plug the data-capable USB-C cable into the port labeled **UART**, then into the computer.
4. The screen should light up. A new board shows Waveshare's factory demo; a flashed board shows this
   project's firmware. Either way, that confirms power.
5. Check that the computer sees a serial port (next section). If no new port appears, the cable is
   almost certainly charge-only: try another cable before anything else.

### Connecting the board

1. **Switch in UART1, cable in the UART port**, as in the setup above.
2. **Find the serial port.** The UART port is a WCH **CH343** USB-serial chip (USB ID 1a86:55d3).
   - **macOS:** built-in driver; the port is `/dev/cu.usbmodem<serial number>`. List with
     `ls /dev/cu.usb*`.
   - **Linux:** built-in `cdc_acm` driver; usually `/dev/ttyACM0`. List with `ls /dev/ttyACM*`. You
     may need to add yourself to the `dialout` (or `uucp`) group and log in again.
   - **Windows:** a COM port in Device Manager under "Ports (COM & LPT)". If it doesn't appear,
     install WCH's CH343 driver from <https://www.wch-ic.com/downloads/CH343SER_EXE.html>.
3. **Check the connection** (optional, but a quick test of the cable, switch and port):
   ```bash
   .venv/bin/esptool --port <port> flash-id
   ```
   It should report an ESP32-S3, 16 MB flash and 8 MB embedded PSRAM. If it says "No serial data
   received", put the board into download mode by hand: hold **BOOT**, press and release **RESET**,
   then release **BOOT** (the screen goes dark), and run the command again with
   `--before no-reset` added.

### Flashing (installing) the firmware

```bash
.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>
```

This builds the firmware if needed, writes it to the board and resets the board, and should end with
"Hash of data verified" and `[SUCCESS]`. No buttons are needed: the CH343's control lines put the
chip into download mode automatically. If it fails to connect, use the BOOT/RESET sequence above and
run it again. If the screen stays blank afterwards, press **RESET**.

The first flash replaces Waveshare's factory demo. To get the demo back, use the firmware and
instructions on Waveshare's ESP32-S3-Touch-LCD-7 wiki page.

**Watching the board's log** (115200 baud; opening the port resets the board, which is fine):

```bash
.venv/bin/pio device monitor -e esp32s3 --port <port>     # Ctrl+C to quit
```

The firmware prints its start-up steps and a heartbeat with free memory. Include this log when asking
for help.

### Updating the board later

After changing the code or `include/config.local.h` (for example, a new Wi-Fi password):

1. `git pull` (or merge from upstream) if you're picking up new code.
2. `.venv/bin/pio test -e native` and check that all tests pass. If you changed only
   `include/config.local.h`, or have no host compiler, you can skip this step: the tests don't
   use the settings.
3. Connect the board as above (UART port, switch in UART1).
4. `.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>`.
5. Watch the log or the screen to confirm it started.

Settings are compiled in, so any settings change needs a rebuild and reflash. The tools in `.venv/`
and `.pio-core/` stay installed between updates. Delete those two folders to start fresh; the next
build downloads everything again.

### Other targets (not needed for the board)

- **Simulator** (`-e sim`): builds only on macOS as set up (it links the macOS SDK's curl and zlib).
- **Fonts and basemap** (`tools/fonts`, `tools/basemap`): only needed to change fonts or the map. They
  need Node.js; run `npm install` and `npm run build` in each folder. Their output is committed, so a
  normal board build doesn't need Node.

## Conventions

- **Keep README.md up to date.** Any change to behavior, settings or defaults, hardware
  requirements, setup, build or flash steps, display rules, or limitations updates README.md in the
  same commit (and CLAUDE.md where it covers the same thing).
- **Keep the Mac awake during hardware testing (macOS only).** When testing on the board (flashing,
  watching the serial log, or a test build the user watches on the screen), start `caffeinate -dis`
  in the background first. It keeps the system and the display from sleeping. Stop it as soon as that
  testing is finished, and say that it was started and stopped. This instruction is the permission to
  run it for hardware testing; it isn't needed on Linux or Windows.
- **Spelling:** use American English in docs, comments and UI text ("color", "canceled", "center").
- **Times** are UTC milliseconds (`int64_t`) everywhere. Convert to Seattle time only for display,
  with `formatSeattleTime` and the other `pacific_time` helpers.
- **Tests** are written alongside each behavior change. When porting from MMM-WaStateFerry, port
  its JS test cases case by case.
- **No exceptions** in `ferry_core`. Parsers and loaders return `bool` with an error string.
- **Screen layout** constants (columns, rows, colors) live at the top of `src/ui/ui.cpp`. After a
  layout change, check it by replaying `sim/recordings/scenario-colors`, which covers every display
  state.
- **Keep `screenshot.png` current.** After every visual change (layout, colors, fonts, icons, the map,
  the lanes, display rules), take a new frame with the simulator (`.pio/build/sim/program --once`, or a
  replay that shows the change) and replace `screenshot.png` with `sim_out/latest.png` in the same
  commit, updating its caption in README.md. The simulator's PNGs carry no metadata (only IHDR, IDAT
  and IEND); keep it that way.
- **Marker drawing:** after any change, also replay `sim/recordings/scenario-headings` (one boat per
  heading, 0–359°), and make sure it finishes and the arrows look right.
- **Fonts** are generated: change `tools/fonts/build.mjs`, never the `.c` files. The script passes only
  relative paths to `lv_font_conv`, because the tool copies its command line into each generated
  file.
- **Recordings and logs** must never contain the API key. URLs carry it, so log endpoint names, not
  URLs.
- **Check `config.local.h` after every pull** (or merge from upstream): compare it with
  `include/config.example.h` for new, renamed or removed settings (for example the change from
  `CONFIG_WIFI_SSID` to `CONFIG_WIFI_NETWORKS`). If it needs changes, tell the user what and ask
  whether to update it for them; never copy or show its values.
- **Keep the firmware's software current with every flash**, so the board never runs outdated code
  with known security holes. Before each flash, check for newer releases of the pinned pieces (the
  pioarduino platform and with it Arduino-ESP32 / ESP-IDF, the compiler, LVGL, ArduinoJson, and the
  PlatformIO and esptool versions in `.venv/`), especially security fixes (TLS/mbedTLS, Wi-Fi,
  lwIP). Tell the user what's newer and upgrade deliberately: pin the new version, rebuild, run the
  tests, flash, check the screen and the log, and update the version table (see "Upgrading
  versions" under [What gets downloaded](#what-gets-downloaded-from-where-and-which-version)).

## Things that differ from MMM-WaStateFerry

- The sailing memory is keyed by scheduled time only, because there's one route.
- Requests run one after another, not in parallel.
- In place of the refresh buttons, a **double tap** on the touchscreen refreshes right away. As
  with the buttons, double taps within `CONFIG_TOUCH_REFRESH_COOLDOWN_MS` (default 30 s) of the last
  manual refresh are ignored (timer and pre-departure refreshes don't count toward it), a double tap
  during a refresh joins that refresh, and the regular interval restarts after it. There's no DB
  logging or multi-page handling.
- In place of the STATUS and REFRESH LEDs, the screen shows status: the title's ferry icon turns
  yellow while loading (`ui::setLoading`; the board keeps it yellow for at least 2 s), and the footer
  reports a failed update. MMM-WaStateFerry pulses the icon, but on the board a continuous animation
  during a refresh made the whole screen jitter. Before the first data, `ui::showStatus` shows
  "Connecting to Wi-Fi…" (with the reason, if a join failed) and "Waiting for time…". While Wi-Fi has a
  problem, the board's MAC address is shown at the bottom right.
- The current Seattle time and date are shown at the top right (`ui::tick`); the colon blinks once a
  second.
- The sailing rows show the vessel's three-letter abbreviation (from vesselbasics, looked up by name;
  the full name until it loads), so the time columns fit 4-digit times.
- The bottom fade is stepped and goes by screen position: row 7 at 60% and row 8 at 35%
  (`rowFadePercent`); a list of 6 rows or fewer doesn't fade. `fade`, `fadePoint` and
  `animationSpeed` aren't settings.
- Departed rows are at 60% brightness, lighter than MMM-WaStateFerry's dimmed text, for the LCD.
- `CONFIG_MAX_SAILINGS` defaults to 7 (MMM-WaStateFerry: 5), which with one departed sailing fills
  the screen's 8 rows. A ninth row (two departures in the last 30 minutes) is cut off.
- The board restarts once a day at `CONFIG_DAILY_REBOOT_HOUR:MINUTE` Seattle time (default 4:00 AM),
  using `nextSeattleTimeOfDay`. It's checked between refreshes, never during one. A minute before,
  the screen flashes red, green, blue, white and black (3 s each).
- The screen is off from `CONFIG_SCREEN_OFF_*` to `CONFIG_SCREEN_ON_*` (default midnight to 6:00 AM
  Seattle time): backlight off, screen black, refreshes still running. A double tap wakes it (and
  refreshes, with the usual cooldown) until the next off time. To test it without waiting for night,
  build with `PLATFORMIO_BUILD_FLAGS="-D BOARD_TEST_SCREEN_OFF_MIN=<min> -D BOARD_TEST_SCREEN_ON_MIN=<min> -D BOARD_TEST_REBOOT_EVERY_MIN=5"`
  (minutes after Seattle midnight; reboots at each whole 5 minutes).
- **Route lanes** (MMM-WaStateFerry's `map.lanes`, always on here) show only boats on the configured
  route: docked at one of its two terminals or crossing between them. MMM-WaStateFerry also asks
  WSDOT which other terminals the departing terminal serves (`terminalmates`), fetches those legs,
  and lets the inbound lane start at another terminal (triangle routes); this monitor fetches only
  the other direction of the route, so the inbound lane always runs from the arriving terminal. The
  dock points are 34 px inside the terminal squares (MMM-WaStateFerry: 28), as the text is larger.
  The lanes redraw every 15 s from `ui::tick` (a small redraw, like the clock colon). Only the
  route's two route tracks are built in (`tools/basemap/map.json`).
- **An optional logo** (`CONFIG_LOGO_FILE`, a PNG) at the top left, above the map column, scaled to
  fit 316×70 px. The PNG and its converted image stay out of git (`*.local.*`), so a business's
  logo isn't in the repo.
- **The lanes are simpler than MMM-WaStateFerry's**, to keep the screen calm: no boat names on the
  lanes (the map has them); times without "(actual)" / "(estimated)" tags, an estimate being italic
  with a `*` at the end (`presentLane`); Seattle labeled `SEA`, not WSDOT's `P52`
  (`laneTerminalLabel`); and OUTBOUND / INBOUND at 13 px. The map column (lanes and map, 391 px)
  starts at `MAP_COLUMN_Y` (83 px) in `src/ui/ui.cpp`, so SEA and BBI sit 3 px above the title's
  top (4 px above their squares, `LANE_ABBR_GAP`) and INBOUND is on the footer's baseline; the map is 287 px tall, cut evenly from the top and bottom
  but keeping all of Bainbridge Island.
- Simulator recordings of one direction's schedule add its terminals to the endpoint name
  (`scheduletoday_7_3`, `schedule_3_7`; `sim::endpointName`).
- The map has a single precomputed area with no map settings at runtime. Marker colors and sizes are
  MMM-WaStateFerry's defaults, set in `src/ui/map_layer.cpp`. Map reference data is retried an hour
  after a failed load; MMM-WaStateFerry waits a day.

## Gotchas

- **TLS:** WSDOT's certificate chains to *DigiCert TLS RSA4096 Root G5*, which some stores lack,
  including the macOS system curl (SecureTransport). That curl also rejects `CURLOPT_CAINFO_BLOB`.
  The root lives in `include/wsdot_root_ca.h`. The simulator writes it to `sim_out/wsdot_root_ca.pem`
  for `CURLOPT_CAINFO`, and the board uses the same root.
- **LVGL on macOS:** the `sim` target needs `lib_archive = no`; otherwise the linker drops LVGL's
  global roots (`_lv_anim_ll` and others).
- **LVGL polygons:** `lv_draw_polygon` can loop forever on concave shapes at some angles, which would
  freeze the display. Draw concave shapes as convex pieces; the vessel arrow is two
  `lv_draw_triangle` calls.
- **ArduinoJson 7** stores short decimals as `float` (for example, 47.6 comes back as 47.6000023).
  That's fine for map positions; tests compare coordinates with a tolerance.
- **Replay** freezes vessel data after the last recording, so a boat recorded at the dock keeps its
  sailing "upcoming". That's expected.
- **Board:** the `esp32s3` target uses Arduino-ESP32 4.0 (ESP-IDF 6) from a pinned pioarduino
  release, with PSRAM set to OPI and flash to 16 MB (see
  [Building and flashing the board](#building-and-flashing-the-board)). The display is driven with
  ESP-IDF's `esp_lcd` RGB panel directly. In ESP-IDF 6 the panel config uses
  `in_color_format`/`out_color_format`, not `bits_per_pixel`. If the screen is blank after flashing,
  press RESET.
- **Screen jitter:** see [Display jitter](#display-jitter-investigated-on-the-hardware) below. In
  short: the panel runs at 13 MHz, not 16 MHz, and nothing on screen may animate continuously.
- **Internal RAM budget:** the bounce buffers (2 × 32 KB) and LVGL's draw buffer (32 KB) are in
  internal RAM, and TLS needs about 60 KB of headroom on top. With a 40-line draw buffer, free heap fell
  to 17 KB and HTTPS failed. The log prints free heap once a minute; keep its minimum above ~40 KB.
- **Rebuilding the Arduino libraries** with custom ESP-IDF settings (pioarduino's `custom_sdkconfig`,
  e.g. 64-byte cache lines or 120 MHz PSRAM) failed here: the lib builder mangles paths when the
  PlatformIO core dir is inside the project (`core_dir = .pio-core`). It would need a core dir
  outside the project.

## Display jitter (investigated on the hardware)

Investigated on 2026-11-28 on the ESP32-S3-Touch-LCD-7, with the user watching the screen. Read this
before changing the display setup, the pixel clock, the buffers, or adding any animation.

**Symptom.** At Waveshare's settings (16 MHz pixel clock), the whole screen jittered or flickered for
a moment during each data refresh, often a single frame. It never happened between refreshes, and the
blinking clock colon (one small redraw a second) never caused it.

**Cause.** Memory bandwidth, not power. The 800×480 frame buffer (750 KB) lives in PSRAM. The RGB
driver copies it, through two bounce buffers in internal RAM, to the panel about 39 times a second at
16 MHz. During a refresh, PSRAM is also busy with Wi-Fi and lwIP buffers (the prebuilt Arduino
libraries set `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`), TLS, the response bodies and JSON parsing. When
a bounce buffer can't be refilled in time, the frame glitches. The libraries also set
`CONFIG_LCD_RGB_RESTART_IN_VSYNC`, so the driver recovers at the next frame: the glitch is brief and
never sticks.

**What was tried, in order, and what happened:**

| Change | Result |
|---|---|
| The title icon pulsing smoothly while loading (LVGL animation, ~30 redraws/s), as in MMM-WaStateFerry | Jitter during every refresh |
| Bounce buffers 10 → 20 lines, and the pulse stepped at 5 redraws/s | Still jittered |
| LVGL draw buffer 40 → 20 lines (needed after the bounce-buffer change, see below) | No visual change; fixed the memory problem |
| Pulse replaced by a static color change (icon yellow while loading, 2 redraws per refresh) | Still jittered, so the icon wasn't the cause |
| Test build cycling through settings each minute (16 MHz with Wi-Fi normal / power-save off / low TX power; 13 MHz; 11 MHz) | 16 MHz: jitter in all three Wi-Fi modes (rules out power dips from Wi-Fi bursts). 13 MHz: minor or none during refreshes, none otherwise. 11 MHz: no picture at all (the panel doesn't lock) |

**What the firmware uses now** (in `src/board/display.cpp` and `src/ui/ui.cpp`):
- Pixel clock **13 MHz** (31.5 frames/s, as logged). Don't go below about 12 MHz. 14 MHz wasn't tried
  and might be a middle ground.
- Bounce buffers of **20 lines** (2 × 32 KB, internal RAM).
- LVGL draw buffer of **20 lines** (32 KB, internal RAM), a single buffer; the flush copies into the
  PSRAM frame buffer with `esp_lcd_panel_draw_bitmap`.
- **No continuous animations.** The loading indicator is a color change. Small, infrequent redraws
  (the colon once a second) are fine.

**Internal RAM budget.** The first try at 20-line bounce buffers kept the 40-line draw buffer. Free
internal heap fell from 111 KB to 31 KB, with a minimum of 17 KB, and HTTPS then failed (mbedTLS
error -141 in `start_ssl_client`). With both buffers at 20 lines, free heap is about 108 KB, with a
minimum of about 60 KB during a TLS handshake. The board logs free heap, its minimum, and the frame
rate once a minute; keep the minimum above about 40 KB.

**Not tried yet: rebuilding the Arduino libraries with RGB-panel settings.** Espressif's RGB panel
example uses `CONFIG_SPIRAM_SPEED_120M` (with `CONFIG_IDF_EXPERIMENTAL_FEATURES`),
`CONFIG_SPIRAM_FETCH_INSTRUCTIONS`, `CONFIG_SPIRAM_RODATA`, `CONFIG_ESP32S3_DATA_CACHE_LINE_64B`
(64 KB data cache), and `CONFIG_LCD_RGB_ISR_IRAM_SAFE`. Turning off
`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` would also take Wi-Fi out of PSRAM, at a cost in internal RAM.
These can't be set in the prebuilt libraries. pioarduino can rebuild them with a `custom_sdkconfig`
list in `platformio.ini`, but here the build failed: with `core_dir = .pio-core` inside the project,
the lib builder looks for ESP-IDF sources at a mangled relative path
(`.dummy/.pio-core/packages/framework-espidf/...: not found`), even with `PLATFORMIO_CORE_DIR` set to
an absolute path. It would need the PlatformIO core dir outside the project (for example
`~/.platformio`), which the user must approve. It also downloads ESP-IDF (about 1 GB more) and makes
the first build take several minutes. With a file-based partition table required in that mode, copy
the Arduino core's `tools/partitions/app3M_fat9M_16MB.csv` into the project. Worth trying only if the
13 MHz setup isn't good enough.

**Testing it again.** Build with
`PLATFORMIO_BUILD_FLAGS="-D BOARD_REFRESH_OVERRIDE_MS=30000"` so a refresh happens every 30 seconds,
and have the user watch the screen. The pixel clock can be changed at runtime with
`esp_lcd_rgb_panel_set_pclk(panel, hz)`, which takes effect at the next frame; the test cycle used
that with an on-screen label naming each setting. (That test code isn't kept in `src/board/`.) Always
ask the user what they see: the jitter doesn't show up in any log.

## Roadmap

1. Core logic and unit tests (done)
2. Desktop simulator (done)
3. Sailing-list screen: clock and date, delay and space colors, dimmed departed rows, struck-through
   cancellations, icons (done)
4. Basemap (pre-rendered with MMM-WaStateFerry's renderer, stored in flash) and live markers (done)
5. Board target: display, Wi-Fi, SNTP and HTTPS, then flash to the device (working on the hardware;
   still to check: heap and PSRAM over a full day, including the overnight service-day change)
6. Double tap to refresh, with a 30-second cooldown (done)
7. Route lanes above and below the map (working on the hardware; the look and the memory use are to
   be revisited, see Backlog)

## Backlog

- **Internal memory with the route lanes (to address in a later session).** On 2026-12-10, on the
  board, the lowest free internal heap since start-up was 36.8 KB after the first refresh and fell to
  35.6 KB over the next few refreshes, below the ~40 KB margin TLS needs (see Gotchas). Free heap
  between refreshes was about 100 KB (CLAUDE.md's earlier figures: about 108 KB, minimum about 60 KB,
  measured on another unit before the lanes). No request failed. Not yet measured: the previous
  firmware on the same board, to see what the lanes add. Candidates: the LVGL objects the lanes
  rebuild every 15 s (LVGL allocates with `malloc`, so small objects go to internal RAM), the extra
  HTTPS request at the end of each refresh, and the state copies.
- **Route lanes' look (to revisit with the user):** spacing, font sizes and colors were ported from
  MMM-WaStateFerry with only the dock inset changed; the user will give feedback.

- **Display jitter during refreshes still happens at 13 MHz**, though not on every refresh (seen
  2026-11-28 while testing double tap to refresh). See [Display jitter](#display-jitter-investigated-on-the-hardware)
  for what was tried and the untried options (14 MHz, rebuilding the Arduino libraries).
- **Random MAC address, if a network stops letting the board rejoin** (not implemented). One of the
  networks the board is used on may drop or block devices that have been connected too long, and it
  recognizes them by MAC address. If the board has trouble connecting to a network it has joined
  before, the fix might be a random, locally administered MAC address, set with
  `esp_wifi_set_mac(WIFI_IF_STA, …)` after `WiFi.mode(WIFI_STA)` and before the first
  `wifiKeepConnected()`. There are two ways to do it:
  - **A new address on every restart.** The board looks like a new device each day after the 4:00 AM
    reboot. The router gets a new device entry and IP lease each time, and anything tied to the MAC
    address (a reserved IP, an allow-list) stops working. `CONFIG_HOSTNAME` is sent with every
    connection and still identifies the board, so leave it out of `config.local.h` if the point is to
    look like a new device.
  - **A fixed random address for each network**, as phones do. This hides the hardware address but
    doesn't help with a network that drops long-connected devices, because each network keeps seeing
    the same address.

  Before making this change, ask the user whether to keep `CONFIG_HOSTNAME`, and update the privacy
  notes in README.md.

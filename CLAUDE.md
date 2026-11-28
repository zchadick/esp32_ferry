# CLAUDE.md

Guidance for Claude Code when working in this repository.

## What this is

A standalone Washington State Ferries monitor for the Waveshare ESP32-S3-LCD-7. The ferry logic is
ported from the MagicMirror² module [MMM-WaStateFerry](https://github.com/zchadick/MMM-WaStateFerry),
and its behaviour should match that module unless a difference is listed below.

**Hardware:** ESP32-S3 (16 MB flash, 8 MB OPI PSRAM). 800×480 RGB parallel panel (ST7262). The
development board is the ESP32-S3-Touch-LCD-7: the same panel, module and CH422G, plus a GT911 touch
controller on I2C that isn't used, so the firmware also runs on the no-touch ESP32-S3-LCD-7. The
CH422G IO expander drives touch reset (EXIO1), the backlight (EXIO2, on/off only), LCD reset (EXIO3)
and SD chip select (EXIO4).

**Scope.** Keep it extremely simple:
- One route (default Seattle 7 → Bainbridge Island 3) and one precomputed basemap for that area.
- Settings are compile-time only (`include/config.local.h`); reflashing to change them is fine.
- No touch features, setup portal, GPIO LEDs or buttons, database logging, multi-route support or
  screen-fade/animation settings.

## Layout

| Path | What |
|---|---|
| `lib/ferry_core/` | Ferry logic, plain C++17 with no hardware code. Unit-tested on the host. |
| `lib/sim_support/` | Simulator replay logic (recording names, picking a recording by time). Unit-tested. |
| `src/ui/` | The LVGL screen, shared by the board and the simulator. `ui.cpp` has the clock and list; `map_layer.cpp` has the map and markers. `src/ui/fonts/` and `src/ui/map/` are generated (see below). |
| `tools/fonts/` | `build.mjs` turns Roboto, Roboto Condensed and Font Awesome glyphs into LVGL fonts (`npm install && npm run build`). |
| `tools/basemap/` | `build.mjs` pre-renders the map with MMM-WaStateFerry's renderer (pinned commit, fetched into `.cache/`) into `src/ui/map/basemap.{c,h}`. The area and style are in `map.json`. |
| `src/sim/` | Desktop simulator: headless LVGL display → PNG, curl HTTP, `main`. |
| `include/` | `config.example.h` (committed), `config.local.h` (git-ignored), `lv_conf.h`, `app_settings.h`, `wsdot_root_ca.h`. |
| `test/` | Unity tests (`test_*/test_main.cpp`) and shared `fixtures.h`. |
| `sim/recordings/` | Recorded WSDOT API responses for replay. |

### ferry_core modules

- `pacific_time`: Seattle time from UTC ms, with US daylight-time rules built in (independent of
  the device's time zone).
- `wsdot_date`: parses `/Date(ms-0700)/` strings and timetable times of day.
- `feeds`: parses the WSF JSON responses (ArduinoJson with filters to keep memory low).
- `delays`: per-vessel delay tracker, cleared on a new service day and after the last sailing.
- `timetable`: the season's timetable. A sailing missing from today's schedule counts as cancelled.
- `sailings`: `buildSailings`, which turns the feeds into screen rows.
- `presentation`: `presentRow` (text, tone, italic, departed or cancelled for each column), with
  `delayTone` and `spaceTone`. All the display rules live here, so they're unit-tested. `src/ui`
  only maps tones to colours and lays things out.
- `map_markers`: `buildMapMarkers` (vessel state, label, heading; terminal kind), `ReferenceData`, and
  `MapView`, the basemap's projection. The projection constants come from the generated
  `src/ui/map/basemap.h`.
- `ferry_service`: one refresh cycle plus `nextRefreshAt()` (regular interval, and one minute before
  each upcoming scheduled or estimated departure). It also loads the reference data (vessel
  abbreviations and terminal locations) once a day, retrying an hour after a failure, and fills
  `FerryState::map`.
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

**Board connection:** use the board's **UART** USB-C port (a CH343 USB-serial chip), with the
UART1/UART2 switch next to it in **UART1**. In UART2 the port shows up but the chip never answers.
The native USB port doesn't enumerate. Flashing resets the board automatically; if it can't connect,
hold BOOT, press RESET, then release BOOT. esptool lives in `.venv/` too:
`.venv/bin/pip install --only-binary=cryptography esptool` (there's no prebuilt `cryptography` for
every Python and macOS combination, and building it from source needs Rust and OpenSSL).

Simulator frames go to `sim_out/` (git-ignored): `latest.png`, `frames/<Seattle time>.png`, and
`index.html`, a viewer that reloads the latest frame. To check a layout, run the simulator and read
the PNG. The chat panel can't show embedded local images, so link the file for the user instead.

## Conventions

- **Times** are UTC milliseconds (`int64_t`) everywhere. Convert to Seattle time only for display,
  with `formatSeattleTime` and the other `pacific_time` helpers.
- **Tests** are written alongside each behaviour change. When porting from MMM-WaStateFerry, port
  its JS test cases case by case.
- **No exceptions** in `ferry_core`. Parsers and loaders return `bool` with an error string.
- **Screen layout** constants (columns, rows, colours) live at the top of `src/ui/ui.cpp`. After a
  layout change, check it by replaying `sim/recordings/scenario-colors`, which covers every display
  state.
- **Marker drawing:** after any change, also replay `sim/recordings/scenario-headings` (one boat per
  heading, 0–359°), and make sure it finishes and the arrows look right.
- **Fonts** are generated: change `tools/fonts/build.mjs`, never the `.c` files. The script passes only
  relative paths to `lv_font_conv`, because the tool copies its command line into each generated
  file.
- **Recordings and logs** must never contain the API key. URLs carry it, so log endpoint names, not
  URLs.

## Things that differ from MMM-WaStateFerry

- The sailing memory is keyed by scheduled time only, because there's one route.
- Requests run one after another, not in parallel.
- There are no buttons, so there's no manual refresh or cooldown. There's no DB logging or
  multi-page handling.
- In place of the STATUS and REFRESH LEDs, the screen shows status: the title's ferry icon pulses
  while loading (`ui::setLoading`), and the footer reports a failed update. On the board, the
  refresh must run outside the LVGL loop (for example, in its own FreeRTOS task) for the pulse to
  animate.
- The current Seattle time and date are shown at the top right (`ui::tick`).
- The bottom fade (`fade`, `fadePoint`) and `animationSpeed` were dropped.
- The map has a single precomputed area with no map settings at runtime. Marker colours and sizes are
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
- **Board (from the Waveshare wiki):** use the Arduino-ESP32 3.x core, ESP32_Display_Panel and LVGL
  8.4, with PSRAM set to OPI and flash to 16 MB. If the screen is blank after flashing, press RESET.

## Roadmap

1. Core logic and unit tests (done)
2. Desktop simulator (done)
3. Sailing-list screen: clock and date, delay and space colours, dimmed departed rows, struck-through
   cancellations, icons (done)
4. Basemap (pre-rendered with MMM-WaStateFerry's renderer, stored in flash) and live markers (done)
5. Board target: display, Wi-Fi, SNTP and HTTPS, then flash to the device

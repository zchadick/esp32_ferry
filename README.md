# esp32_ferry

A standalone Washington State Ferries monitor for the Waveshare ESP32-S3 7-inch display
(**ESP32-S3-Touch-LCD-7**, 800×480; the touchscreen version is required). It shows the live state of one route: upcoming and recently departed
sailings, estimated departure times worked out from live vessel positions, drive-up spaces,
cancellations, a map with the live positions of the boats, and two route lanes that show where the
boats on your route are between the terminals.

The ferry logic is ported from the MagicMirror² module
[MMM-WaStateFerry](https://github.com/zchadick/MMM-WaStateFerry), without its GPIO LEDs and
database logging. Its refresh buttons are replaced by a double tap on the touchscreen.

> **About this project:** because it's a port of an existing module, it is mostly a product of
> [Claude](https://claude.com/claude-code), Anthropic's AI assistant. Working from
> MMM-WaStateFerry and under the author's direction, Claude wrote most of the code, tests, tools,
> and documentation here.

**Status:** working on the hardware. The firmware has been built, flashed and run on a Waveshare
ESP32-S3-Touch-LCD-7: it connects to Wi-Fi, sets its clock over the internet, fetches the live WSF
data over HTTPS and shows the full screen (sailings, clock and map). Still to do: a full day's run
to check memory use and the overnight service-day change. The route lanes are new: they work on the
board, but use more memory than they should (see Notes), and their look will still change.

![The screen, drawn by the desktop simulator from a recorded test scenario](screenshot.png)

*The screen as drawn by the desktop simulator from the recorded test scenario `scenario-colors`,
which shows every color the sailing rows use: the next boat out not yet at Seattle (dimmed) on the
outbound lane, and a boat just leaving Bainbridge Island on the inbound lane.*

## The screen

The 800×480 screen has the route lanes and the map on the left, starting about level with the route's
name, with the inbound lane's name on the same line as the footer. On the right are the current Seattle time and date (the
colon blinks once a second), the route, the sailings, and when the data was last updated. Up to 8
rows fit: by default 7 upcoming sailings plus the most recent departure. Each sailing row shows:

| Column | Shows |
|---|---|
| 1 | Scheduled departure time |
| 2 | Estimated departure (*italic*, with `Est:` when late), or `Dep:` and the actual departure time for a sailing that has left |
| 3 | Car icon and drive-up spaces left (*italic* while live), or the last count seen for a departed sailing |
| 4 | Vessel, as WSF's three-letter abbreviation (e.g. WEN for Wenatchee) |

- **Delay colors** (estimated time): 5–30 min late yellow, 31–60 red, over 60 purple.
- **Space colors:** 50% or less left yellow, 10% or less red, full purple.
- **Departed** sailings are dimmed. Every sailing that left in the last 30 minutes is shown, or
  else the single most recent one.
- **Canceled** sailings are struck through, including sailings WSF quietly removed from the day's
  schedule (found by comparing against the season's timetable).
- **Fade:** rows 7 and 8, the bottom of the list, are shown at 60% and 35% brightness, a stepped
  version of MMM-WaStateFerry's fade. It goes by screen position, so a list of 6 rows or fewer
  doesn't fade.
- The ferry icon in the title turns **yellow** while new data loads (for at least 2 seconds). If an
  update fails, the last good data stays on screen and the footer says "(latest update failed)".
- **Double tap** anywhere on the screen to refresh right away. Double taps within 30 seconds of the
  last double-tap refresh are ignored (`CONFIG_TOUCH_REFRESH_COOLDOWN_MS`), and so is one during a
  refresh. Regular refreshes don't count toward the 30 seconds.
- **Screen off at night:** from midnight to 6:00 AM Seattle time the backlight is off and the screen
  is black (`CONFIG_SCREEN_OFF_*` / `CONFIG_SCREEN_ON_*` in `config.local.h`; set both to the same
  time to keep it on). The data keeps refreshing. A double tap wakes the screen and refreshes; it
  then stays on until the next midnight.
- **Color flash:** a minute before the daily reboot the whole screen shows red, green, blue, white
  and black for 3 seconds each, so the LCD doesn't hold the same picture for months. At 4:00 AM the
  screen is dark, so this happens behind the dark backlight.

### Logo (optional)

A logo, for example a business's, can go at the top left, above the map. Put a PNG in the project
folder, named `*.local.png` (for example `logo.local.png`) so git ignores it, and set
`CONFIG_LOGO_FILE` in `config.local.h` to its path:

```c
#define CONFIG_LOGO_FILE "logo.local.png"
```

Before each build of the board or the simulator, `tools/logo/logo.py` converts it into
`src/ui/logo_image.local.c` (also ignored by git), so the logo never ends up in the repo. It trims
fully transparent borders, then scales the logo down to fit 316×70 px (never up), keeping its
proportions. A logo with a transparent background, in a light color, looks best on the black
screen. Interlaced PNGs aren't supported. Without the setting there's no logo. Changing the logo
needs a rebuild and reflash, like any setting.

### Map

The map of the route's area (land, water, depth bands, contours and coastline from NOAA charts)
is drawn once on a computer and stored in flash. Live markers are drawn on top of it, as in
MMM-WaStateFerry:

- **Ferries** in service: an arrow pointing the way the boat is heading, or an anchor when docked,
  with the vessel's abbreviation below. Boats on your route are colored by where they're heading
  (blue: to the departing terminal; sand: to the arriving terminal). Docked route boats are dark.
  Other boats are drawn faintly.
- **Terminals:** a square with the terminal's name above. Labels can overlap at busy terminals.

Vessel abbreviations and terminal positions are loaded with the first refresh, then once a day. A
failed load keeps the previous data and is retried an hour later.

### Route lanes

Above and below the map, two straight lines show where the boats on your route are between its
terminals, as in MMM-WaStateFerry (its "Route lanes"):

- **Outbound** (above the map): your departing terminal on the left, your arriving terminal on the
  right. It shows every boat crossing that way, plus the next boat to leave your departing terminal:
  docked there, or dimmed if it hasn't got there yet.
- **Inbound** (below the map): boats coming from your arriving terminal whose next sailing goes back
  out from your departing terminal ("the boat I might leave on: when will it get here?"). Your
  departing terminal is on the left here too.
- **Only boats on your route** show: docked at one of its two terminals, or crossing between them.
  (MMM-WaStateFerry also shows boats coming from other terminals, which matters on triangle routes.)
- **Boats:** an arrow while crossing, a light anchor at a dock, without names (the map labels the
  boats). A boat waiting to leave has a small triangle beside it pointing the way it will go. A boat
  that has just arrived stays at the end of its lane for 5 minutes, and at the same time shows as
  the next boat on the other lane.
- **The line** fills in, in the lane's color, up to the boat furthest along.
- **Times** for the boat furthest along: under its origin the departure, under the other end the
  arrival. An actual time is upright; an estimate is italic and gray, with a `*` (*11:29 AM\**).
  Before a boat leaves, its
  estimated arrival is its estimated departure plus the route's typical crossing time.
- **Terminals** show WSF's abbreviations (e.g. `BBI` Bainbridge Island), except `SEA` for Seattle
  (WSF's `P52`, for Pier 52).
- **Between refreshes**, crossing boats move along every 15 seconds, based on how far along they
  were and how long the crossing is expected to take. They can jump (even backwards) when the next
  refresh disagrees.
- If a refresh fails, the lanes show the terminals with `N/A` for the times.

Boats are placed by snapping their reported position to the route's typical track (built from
logged vessel positions by MMM-WaStateFerry, `map_data/route_tracks`), so a boat off the usual path
can show in the wrong spot. A boat's actual arrival time is when the monitor first sees it docked,
so it can be up to one refresh late.

**Extra data:** each refresh also fetches today's schedule for the other direction of your route
(one more request). After a direction's last sailing of the day, tomorrow's schedule for it is
fetched once, so the next boat still shows overnight.

## Setup

1. Install [PlatformIO Core](https://platformio.org/install/cli). To keep it inside the project:

   ```bash
   python3 -m venv .venv
   .venv/bin/pip install platformio==6.2.0
   .venv/bin/pip install --only-binary=cryptography esptool==5.7.0   # optional
   ```

   PlatformIO's toolchains and libraries download into `.pio-core/` in the project (see
   `platformio.ini`), not `~/.platformio`. esptool is only needed for checking the board connection
   by hand. `--only-binary=cryptography` stops pip trying to build `cryptography` from source, which
   needs Rust and OpenSSL. On Windows, use `.venv\Scripts\` in place of `.venv/bin/`.

   If PlatformIO is already installed (`pio --version` works), you can use that `pio` instead. The
   board's toolchain still downloads into `.pio-core/`. The unit tests also need a C/C++ compiler
   for your computer (Xcode Command Line Tools on macOS, gcc on Linux, MinGW-w64 on Windows);
   building and flashing the board doesn't. On Windows, clone the repo to a short path (such as
   `C:\esp32_ferry`) to stay clear of the path-length limit. The bare minimum to build and flash is
   listed in [CLAUDE.md](CLAUDE.md#the-minimum-to-build-and-flash).

2. Copy `include/config.example.h` to `include/config.local.h` and fill in your Wi-Fi details,
   [WSDOT Traveler Information API](https://wsdot.wa.gov/traffic/api/) access code, and route.
   Git ignores `config.local.h`. Wi-Fi networks must be 2.4 GHz. `CONFIG_WIFI_NETWORKS` is a list
   of `{"name", "password"}` pairs: one network, or several for a board that moves between places
   (`""` as the password for an open network). Never commit this file, and
   don't share built firmware (`.bin`) files either: they contain these values.

## Tests

The ferry logic is plain C++ with no hardware code, so its tests run on your computer (this needs a
C/C++ compiler for your computer; see Setup):

```bash
.venv/bin/pio test -e native
```

## The board

This section is the short version. [CLAUDE.md](CLAUDE.md#building-and-flashing-the-board) has the
full step-by-step procedure, troubleshooting, and notes for Linux and Windows.

**Tested:** the firmware in this repo was built with the pinned versions below and run on a Waveshare
ESP32-S3-Touch-LCD-7 (ESP32-S3 rev 0.2, 16 MB flash, 8 MB PSRAM), flashed from macOS. Linux and
Windows haven't been tried yet.

**The touchscreen version is required.** Double tap is the only way to refresh by hand, so the
no-touch ESP32-S3-LCD-7 isn't supported. (The firmware would still start on it, but without manual
refresh.)

**What the firmware does:** on power-up it shows "Connecting to Wi-Fi…", then "Waiting for time…"
while it sets its clock over the internet (SNTP), then loads the ferry data. It refreshes every 5
minutes and a minute before each departure, as on the MagicMirror, and right away on a double tap
(at most once every 30 seconds). It restarts itself once a day at
4:00 AM Seattle time (`CONFIG_DAILY_REBOOT_HOUR` / `_MINUTE` in `config.local.h`). If the screen is
off for the night at that point, it stays off through the reboot, and a screen you woke stays on. (A
power cut or the RESET button during the night instead shows the start-up screen until the clock is
set, then turns the screen off.) To connect, it scans and joins
the strongest of your saved networks in range, trying the next if that fails. If it can't join any,
the screen says why under "Connecting to Wi-Fi…" and it keeps trying every few seconds:

- **No saved network in range:** it lists your saved networks, then the networks it does see, in
  quotes, strongest first. The board's Wi-Fi is 2.4 GHz only, so a network missing from that list is
  5 GHz-only, hidden, or out of reach, and one listed with a different spelling needs its name
  corrected in `config.local.h`. The serial log lists them all with their signal strength.
- **A saved network is in range but won't let the board join:** it names each such network (up to
  three) and says what went wrong: the password was rejected, the network refused the connection,
  or it didn't answer within 10 seconds.
- **Joined, but no internet:** guest networks often have a sign-in or welcome page, which the board
  can't open. It can't see the page itself, so it goes by the symptoms: if the clock still isn't set
  30 seconds after joining, or the first ferry data request gets no response at all, the screen
  names the network and says it probably needs a sign-in. The network's owner may be able to let
  the board in by its MAC address.

While there's a Wi-Fi problem (including the no-internet case before the first data), the board's
Wi-Fi MAC address is shown at the bottom right of the screen. If Wi-Fi drops, it scans again and
reconnects by itself (to any saved network), and keeps showing the last data in the meantime.

### What the build downloads

Nothing here is committed to the repo. PlatformIO downloads it into `.pio-core/` on the first build
(`.venv/bin/pio pkg install -e esp32s3` does it ahead of time; allow a few minutes and 1–2 GB).
Versions are pinned in `platformio.ini`:

- **ESP32 platform:** [pioarduino](https://github.com/pioarduino/platform-espressif32) release
  **61.04.00**, from
  <https://github.com/pioarduino/platform-espressif32/releases/download/61.04.00/platform-espressif32.zip>.
  The official `platformio/espressif32` platform still ships Arduino-ESP32 2.x.
- **Arduino-ESP32 core 4.0.0** (on ESP-IDF 6), from Espressif's
  [arduino-esp32 4.0.0 release](https://github.com/espressif/arduino-esp32/releases/tag/4.0.0).
- **GCC 15.2.0** for Xtensa and **esptool 5.6.0** for uploading, both from pioarduino's registry.
- **ArduinoJson 7** from the PlatformIO registry.

No Waveshare software is used. The display runs on ESP-IDF's own `esp_lcd` driver, with pins and
timings taken from Waveshare's board definition.

### Hardware setup (once)

1. **Unplug the board.** On the back, find the small slide switch labeled **UART1 / UART2** and set
   it to **UART1**. In UART2 the computer sees a serial port but the chip never answers ("No serial
   data received"). Leave the other switches and jumpers as they came.
2. Use a USB-C cable that **carries data**. Charge-only cables power the board but the computer sees
   no port.
3. Plug it into the USB-C port labeled **UART** (a CH343 USB-serial chip), not the one labeled
   **USB**. This one cable powers the board, flashes it, and carries its log.
4. Find the port: on macOS `ls /dev/cu.usb*` (`/dev/cu.usbmodem…`), on Linux `ls /dev/ttyACM*`, on
   Windows a COM port in Device Manager (install WCH's
   [CH343 driver](https://www.wch-ic.com/downloads/CH343SER_EXE.html) if none appears).
5. Optional check: `.venv/bin/esptool --port <port> flash-id` should report an ESP32-S3 with 16 MB
   flash and 8 MB PSRAM.

### Flash, watch and update

```bash
.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>   # build and flash
.venv/bin/pio device monitor -e esp32s3 --port <port>         # watch the log (Ctrl+C to quit)
```

Flashing needs no buttons. If it can't connect, hold **BOOT**, press and release **RESET**, release
**BOOT**, and try again. If the screen is blank afterwards, press **RESET**. The first flash replaces
Waveshare's factory demo (which can be restored from Waveshare's wiki).

The log shows each start-up step, each refresh ("refresh took 3 s, 8 rows"), and once a minute the
free memory and the screen's frame rate. Include it when asking for help.

To update later, after pulling new code or changing `include/config.local.h`: run the tests, connect
the board as above, and run the upload command again. Settings are compiled in, so any change needs a
reflash, even on a board flashed recently: the settings are part of the one firmware program. After
a settings-only change, the tests can be skipped.

## Desktop simulator

The simulator runs the same screen and ferry logic as the board, but on macOS. Each screen it draws
is saved as an 800×480 PNG. It uses curl and zlib from macOS, so it needs nothing extra installed.

```bash
.venv/bin/pio run -e sim                     # build
.pio/build/sim/program --once                # live data: one refresh, save the frame, exit
.pio/build/sim/program                       # live data, refreshing like the board (Ctrl-C to stop)
```

To watch it, open `sim_out/index.html` in a browser. The page reloads `sim_out/latest.png` every
2 seconds. Every frame is also kept in `sim_out/frames/`, named by its Seattle time.

### Recording and replay

Use `--record DIR` with a live run to save every API response. `--replay DIR` plays the responses
back with a simulated clock, which runs much faster than real time. That lets you reproduce a
situation whenever you like, including one you've made by editing the recorded JSON (for example,
a late boat or a canceled sailing).

```bash
.pio/build/sim/program --record sim/recordings/my-run          # live, saving responses
.pio/build/sim/program --replay sim/recordings/sample           # replay the included sample
.pio/build/sim/program --replay sim/recordings/sample --minutes 60   # ...and an hour past it
```

Recordings are named `<UTC ms>-<endpoint>-<HTTP status>.json`. A schedule for one direction adds
its terminals to the endpoint, because the route lanes ask for both directions:
`scheduletoday_7_3`, `schedule_3_7`. They hold only the API responses, never the URL or your access
code. During replay, each request gets the latest recording of its endpoint made at or before the
simulated time. The included recordings were made before the route lanes, so they have no schedule
for the other direction: their inbound lane can't place boats, and the log warns about it.

Included recordings:
- `sim/recordings/sample`: a single real refresh of the Seattle → Bainbridge Island route.
- `sim/recordings/scenario-colors`: the same refresh, edited to show every display state:
  - two late boats (red and yellow estimates)
  - nearly-full, full and half-full sailings (red, purple and yellow space counts)
  - a canceled sailing

  Replay it with `--minutes 20` to also see sailings depart.
- `sim/recordings/scenario-headings`: 360 boats on the map, one for every heading from 0° to 359°.
  It's a regression check for the arrow drawing (see Notes).

`--out DIR` changes where frames are written (default `sim_out/`).

## Fonts

The screen's fonts are generated into `src/ui/fonts/` from Roboto, Roboto Condensed and Font Awesome
Free icons. The generated files are committed, so you only need to rebuild them after changing
sizes or glyphs in `tools/fonts/build.mjs`:

```bash
cd tools/fonts
npm install
npm run build
```

## Map (basemap)

The basemap is generated into `src/ui/map/` by `tools/basemap/build.mjs`. The script fetches
MMM-WaStateFerry at a fixed commit and uses its own renderer and NOAA-derived map data. It then
converts the result into a 340×287 image in the panel's color format, with the edges faded to
black: the 340×391 map column, less 52 px at the top and bottom for the route lanes (MMM-WaStateFerry
trims the map the same way). The column starts 83 px down the screen (`MAP_COLUMN_Y` in
`src/ui/ui.cpp`), about level with the route's name. It also copies the route tracks the lanes use (both directions of the
route, listed in `map.json`) into `lib/ferry_core/src/route_tracks_data.cpp`. The generated files
are committed. To change the area or the colors, edit
`tools/basemap/map.json` and run:

```bash
cd tools/basemap
npm install
npm run build
```

The area uses the longitudes of MMM-WaStateFerry's README example (−122.6143 to −122.29558).
Its latitudes are extended around the same center to fill the map column; with the lanes taking
the top and bottom, the map shows latitudes of about 47.74 to 47.56, with all of Bainbridge Island.

## Notes

- **Privacy:** the board runs no analytics, telemetry or cloud services. All it sends over the
  network is what Wi-Fi needs (scanning, joining, DHCP, DNS through your router), a time sync (SNTP:
  `pool.ntp.org`, `time.google.com`, `time.nist.gov`), and its HTTPS requests to WSDOT's API.
  Bluetooth stays off. The log goes only to the USB cable. To give the board a recognizable name
  in your router's device list, set `CONFIG_HOSTNAME` in `config.local.h`. While there's a Wi-Fi
  problem, anyone looking at the screen can read the names of your saved networks, the networks
  nearby and the board's MAC address. Passwords are never shown.

- **WSDOT's TLS certificate** chains to *DigiCert TLS RSA4096 Root G5*, which some certificate
  stores (including macOS's curl here) don't have yet. The root is kept in
  `include/wsdot_root_ca.h`. The simulator and the board both trust only that root.
- **All times are Seattle time.** The US daylight-time rules are built in, so the device's own time
  zone doesn't matter.
- **The screen runs at a 13 MHz pixel clock** (about 32 frames a second), not Waveshare's 16 MHz.
  The frame buffer lives in PSRAM, and during a refresh Wi-Fi, TLS and JSON parsing compete with the
  display for it. At 16 MHz the screen visibly jittered during refreshes; at 13 MHz it's better,
  but a brief jitter still happens during some refreshes (a known issue). Below about 12 MHz the
  panel shows no picture.
- **Memory (known issue):** with the route lanes, the lowest free internal memory seen on the board
  is about 36 KB, below the 40 KB kept as a safety margin for HTTPS. Requests haven't failed, but
  this still has to be fixed.
- **Vessel arrows are drawn as two triangles.** LVGL 8 can loop forever drawing a concave polygon
  at some angles, and the notched arrow is concave.

## Disclaimer

Not affiliated with or endorsed by the Washington State Department of Transportation, Washington
State Ferries, or NOAA. Sailing data comes from the public WSDOT Traveler Information API. The map
is derived from NOAA Electronic Navigational Charts (see MMM-WaStateFerry's
[`map_data/README.md`](https://github.com/zchadick/MMM-WaStateFerry/blob/main/map_data/README.md)).
**It is not an official NOAA chart and is not for navigation.**

## License

[MIT](LICENSE)

The generated fonts are derived from [Roboto and Roboto Condensed](https://fonts.google.com/specimen/Roboto)
(SIL Open Font License 1.1) and [Font Awesome Free 6.7.2](https://fontawesome.com/license/free) icons
(SIL Open Font License 1.1).

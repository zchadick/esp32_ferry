# esp32_ferry

A standalone Washington State Ferries monitor for the Waveshare ESP32-S3 7-inch display
(ESP32-S3-LCD-7, 800×480). It shows the live state of one route: upcoming and recently departed
sailings, estimated departure times worked out from live vessel positions, drive-up spaces,
cancellations, and a map with the live positions of the boats.

The ferry logic is ported from the MagicMirror² module
[MMM-WaStateFerry](https://github.com/zchadick/MMM-WaStateFerry), without its GPIO and database
features.

> **About this project:** because it's a port of an existing module, it is mostly a product of
> [Claude](https://claude.com/claude-code), Anthropic's AI assistant. Working from
> MMM-WaStateFerry and under the author's direction, Claude wrote most of the code, tests, tools,
> and documentation here.

**Status:** work in progress. The ferry logic, unit tests, desktop simulator, sailing list and map
work. The board firmware is still to come.

## The screen

The 800×480 screen has the map on the left. On the right are the current Seattle time and date, the
route, the sailings, and when the data was last updated. Each sailing row shows:

| Column | Shows |
|---|---|
| 1 | Scheduled departure time |
| 2 | Estimated departure (*italic*, with `Est:` when late), or `Dep:` and the actual departure time for a sailing that has left |
| 3 | Car icon and drive-up spaces left (*italic* while live), or the last count seen for a departed sailing |
| 4 | Vessel |

- **Delay colours** (estimated time): 5–30 min late yellow, 31–60 red, over 60 purple.
- **Space colours:** 50% or less left yellow, 10% or less red, full purple.
- **Departed** sailings are dimmed. Every sailing that left in the last 30 minutes is shown, or
  else the single most recent one.
- **Cancelled** sailings are struck through, including sailings WSF quietly removed from the day's
  schedule (found by comparing against the season's timetable).
- The ferry icon in the title pulses while new data loads. If an update fails, the last good data
  stays on screen and the footer says "(latest update failed)".

### Map

The map of the route's area (land, water, depth bands, contours and coastline from NOAA charts)
is drawn once on a computer and stored in flash. Live markers are drawn on top of it, as in
MMM-WaStateFerry:

- **Ferries** in service: an arrow pointing the way the boat is heading, or an anchor when docked,
  with the vessel's abbreviation below. Boats on your route are coloured by where they're heading
  (blue: to the departing terminal; sand: to the arriving terminal). Docked route boats are dark.
  Other boats are drawn faintly.
- **Terminals:** a square with the terminal's name above. Labels can overlap at busy terminals.

Vessel abbreviations and terminal positions are loaded with the first refresh, then once a day. A
failed load keeps the previous data and is retried an hour later.

## Setup

1. Install [PlatformIO Core](https://platformio.org/install/cli). To keep it inside the project:

   ```bash
   python3 -m venv .venv
   .venv/bin/pip install platformio
   ```

   PlatformIO's toolchains and libraries download into `.pio-core/` in the project (see
   `platformio.ini`), not `~/.platformio`.

2. Copy `include/config.example.h` to `include/config.local.h` and fill in your Wi-Fi details,
   [WSDOT Traveler Information API](https://wsdot.wa.gov/traffic/api/) access code, and route.
   Git ignores `config.local.h`.

## Tests

The ferry logic is plain C++ with no hardware code, so its tests run on your computer:

```bash
.venv/bin/pio test -e native
```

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
a late boat or a cancelled sailing).

```bash
.pio/build/sim/program --record sim/recordings/my-run          # live, saving responses
.pio/build/sim/program --replay sim/recordings/sample           # replay the included sample
.pio/build/sim/program --replay sim/recordings/sample --minutes 60   # ...and an hour past it
```

Recordings are named `<UTC ms>-<endpoint>-<HTTP status>.json`. They hold only the API responses,
never the URL or your access code. During replay, each request gets the latest recording of its
endpoint made at or before the simulated time.

Included recordings:
- `sim/recordings/sample`: a single real refresh of the Seattle → Bainbridge Island route.
- `sim/recordings/scenario-colors`: the same refresh, edited to show every display state:
  - two late boats (red and yellow estimates)
  - nearly-full, full and half-full sailings (red, purple and yellow space counts)
  - a cancelled sailing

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
converts the result into a 340×480 image in the panel's colour format, with the edges faded to
black. The generated files are committed. To change the area or the colours, edit
`tools/basemap/map.json` and run:

```bash
cd tools/basemap
npm install
npm run build
```

The area uses the longitudes of MMM-WaStateFerry's README example (−122.6143 to −122.29558).
Its latitudes are extended around the same centre to fill the screen's taller map area (about
47.80 to 47.50, from Kingston to Vashon).

## Notes

- **WSDOT's TLS certificate** chains to *DigiCert TLS RSA4096 Root G5*, which some certificate
  stores (including macOS's curl here) don't have yet. The root is kept in
  `include/wsdot_root_ca.h`. The simulator uses it, and the board will too.
- **All times are Seattle time.** The US daylight-time rules are built in, so the device's own time
  zone doesn't matter.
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

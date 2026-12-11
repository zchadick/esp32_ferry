// Settings for the ferry monitor. Copy this file to config.local.h (which git ignores)
// and fill in your own values. Changing a setting means rebuilding and reflashing.
#pragma once

// ---- Wi-Fi ----
// The 2.4 GHz networks the board may join, as {"name", "password"} pairs: one, or several for a
// board that moves between places. At start-up and after a drop, the board scans and joins the
// strongest of these in range, trying the next if that fails. Use "" as the password for an open
// network. Delete the lines you don't need, and keep the backslash at the end of each line.
#define CONFIG_WIFI_NETWORKS { \
    {"your-wifi-name",        "your-wifi-password"}, \
    {"your-second-wifi-name", "your-second-wifi-password"}, \
}

// ---- WSDOT Traveler Information API ----
// Required. Request a free access code at https://wsdot.wa.gov/traffic/api/
#define CONFIG_WSDOT_API_KEY "YOUR-WSDOT-ACCESS-CODE"

// ---- Route ----
// Terminal IDs (from WSF's terminalbasics API):
//   1 Anacortes   3 Bainbridge Island   4 Bremerton   5 Clinton   7 Seattle   8 Edmonds
//   9 Fauntleroy  10 Friday Harbor  11 Coupeville  12 Kingston  13 Lopez Island  14 Mukilteo
//   15 Orcas Island  16 Point Defiance  17 Port Townsend  18 Shaw Island  19 Sidney B.C.
//   20 Southworth  21 Tahlequah  22 Vashon Island
// The map is drawn for one area only, so changing the route may also need a new basemap.
#define CONFIG_DEPARTING_TERMINAL_ID 7  // Seattle
#define CONFIG_ARRIVING_TERMINAL_ID  3  // Bainbridge Island

// ---- Display ----
// Number of upcoming sailings to show (recently departed sailings are shown in addition)
#define CONFIG_MAX_SAILINGS 7
// Time between data refreshes, in milliseconds
#define CONFIG_UPDATE_INTERVAL_MS (5 * 60 * 1000)

// ---- Daily reboot ----
// The board restarts once a day at this Seattle time (24-hour clock), as a clean slate.
// The default is 4:00 AM.
#define CONFIG_DAILY_REBOOT_HOUR   4
#define CONFIG_DAILY_REBOOT_MINUTE 0

// ---- Screen off at night ----
// The backlight is off from OFF to ON, Seattle time (24-hour clock), with the screen black behind
// it. A double tap wakes it (and refreshes) until the next OFF time. Set both times the same to
// keep the screen on all the time. The default is midnight to 6:00 AM.
#define CONFIG_SCREEN_OFF_HOUR   0
#define CONFIG_SCREEN_OFF_MINUTE 0
#define CONFIG_SCREEN_ON_HOUR    6
#define CONFIG_SCREEN_ON_MINUTE  0

// ---- Touchscreen (ESP32-S3-Touch-LCD-7 only) ----
// A double tap refreshes the data. Double taps within this time (milliseconds) of the last
// double-tap refresh are ignored; regular refreshes don't count toward it.
#define CONFIG_TOUCH_REFRESH_COOLDOWN_MS (30 * 1000)

// ---- Logo ----
// Optional: a PNG shown at the top left, above the map (for example a business's logo). The path is
// relative to the project folder; name it *.local.png (for example logo.local.png) so git ignores
// it. It is scaled down to fit 316x70 px (never up), with transparent borders trimmed; a logo with
// a transparent background looks best on the black screen. Changing it needs a rebuild.
// #define CONFIG_LOGO_FILE "logo.local.png"

// ---- Network name ----
// Optional: the name the board gives your router (shown in its device list). Letters, digits and
// hyphens only. Left out, the board uses Arduino's default (esp32s3-<part of the MAC address>).
// #define CONFIG_HOSTNAME "your-device-name"

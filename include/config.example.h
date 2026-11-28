// Settings for the ferry monitor. Copy this file to config.local.h (which git ignores)
// and fill in your own values. Changing a setting means rebuilding and reflashing.
#pragma once

// ---- Wi-Fi ----
#define CONFIG_WIFI_SSID     "your-wifi-name"
#define CONFIG_WIFI_PASSWORD "your-wifi-password"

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

// The settings from config.local.h (or the example's placeholders if it doesn't exist yet)
#pragma once

#if __has_include("config.local.h")
#include "config.local.h"
#else
#warning "include/config.local.h not found: using the placeholder values in config.example.h"
#include "config.example.h"
#endif

#include "ferry_service.h"

// Settings added after a config.local.h may have been made: defaults, so older files still build
#ifndef CONFIG_DAILY_REBOOT_HOUR
#define CONFIG_DAILY_REBOOT_HOUR 4
#endif
#ifndef CONFIG_DAILY_REBOOT_MINUTE
#define CONFIG_DAILY_REBOOT_MINUTE 0
#endif
#ifndef CONFIG_TOUCH_REFRESH_COOLDOWN_MS
#define CONFIG_TOUCH_REFRESH_COOLDOWN_MS (30 * 1000)
#endif

inline ferry::Settings appSettings() {
  ferry::Settings s;
  s.apiKey = CONFIG_WSDOT_API_KEY;
  s.departingTerminalId = CONFIG_DEPARTING_TERMINAL_ID;
  s.arrivingTerminalId = CONFIG_ARRIVING_TERMINAL_ID;
  s.maxSailings = CONFIG_MAX_SAILINGS;
  s.updateIntervalMs = CONFIG_UPDATE_INTERVAL_MS;
  return s;
}

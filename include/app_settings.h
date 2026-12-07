// The settings from config.local.h (or the example's placeholders if it doesn't exist yet)
#pragma once

#if __has_include("config.local.h")
#include "config.local.h"
#else
#warning "include/config.local.h not found: using the placeholder values in config.example.h"
#include "config.example.h"
#endif

#include "ferry_service.h"
#include "screen_schedule.h"

#if defined(CONFIG_WIFI_SSID) && !defined(CONFIG_WIFI_NETWORKS)
#error "config.local.h: CONFIG_WIFI_SSID / CONFIG_WIFI_SSID_2 were replaced by the CONFIG_WIFI_NETWORKS list. See config.example.h."
#endif
#ifndef CONFIG_WIFI_NETWORKS
#error "config.local.h: set CONFIG_WIFI_NETWORKS (see config.example.h)"
#endif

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
#ifndef CONFIG_SCREEN_OFF_HOUR
#define CONFIG_SCREEN_OFF_HOUR 0
#endif
#ifndef CONFIG_SCREEN_OFF_MINUTE
#define CONFIG_SCREEN_OFF_MINUTE 0
#endif
#ifndef CONFIG_SCREEN_ON_HOUR
#define CONFIG_SCREEN_ON_HOUR 6
#endif
#ifndef CONFIG_SCREEN_ON_MINUTE
#define CONFIG_SCREEN_ON_MINUTE 0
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

inline ferry::ScreenHours appScreenHours() {
  ferry::ScreenHours h;
  h.offHour = CONFIG_SCREEN_OFF_HOUR;
  h.offMinute = CONFIG_SCREEN_OFF_MINUTE;
  h.onHour = CONFIG_SCREEN_ON_HOUR;
  h.onMinute = CONFIG_SCREEN_ON_MINUTE;
  return h;
}

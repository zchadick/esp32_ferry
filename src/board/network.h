// Wi-Fi, the clock (SNTP) and HTTPS GET for the ferry logic.
#pragma once

#include "platform.h"

namespace board {

// Start connecting to the Wi-Fi network in config.local.h. Reconnects by itself after a drop.
void wifiStart();
bool wifiConnected();

// Start syncing the clock over SNTP (call once Wi-Fi is up). The clock is UTC; ferry_core converts
// to Seattle time itself, so no time zone is set.
void timeStart();
bool timeValid();

// Current time as UTC milliseconds
int64_t nowMs();

// HTTPS GET trusting only the WSDOT root certificate (include/wsdot_root_ca.h).
// Never logs URLs: they carry the API key.
ferry::HttpGet httpsGet(ferry::Logger log);

}  // namespace board

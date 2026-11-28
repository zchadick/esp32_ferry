// Wi-Fi, the clock (SNTP) and HTTPS GET for the ferry logic.
#pragma once

#include <string>

#include "platform.h"

namespace board {

// Set up Wi-Fi with the networks in config.local.h (one or two). Doesn't connect yet.
void wifiStart();
// If not connected: scan, then join the strongest known network in range. Blocks for up to about
// 15 s; call it from the network task, repeatedly, until connected and again after a drop.
void wifiKeepConnected();
bool wifiConnected();
// The name of the network joined (for the serial log only)
std::string wifiNetworkName();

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

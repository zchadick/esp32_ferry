// Wi-Fi, the clock (SNTP) and HTTPS GET for the ferry logic.
#pragma once

#include <string>
#include <vector>

#include "platform.h"
#include "wifi_problem.h"

namespace board {

// Set up Wi-Fi with the networks in config.local.h (one or two). Doesn't connect yet.
void wifiStart();
// The outcome of wifiKeepConnected(). `detail` is for the serial log only (network name, reason).
// `seen` is every network the scan found (2.4 GHz only), when it scanned.
struct WifiAttempt {
    ferry::WifiProblem problem = ferry::WifiProblem::None;
    std::string detail;
    std::vector<ferry::SeenNetwork> seen;
};

// If not connected: scan, then try the configured networks in range, strongest first. Blocks for
// a few seconds, plus up to 10 s per network tried; call it from the network task, repeatedly,
// until connected and again after a drop. Returns None once connected.
WifiAttempt wifiKeepConnected();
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

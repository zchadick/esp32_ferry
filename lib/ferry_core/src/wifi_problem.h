// Why the board couldn't join Wi-Fi, from the reason code the access point (or the Wi-Fi driver)
// gave, and the text shown on screen for it. The board's network code supplies the codes.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ferry {

enum class WifiProblem {
  None,              // connected
  NoKnownNetwork,    // neither configured network is in range
  PasswordRejected,  // a configured network is in range, but the password failed
  Refused,           // a configured network is in range, but it turned the board away for another reason
  NoAnswer,          // a configured network is in range, but joining it timed out (no reason given)
};

// ESP-IDF's wifi_err_reason_t values used below (802.11 reason codes, plus ESP-IDF's own from 200)
constexpr uint8_t WIFI_REASON_CODE_MIC_FAILURE = 14;
constexpr uint8_t WIFI_REASON_CODE_4WAY_HANDSHAKE_TIMEOUT = 15;
constexpr uint8_t WIFI_REASON_CODE_NO_AP_FOUND = 201;
constexpr uint8_t WIFI_REASON_CODE_AUTH_FAIL = 202;
constexpr uint8_t WIFI_REASON_CODE_HANDSHAKE_TIMEOUT = 204;

// The problem for a failed join, from the last disconnect reason seen during it (0: none seen)
WifiProblem classifyWifiFailure(uint8_t disconnectReason);

// One or two sentences for the screen, below "Connecting to Wi-Fi…". Plain ASCII (the fonts
// have ASCII and the ellipsis only), and no network names.
std::string wifiProblemScreenText(WifiProblem problem);

// A few words for the serial log
std::string wifiProblemLogText(WifiProblem problem);

// A network found by a Wi-Fi scan. The board's radio is 2.4 GHz only, so 5 GHz networks never
// appear. A hidden network has an empty name.
struct SeenNetwork {
  std::string name;
  int rssi = 0;  // signal strength, dBm
};

// For the screen when no saved network is in range: the networks the scan did find, so a
// misspelled name, a hidden network or a 5 GHz-only network can be told apart. Strongest first,
// each name once and in quotes (so stray spaces show), at most `maxShown`, then how many more and
// how many hidden. Bytes outside printable ASCII become '?' (the fonts have ASCII only).
std::string seenNetworksScreenText(const std::vector<SeenNetwork>& seen, size_t maxShown = 10);

// The same for the serial log: every network, with its signal strength
std::string seenNetworksLogText(const std::vector<SeenNetwork>& seen);

}  // namespace ferry

#include "wifi_problem.h"

namespace ferry {

WifiProblem classifyWifiFailure(uint8_t disconnectReason) {
  switch (disconnectReason) {
    case 0:
      return WifiProblem::NoAnswer;
    case WIFI_REASON_CODE_NO_AP_FOUND:
      return WifiProblem::NoKnownNetwork;  // it went out of range between the scan and the join
    case WIFI_REASON_CODE_AUTH_FAIL:
    case WIFI_REASON_CODE_4WAY_HANDSHAKE_TIMEOUT:  // how WPA2 usually reports a wrong password
    case WIFI_REASON_CODE_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_CODE_MIC_FAILURE:
      return WifiProblem::PasswordRejected;
    default:
      return WifiProblem::Refused;
  }
}

std::string wifiProblemScreenText(WifiProblem problem) {
  switch (problem) {
    case WifiProblem::None:
      return "";
    case WifiProblem::NoKnownNetwork:
      return "No saved Wi-Fi network in range. Trying again\xE2\x80\xA6";
    case WifiProblem::PasswordRejected:
      return "Found a saved Wi-Fi network, but it rejected the password. Check the password in "
             "config.local.h. Trying again\xE2\x80\xA6";
    case WifiProblem::Refused:
      return "Found a saved Wi-Fi network, but it refused the connection. Trying again\xE2\x80\xA6";
    case WifiProblem::NoAnswer:
      return "Found a saved Wi-Fi network, but joining it timed out. Trying again\xE2\x80\xA6";
  }
  return "";
}

std::string wifiProblemLogText(WifiProblem problem) {
  switch (problem) {
    case WifiProblem::None:
      return "connected";
    case WifiProblem::NoKnownNetwork:
      return "no saved network in range";
    case WifiProblem::PasswordRejected:
      return "password rejected";
    case WifiProblem::Refused:
      return "connection refused";
    case WifiProblem::NoAnswer:
      return "join timed out";
  }
  return "";
}

}  // namespace ferry

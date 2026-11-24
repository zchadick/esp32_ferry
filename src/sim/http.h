// Live web requests for the simulator, through curl (replay is in lib/sim_support)
#pragma once

#include <string>

#include "platform.h"
#include "replay.h"

namespace sim {

// Live requests through curl. With `recordDir`, every response is also saved there (see recordingName;
// the URL, and so the API key, is never saved). The WSDOT root certificate is written to `caFile` for curl.
ferry::HttpGet curlHttp(const std::string& recordDir, const std::string& caFile, ferry::Clock clock);

}  // namespace sim

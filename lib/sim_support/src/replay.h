// Recorded WSF API responses for the desktop simulator: naming and replay (no network)
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "platform.h"

namespace sim {

// The endpoint name in a WSF API URL: the first path segment after "/rest/", e.g. "vessellocations",
// "routes". One direction's schedule adds its terminals, as the route lanes ask for both directions:
// "scheduletoday_7_3" (scheduletoday/7/3/false), "schedule_3_7" (schedule/<date>/3/7).
std::string endpointName(const std::string& url);

// File name for a recorded response: "<utc ms>-<endpoint>-<http status>.json"
std::string recordingName(int64_t ms, const std::string& url, int status);

// Recorded responses. A request gets the latest recording of its endpoint made at or before the
// clock's time; with none, it fails as if there were no network.
class Replay {
 public:
  bool load(const std::string& dir, std::string& error);
  ferry::HttpGet http(ferry::Clock clock) const;
  int64_t firstMs() const { return recordings_.front().ms; }
  int64_t lastMs() const { return recordings_.back().ms; }

 private:
  struct Recording {
    int64_t ms;
    std::string endpoint;
    int status;
    std::string path;
  };
  std::vector<Recording> recordings_;  // sorted by time
};

}  // namespace sim

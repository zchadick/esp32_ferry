// Per-vessel delay estimates for the sailing list.
// A vessel's delay is LeftDock - ScheduledDeparture on its most recent crossing (either direction),
// applied to its later sailings. Delays are cleared once the day's last sailing has departed, and
// whenever the schedule moves to a new service day, so last night's delay never reaches the first
// sailings of the morning. Kept in memory only.
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "feeds.h"

namespace ferry {

class DelayTracker {
 public:
  // Before using delays: start fresh when the schedule has moved to a new service day. Only crossings
  // from before the new day's schedule are ignored, so a crossing already underway is still recorded.
  void newDayCheck(std::optional<int64_t> firstDepartureMs, int64_t now);

  // Record delays from underway route vessels. `sailings` are this route's scheduled sailings,
  // used only when the live feed has no ScheduledDeparture.
  void observe(const std::vector<VesselLocation>& vessels, const std::set<int>& routeVesselIds,
               const std::vector<ScheduledSailing>& sailings);

  // After building the rows: start fresh once every sailing of the day has departed
  void endOfDayCheck(bool allDeparted, int64_t now);

  int64_t delayMs(int vesselId) const;

 private:
  std::map<int, int64_t> delays_;  // vessel ID -> delay in ms
  // Crossings that left at or before this time are ignored after a clear
  int64_t clearedAt_ = std::numeric_limits<int64_t>::min();
  // First scheduled departure of the current schedule (identifies the service day)
  std::optional<int64_t> serviceDay_;
};

}  // namespace ferry

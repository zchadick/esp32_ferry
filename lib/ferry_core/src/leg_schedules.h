// Route lanes: the schedules of the route's legs, which the lanes need to tell which boat goes where
// next (the live vessel feed gives only each boat's current destination). Ported from MMM-WaStateFerry
// map/legSchedules.js, for the route's two terminals only: departing → arriving is the sailing list's
// own schedule (not fetched again), and arriving → departing is fetched on every refresh.
// MMM-WaStateFerry also asks WSDOT which other terminals the departing terminal serves
// (`terminalmates`) and fetches those legs too; this monitor doesn't.
// After a leg's last sailing of the day, tomorrow's schedule for it is fetched once, so the next boat
// still shows overnight. Kept in memory only.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "feeds.h"
#include "platform.h"

namespace ferry {

// A Seattle service day runs from about 3 AM to 3 AM (sailings after midnight belong to the day before)
constexpr int SERVICE_DAY_START_HOUR = 3;

struct LegSchedule {
  std::optional<std::vector<LegSailing>> today;     // nothing: the fetch failed
  std::optional<std::vector<LegSailing>> tomorrow;  // only after the leg's last sailing today
};

// (from terminal, to terminal) → that leg's schedules
using Legs = std::map<std::pair<int, int>, LegSchedule>;

// Date ("YYYY-MM-DD", Seattle) of the next service day: today's before 3 AM, else tomorrow's
std::string nextServiceDate(int64_t now);

class LegSchedules {
 public:
  LegSchedules(HttpGet http, Logger log) : http_(std::move(http)), log_(std::move(log)) {}

  // Both legs for a refresh. `mainScheduleJson` is the sailing list's own scheduletoday response.
  Legs update(const std::string& apiKey, int departingTerminalId, int arrivingTerminalId,
              const std::string& mainScheduleJson, int64_t now);

 private:
  bool fetch(const std::string& path, const std::string& apiKey, std::vector<LegSailing>& out, std::string& error);

  HttpGet http_;
  Logger log_;
  std::map<std::string, std::vector<LegSailing>> tomorrow_;  // "date:from-to" → sailings (successful fetches only)
};

}  // namespace ferry

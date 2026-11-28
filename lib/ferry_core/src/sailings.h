// Turn the three WSF responses into the sailing rows shown on screen (no network).
// All times are UTC milliseconds; the screen formats them in Seattle time.
// State that must survive between refreshes (delays, per-sailing memory) is passed in.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "delays.h"
#include "feeds.h"
#include "timetable.h"

namespace ferry {

// Forget remembered sailings scheduled more than this long ago
constexpr int64_t SAILING_MEMORY_MS = 24LL * 60 * 60 * 1000;
// Every sailing that departed this recently is shown (else only the most recent one)
constexpr int64_t RECENT_DEPARTURE_MS = 30LL * 60 * 1000;

// What's remembered about one sailing between refreshes: actual departure, last space count seen,
// cancellation. Memory only; rebuilt from the API after a restart.
struct SailingMemoryEntry {
  std::optional<int64_t> actualLeft;
  bool canceled = false;
  std::optional<int> driveUpSpaceCount;
  std::optional<int> maxSpaceCount;
  std::optional<std::string> vesselName;  // the boat that ran a removed sailing
};

// One route per device, so sailings are keyed by scheduled departure time alone
using SailingMemory = std::map<int64_t, SailingMemoryEntry>;

struct SailingRow {
  int64_t departingTimestamp = 0;  // scheduled
  int64_t estDeptTimestamp = 0;    // scheduled + the vessel's delay
  std::string vesselName;
  std::string vesselAbbrev;  // e.g. "WEN" (from the reference data; empty until it has loaded)
  int delayMinutes = 0;
  bool hasDeparted = false;
  std::optional<int> driveUpSpaceCount;
  std::optional<int> maxSpaceCount;
  bool isCancelled = false;
  // Shown after "Dep:": actual departure when known, otherwise the estimate
  int64_t departedTimestamp = 0;
  // Used for the 30-minute window: actual departure, else scheduled time (canceled), else estimate
  int64_t departedAt = 0;
  // Upcoming order: canceled sailings sort by scheduled time
  int64_t sortTimestamp = 0;
};

struct BuildInput {
  const Schedule* schedule = nullptr;
  const std::vector<VesselLocation>* vessels = nullptr;
  const std::vector<DepartureSpace>* space = nullptr;  // null when the space feed failed
  int departingTerminalId = 0;
  int arrivingTerminalId = 0;
  int maxSailings = 5;
  int64_t now = 0;
  // The timetable's sailings for today; any missing from the schedule were removed by WSF and count as canceled
  const std::vector<ExpectedSailing>* expected = nullptr;
};

struct BuildResult {
  std::string departingTerminalName;
  std::string arrivingTerminalName;
  std::vector<SailingRow> sailings;  // departed rows first, then upcoming
  std::set<int> routeVesselIds;
};

BuildResult buildSailings(const BuildInput& input, DelayTracker& delays, SailingMemory& memory);

}  // namespace ferry

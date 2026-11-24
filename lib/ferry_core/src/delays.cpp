#include "delays.h"

#include <algorithm>
#include <cstdlib>

#include "pacific_time.h"

namespace ferry {

namespace {
// On a new service day, crossings that left more than this long before its first sailing are ignored
constexpr int64_t NEW_DAY_MARGIN_MS = HOUR_MS;
// Fallback match: a crossing can belong to a sailing scheduled up to this long after it left
constexpr int64_t FALLBACK_WINDOW_MS = 30 * MINUTE_MS;
}  // namespace

void DelayTracker::newDayCheck(std::optional<int64_t> firstDepartureMs, int64_t now) {
  if (!firstDepartureMs) return;
  if (serviceDay_ && *firstDepartureMs != *serviceDay_) {
    delays_.clear();
    clearedAt_ = std::max(clearedAt_, std::min(now, *firstDepartureMs - NEW_DAY_MARGIN_MS));
  }
  serviceDay_ = firstDepartureMs;
}

void DelayTracker::observe(const std::vector<VesselLocation>& vessels, const std::set<int>& routeVesselIds,
                           const std::vector<ScheduledSailing>& sailings) {
  for (const VesselLocation& vessel : vessels) {
    if (vessel.vesselId == 0 || routeVesselIds.count(vessel.vesselId) == 0) continue;
    if (vessel.atDock || !vessel.leftDock) continue;

    int64_t actualLeft = *vessel.leftDock;
    if (actualLeft <= clearedAt_) continue;  // a crossing from before the last clear

    std::optional<int64_t> scheduled;
    if (vessel.scheduledDeparture && *vessel.scheduledDeparture != 0) scheduled = vessel.scheduledDeparture;
    // Fallback if ScheduledDeparture isn't populated on the live feed item: this vessel's sailing
    // closest to when it left
    if (!scheduled) {
      const ScheduledSailing* nearest = nullptr;
      for (const ScheduledSailing& s : sailings) {
        if (s.vesselId != vessel.vesselId || s.departingMs > actualLeft + FALLBACK_WINDOW_MS) continue;
        if (!nearest || std::llabs(s.departingMs - actualLeft) < std::llabs(nearest->departingMs - actualLeft)) nearest = &s;
      }
      if (nearest) scheduled = nearest->departingMs;
    }
    if (scheduled) delays_[vessel.vesselId] = std::max<int64_t>(0, actualLeft - *scheduled);
  }
}

void DelayTracker::endOfDayCheck(bool allDeparted, int64_t now) {
  if (!allDeparted) return;
  delays_.clear();
  clearedAt_ = now;
}

int64_t DelayTracker::delayMs(int vesselId) const {
  auto it = delays_.find(vesselId);
  return it == delays_.end() ? 0 : it->second;
}

}  // namespace ferry

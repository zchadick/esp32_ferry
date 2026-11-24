#include "sailings.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace ferry {

namespace {

struct Sailing {
  int64_t departingMs;
  int vesselId;
  std::string vesselName;
  bool removed;  // in the timetable but missing from today's schedule
};

struct Space {
  std::optional<int> driveUpSpaceCount;
  std::optional<int> maxSpaceCount;
  bool isCancelled;
};

}  // namespace

BuildResult buildSailings(const BuildInput& in, DelayTracker& delays, SailingMemory& memory) {
  BuildResult result;
  const int64_t now = in.now;

  // Step 1: scheduled sailings for this route
  std::vector<Sailing> sailings;
  std::vector<ScheduledSailing> scheduled;
  if (in.schedule) {
    result.departingTerminalName = in.schedule->departingTerminalName;
    result.arrivingTerminalName = in.schedule->arrivingTerminalName;
    scheduled = in.schedule->sailings;
    for (const ScheduledSailing& s : scheduled) sailings.push_back({s.departingMs, s.vesselId, s.vesselName, false});
  }

  // Step 2: vessels on this route's schedule
  for (const Sailing& s : sailings) {
    if (s.vesselId != 0) result.routeVesselIds.insert(s.vesselId);
  }

  // Step 3: per-vessel delays from underway route vessels. A new service day starts fresh first, so
  // last night's delays never reach this morning's rows.
  std::optional<int64_t> firstDeparture;
  for (const Sailing& s : sailings) {
    if (!firstDeparture || s.departingMs < *firstDeparture) firstDeparture = s.departingMs;
  }
  static const std::vector<VesselLocation> noVessels;
  const std::vector<VesselLocation>& vessels = in.vessels ? *in.vessels : noVessels;
  delays.newDayCheck(firstDeparture, now);
  delays.observe(vessels, result.routeVesselIds, scheduled);

  // Timetable sailings WSF removed from today's schedule (how most cancellations appear). Matched on time
  // only, since WSF swaps vessels; they come back as normal rows if WSF restores them.
  if (in.expected) {
    std::set<int64_t> scheduledTimes;
    for (const Sailing& s : sailings) scheduledTimes.insert(s.departingMs);
    for (const ExpectedSailing& e : *in.expected) {
      if (scheduledTimes.count(e.scheduledMs) == 0) sailings.push_back({e.scheduledMs, e.vesselId, e.vesselName, true});
    }
  }

  // Step 3a: record actual departures. A vessel is running one of this route's sailings when its
  // VesselID and ScheduledDeparture both match the sailing (the vessel ID tells apart same-time
  // sailings from the other terminal). Also note vessels still at the dock for a sailing.
  for (auto it = memory.begin(); it != memory.end();) {
    it = it->first < now - SAILING_MEMORY_MS ? memory.erase(it) : std::next(it);
  }

  std::set<int64_t> waitingAtDock;
  for (const VesselLocation& vessel : vessels) {
    if (!vessel.scheduledDeparture) continue;
    int64_t scheduledMs = *vessel.scheduledDeparture;
    // A removed sailing may be run by any vessel leaving this terminal at that time (WSF sometimes
    // removes a sailing that still runs, e.g. very late or with a swapped vessel)
    auto sailing = std::find_if(sailings.begin(), sailings.end(), [&](const Sailing& s) {
      return s.departingMs == scheduledMs &&
             (s.removed ? vessel.departingTerminalId == in.departingTerminalId : s.vesselId == vessel.vesselId);
    });
    if (sailing == sailings.end()) continue;
    if (vessel.atDock) {
      waitingAtDock.insert(scheduledMs);
    } else if (vessel.leftDock) {
      SailingMemoryEntry& entry = memory[scheduledMs];
      entry.actualLeft = *vessel.leftDock;
      if (sailing->removed) entry.vesselName = vessel.vesselName;
    }
  }

  // Step 3b: vehicle space for this route's arriving terminal (and cancellations)
  std::map<int64_t, Space> spaceByDeparture;
  if (in.space) {
    for (const DepartureSpace& dep : *in.space) {
      // Remember cancellations; the feed drops sailings a few minutes after their scheduled time
      if (dep.isCancelled) memory[dep.departureMs].cancelled = true;

      // Multi-stop routes list several arrival terminals; pick the one for this route
      auto arrival = std::find_if(dep.arrivals.begin(), dep.arrivals.end(), [&](const ArrivalSpace& a) {
        return a.terminalId == in.arrivingTerminalId ||
               std::find(a.arrivalTerminalIds.begin(), a.arrivalTerminalIds.end(), in.arrivingTerminalId) !=
                   a.arrivalTerminalIds.end();
      });
      if (arrival == dep.arrivals.end()) continue;

      spaceByDeparture[dep.departureMs] = {arrival->driveUpSpaceCount, arrival->maxSpaceCount, dep.isCancelled};
      // Remember the latest count so departed sailings can show what they sailed with
      SailingMemoryEntry& entry = memory[dep.departureMs];
      entry.driveUpSpaceCount = arrival->driveUpSpaceCount;
      entry.maxSpaceCount = arrival->maxSpaceCount;
    }
  }

  // Step 4: rows with estimated departures (scheduled + the vessel's delay)
  std::vector<SailingRow> rows;
  for (const Sailing& sailing : sailings) {
    int64_t delayMs = sailing.removed ? 0 : delays.delayMs(sailing.vesselId);
    int64_t scheduledMs = sailing.departingMs;
    int64_t estimated = scheduledMs + delayMs;

    // Space feed only covers upcoming sailings; after that, the last count seen before the scheduled time
    auto spaceIt = spaceByDeparture.find(scheduledMs);
    const Space* space = spaceIt == spaceByDeparture.end() ? nullptr : &spaceIt->second;
    auto memoryIt = memory.find(scheduledMs);
    static const SailingMemoryEntry emptyEntry;
    const SailingMemoryEntry& remembered = memoryIt == memory.end() ? emptyEntry : memoryIt->second;
    std::optional<int64_t> actualLeft = remembered.actualLeft;
    // Cancelled: flagged by WSF, or removed from the schedule and no vessel left on it
    bool isCancelled = (space && space->isCancelled) || remembered.cancelled || (sailing.removed && !actualLeft);

    // Departed: a cancelled sailing once its scheduled time passes; otherwise the boat actually left.
    // Without real data (e.g. after a restart), use the estimate unless the boat is still at the dock for it.
    bool hasDeparted;
    if (isCancelled) {
      hasDeparted = scheduledMs < now;
    } else if (actualLeft) {
      hasDeparted = true;
    } else {
      hasDeparted = estimated < now && waitingAtDock.count(scheduledMs) == 0;
    }

    SailingRow row;
    row.departingTimestamp = scheduledMs;
    row.estDeptTimestamp = estimated;
    row.vesselName = (sailing.removed && remembered.vesselName && !remembered.vesselName->empty()) ? *remembered.vesselName
                                                                                                  : sailing.vesselName;
    row.delayMinutes = static_cast<int>(std::lround(delayMs / 60000.0));
    row.hasDeparted = hasDeparted;
    if (!isCancelled) {
      row.driveUpSpaceCount = space ? space->driveUpSpaceCount : remembered.driveUpSpaceCount;
      row.maxSpaceCount = space ? space->maxSpaceCount : remembered.maxSpaceCount;
    }
    row.isCancelled = isCancelled;
    row.departedTimestamp = actualLeft ? *actualLeft : estimated;
    row.departedAt = actualLeft ? *actualLeft : (isCancelled ? scheduledMs : estimated);
    row.sortTimestamp = isCancelled ? scheduledMs : estimated;
    rows.push_back(std::move(row));
  }

  // End of day: once every sailing of the day has departed, clear delays
  bool allDeparted = !rows.empty() && std::all_of(rows.begin(), rows.end(), [](const SailingRow& r) { return r.hasDeparted; });
  delays.endOfDayCheck(allDeparted, now);

  // Step 5: departed rows: every sailing that departed in the last 30 minutes, or else the single most
  // recent one. Upcoming rows: up to maxSailings (departed rows don't count toward it).
  std::vector<SailingRow> departed, upcoming;
  for (const SailingRow& r : rows) (r.hasDeparted ? departed : upcoming).push_back(r);
  std::stable_sort(departed.begin(), departed.end(), [](const SailingRow& a, const SailingRow& b) { return a.departedAt < b.departedAt; });
  std::stable_sort(upcoming.begin(), upcoming.end(), [](const SailingRow& a, const SailingRow& b) { return a.sortTimestamp < b.sortTimestamp; });

  std::vector<SailingRow> shownDeparted;
  for (const SailingRow& r : departed) {
    if (r.departedAt >= now - RECENT_DEPARTURE_MS) shownDeparted.push_back(r);
  }
  if (shownDeparted.empty() && !departed.empty()) shownDeparted.push_back(departed.back());
  if (in.maxSailings >= 0 && upcoming.size() > static_cast<size_t>(in.maxSailings)) upcoming.resize(in.maxSailings);

  result.sailings = std::move(shownDeparted);
  result.sailings.insert(result.sailings.end(), upcoming.begin(), upcoming.end());
  return result;
}

}  // namespace ferry

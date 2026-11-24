// The season's published timetable for the route (WSF schedule API `sailings`). WSF cancels most
// sailings by removing them from today's schedule rather than flagging them, so a timetable sailing
// missing from `scheduletoday` is treated as cancelled (see sailings.h).
// Loaded once per service day (first refresh of the day), kept in memory only. Only simple
// two-terminal routes are supported: multi-stop timetables don't say where each departure goes.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "feeds.h"
#include "platform.h"

namespace ferry {

// One sailing the timetable says should run today
struct ExpectedSailing {
  int64_t scheduledMs = 0;
  int vesselId = 0;
  std::string vesselName;
};

// After a failed load, try again on a refresh at least this much later
constexpr int64_t TIMETABLE_RETRY_MS = 60LL * 60 * 1000;

// Pure: the timetable's sailings from the departing terminal on `date` ("YYYY-MM-DD", Seattle), or
// nothing when no timetable for the date matches today's schedule well. `scheduledMs` are today's
// scheduled departures.
std::optional<std::vector<ExpectedSailing>> expectedSailings(const std::vector<TimetableGroup>& groups,
                                                             int departingTerminalId, const std::string& date,
                                                             const std::vector<int64_t>& scheduledMs);

class Timetable {
 public:
  Timetable(HttpGet http, Clock clock, Logger log) : http_(std::move(http)), clock_(std::move(clock)), log_(std::move(log)) {}

  // Today's timetable sailings for the route, or nothing if unavailable. Loads at most once per
  // service day (failures retried after TIMETABLE_RETRY_MS).
  std::optional<std::vector<ExpectedSailing>> expectedFor(const std::string& apiKey, int departingTerminalId,
                                                          int arrivingTerminalId, const std::vector<int64_t>& scheduledMs);

  // True while the latest load attempt failed (cleared by the next successful load)
  bool isFailing() const { return lastFailure_.has_value(); }

 private:
  struct Loaded {
    std::string key;
    bool available = false;  // false: no usable timetable that day
    std::vector<TimetableGroup> groups;
  };
  struct Failure {
    std::string key;
    int64_t at = 0;
  };

  // Season -> route -> the route's timetable. Returns false on a request or parse failure (with `error`);
  // otherwise fills `result` (available or not, with `reason` when not).
  bool load(const std::string& apiKey, int departingTerminalId, int arrivingTerminalId, const std::string& date,
            Loaded& result, std::string& reason, std::string& error);
  bool getText(const std::string& path, const std::string& apiKey, std::string& body, std::string& error);

  HttpGet http_;
  Clock clock_;
  Logger log_;
  std::optional<Loaded> loaded_;
  std::optional<Failure> lastFailure_;
};

}  // namespace ferry

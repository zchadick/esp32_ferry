// One full refresh cycle and its timing: fetch the three WSF feeds (plus the timetable once a day),
// build the rows, and decide when to refresh next. The caller (board or simulator) calls refresh()
// whenever now >= nextRefreshAt().
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "delays.h"
#include "feeds.h"
#include "platform.h"
#include "sailings.h"
#include "timetable.h"

namespace ferry {

// Extra refreshes this long before each upcoming sailing's scheduled and estimated departure
constexpr int64_t PRE_DEPARTURE_MS = 60LL * 1000;

struct Settings {
  std::string apiKey;
  int departingTerminalId = 7;
  int arrivingTerminalId = 3;
  int maxSailings = 5;
  int64_t updateIntervalMs = 5LL * 60 * 1000;
};

// Everything the screen shows from the latest refreshes
struct FerryState {
  bool hasData = false;           // false until the first successful refresh
  bool lastRefreshFailed = false;  // true: the rows are from an earlier refresh (footer says so)
  std::string error;               // why the latest refresh failed
  std::string departingTerminalName;
  std::string arrivingTerminalName;
  std::vector<SailingRow> sailings;
  int64_t lastUpdatedMs = 0;  // when the shown rows were fetched
  bool spaceFeedFailed = false;
  bool timetableFailing = false;
};

class FerryService {
 public:
  FerryService(Settings settings, HttpGet http, Clock clock, Logger log);

  // Run one refresh now (blocking). Keeps the last good rows if it fails.
  void refresh();

  // When the next refresh is due (UTC ms): the regular interval after the last refresh, or one minute
  // before the next upcoming sailing's scheduled or estimated departure, whichever is sooner
  int64_t nextRefreshAt() const { return nextRefreshAt_; }

  const FerryState& state() const { return state_; }

 private:
  bool fetch(const std::string& url, const char* name, std::string& body, std::string& error);
  void planNextRefresh();

  Settings settings_;
  HttpGet http_;
  Clock clock_;
  Logger log_;
  DelayTracker delays_;
  SailingMemory memory_;
  Timetable timetable_;
  FerryState state_;
  int64_t nextRefreshAt_ = 0;  // 0 = right away
};

}  // namespace ferry

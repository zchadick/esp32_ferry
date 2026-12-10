// One full refresh cycle and its timing: fetch the three WSF feeds (plus the timetable once a day),
// build the rows, and decide when to refresh next. The caller (board or simulator) calls refresh()
// whenever now >= nextRefreshAt().
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "delays.h"
#include "feeds.h"
#include "lanes.h"
#include "leg_schedules.h"
#include "map_markers.h"
#include "platform.h"
#include "sailings.h"
#include "timetable.h"

namespace ferry {

// Extra refreshes this long before each upcoming sailing's scheduled and estimated departure
constexpr int64_t PRE_DEPARTURE_MS = 60LL * 1000;
// Vessel abbreviations and terminal positions are reloaded this often...
constexpr int64_t REFERENCE_REFRESH_MS = 24LL * 60 * 60 * 1000;
// ...and retried this long after a failed load
constexpr int64_t REFERENCE_RETRY_MS = 60LL * 60 * 1000;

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
  bool lastRefreshNoResponse = false;  // the latest refresh failed with no response at all (not even
                                       // an HTTP error): the network itself may not reach the internet
  std::string departingTerminalName;
  std::string arrivingTerminalName;
  std::vector<SailingRow> sailings;
  int64_t lastUpdatedMs = 0;  // when the shown rows were fetched
  bool spaceFeedFailed = false;
  bool timetableFailing = false;
  MapMarkers map;  // vessels and terminals for the map, from the latest successful refresh
  // The route lanes above and below the map: from the latest successful refresh, or with "N/A" times
  // after a failed one (empty before the first refresh)
  std::optional<Lanes> lanes;
};

class FerryService {
 public:
  // `tracks`: the route tracks for the lanes (static data; the built-in ones unless a test passes its own)
  FerryService(Settings settings, HttpGet http, Clock clock, Logger log, TrackSet tracks = builtInRouteTracks());

  // Run one refresh now (blocking). Keeps the last good rows if it fails.
  void refresh();

  // When the next refresh is due (UTC ms): the regular interval after the last refresh, or one minute
  // before the next upcoming sailing's scheduled or estimated departure, whichever is sooner
  int64_t nextRefreshAt() const { return nextRefreshAt_; }

  const FerryState& state() const { return state_; }

 private:
  bool fetch(const std::string& url, const char* name, std::string& body, std::string& error);
  void planNextRefresh();
  // Reload vessel abbreviations and terminal positions when due; a failed load keeps the previous data
  void refreshReference();

  Settings settings_;
  HttpGet http_;
  Clock clock_;
  Logger log_;
  DelayTracker delays_;
  SailingMemory memory_;
  Timetable timetable_;
  FerryState state_;
  int64_t nextRefreshAt_ = 0;  // 0 = right away
  bool noResponse_ = false;    // set by fetch() when a request got no response
  ReferenceData reference_;
  TrackSet tracks_;
  LegSchedules legs_;
  LaneState laneState_;
  std::optional<int64_t> referenceLoadedAt_;
  std::optional<int64_t> referenceFailedAt_;
};

}  // namespace ferry

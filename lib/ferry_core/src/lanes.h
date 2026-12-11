// Route lanes: the two straight lanes drawn above and below the map (ported from MMM-WaStateFerry
// map/laneData.js).
// Outbound: the configured departing → arriving terminals. Inbound: boats coming from the arriving
// terminal whose next departure from the departing terminal goes back to the arriving terminal.
// Only boats on the configured route show: at a dock at one of its two terminals, or crossing between
// them. (MMM-WaStateFerry also shows boats coming from other terminals, e.g. on triangle routes.)
// Each lane shows the boats actively on it (crossing, or arrived within ARRIVAL_HOLD_MS), plus the
// next boat to leave its origin (docked there, or for outbound "not here yet"). Canceled sailings and
// out-of-service boats never show. Times belong to the boat furthest along.
// Pure apart from LaneState, which remembers crossings between refreshes to notice arrivals (in
// memory only). All times are UTC milliseconds.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "feeds.h"
#include "leg_schedules.h"
#include "map_markers.h"
#include "route_tracks.h"

namespace ferry {

// How long an arrived boat stays at the end of its lane (also shown as the next boat on the other lane)
constexpr int64_t ARRIVAL_HOLD_MS = 5LL * 60 * 1000;
// A docked boat's sailing may be this late and still be its next one (when the feed doesn't say)
constexpr int64_t LATE_DEPARTURE_MS = 20LL * 60 * 1000;
// The feed's ScheduledDeparture for a docked boat is ignored once it's this far in the past (stale)
constexpr int64_t STALE_FEED_SAILING_MS = 60LL * 60 * 1000;

enum class LaneBoatState {
  Crossing,  // under way on this lane
  Arrived,   // docked at the lane's far end within ARRIVAL_HOLD_MS
  Docked,    // the next boat to leave, docked at the lane's origin
  NotHere    // outbound only: the next boat to leave, not at the departing terminal yet
};

struct LaneBoat {
  int vesselId = 0;
  std::string abbr;  // vessel abbreviation, else its name
  LaneBoatState state = LaneBoatState::Crossing;
  LaneFix fix;  // crossing boats only
};

struct LaneTime {
  int64_t ms = 0;
  bool actual = false;  // false: estimated
};

struct LaneEnd {
  int terminalId = 0;
  std::string abbr;  // terminal abbreviation, else its name, else its ID
  TerminalKind kind = TerminalKind::Other;
};

struct Lane {
  LaneEnd from, to;                 // the lane's direction of travel
  const RouteTrack* track = nullptr;  // null: no track for the leg (distance share = time share)
  std::vector<LaneBoat> boats;
  // The boat furthest along: its departure (from) and arrival (to); empty with no boats
  std::optional<LaneTime> fromTime, toTime;
  bool unavailable = false;  // the latest refresh failed: terminals only, times "N/A"
};

struct Lanes {
  Lane outbound;  // drawn above the map
  Lane inbound;   // drawn below the map
};

// Remembers which boats were crossing which leg, to notice when they dock (= arrival) and keep them
// on their lane for ARRIVAL_HOLD_MS. Arrival time = the position time of the first refresh that sees
// the boat docked.
class LaneState {
 public:
  struct Crossing {
    int from = 0, to = 0;
    int64_t leftMs = 0;
  };
  struct Arrival {
    int from = 0, to = 0;
    int64_t leftMs = 0;
    int64_t arrivedMs = 0;
  };

  void observe(const std::vector<VesselLocation>& vessels, int64_t now);
  const std::map<int, Arrival>& arrivals() const { return arrivals_; }

 private:
  std::map<int, Crossing> crossing_;
  std::map<int, Arrival> arrivals_;
};

struct LaneInput {
  const std::vector<VesselLocation>* vessels = nullptr;
  const Legs* legs = nullptr;
  int departingTerminalId = 0;
  int arrivingTerminalId = 0;
  std::set<int64_t> canceledDepMs;           // the route's canceled sailings (departing → arriving)
  std::function<int64_t(int)> delayMs;       // a vessel's current delay (null: none)
  TrackSet tracks;
  const ReferenceData* reference = nullptr;  // vessel and terminal abbreviations
  const LaneState* state = nullptr;          // arrivals (null: none)
  int64_t now = 0;
};

Lanes buildLanes(const LaneInput& input);

// When the refresh failed: both lanes with their terminals only, and "N/A" for the times
Lanes unavailableLanes(int departingTerminalId, int arrivingTerminalId, const ReferenceData& reference);

}  // namespace ferry

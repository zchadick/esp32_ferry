// Route lanes (ported from MMM-WaStateFerry tests/laneData.test.js, tests/legSchedules.test.js and
// tests/routeTracks.test.js), plus the feeds they need, the lane's screen rules (lane_view) and the
// lanes in the refresh cycle. Stand-in feed, schedules and tracks; no network.
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <tuple>
#include <vector>

#include "../fixtures.h"
#include "ferry_service.h"
#include "lane_view.h"
#include "lanes.h"
#include "leg_schedules.h"
#include "route_tracks.h"

using namespace ferry;
using fx::MIN;

void setUp() {}
void tearDown() {}

// Seattle time (UTC−8) on 2026-12-09
int64_t at(int h, int m) { return utcMs(2026, 12, 9, 0, (h + 8) * 60 + m); }

// ---------- Stand-ins: terminals, straight tracks, feed entries, schedules ----------

// Terminals: 3 Bainbridge (BBI), 7 Seattle (P52); triangle 9 Fauntleroy, 22 Vashon, 20 Southworth
ReferenceData reference() {
  ReferenceData r;
  r.abbrevById = {{37, "WEN"}, {32, "TAC"}, {38, "YAK"}, {1, "CAT"}, {19, "KIT"}, {15, "ISS"}};
  r.terminals = {{3, "Bainbridge Island", 0, 0, "BBI"}, {7, "Seattle", 0, 0, "P52"}, {9, "Fauntleroy", 0, 0, "FAU"},
                 {22, "Vashon Island", 0, 0, "VAI"}, {20, "Southworth", 0, 0, "SOU"}};
  return r;
}

struct Pos {
  int id;
  double lat, lon;
};
const Pos POS[] = {{3, 47.62, -122.51}, {7, 47.60, -122.34}, {9, 47.52, -122.40}, {22, 47.51, -122.46}, {20, 47.51, -122.50}};
const Pos& pos(int id) {
  for (const Pos& p : POS) {
    if (p.id == id) return p;
  }
  return POS[0];
}

// Straight tracks between terminal points; time share = distance share, typical crossing 32 min
// (Fauntleroy legs 15). The lists live as long as the tests (TrackSet keeps pointers).
struct StandInTracks {
  std::deque<std::vector<float>> lists;
  std::vector<RouteTrack> tracks;
  StandInTracks() {
    for (const Pos& a : POS) {
      for (const Pos& b : POS) {
        if (a.id == b.id) continue;
        const float* lat = add({float(a.lat), float((a.lat + b.lat) / 2), float(b.lat)});
        const float* lon = add({float(a.lon), float((a.lon + b.lon) / 2), float(b.lon)});
        const float* shares = add({0, 0.5f, 1});
        const int64_t typical = (a.id == 9 || b.id == 9 ? 15 : 32) * MIN;
        tracks.push_back({a.id, b.id, 3, lat, lon, shares, shares, typical});
      }
    }
  }
  const float* add(std::vector<float> list) {
    lists.push_back(std::move(list));
    return lists.back().data();
  }
  TrackSet set() const { return {tracks.data(), static_cast<int>(tracks.size())}; }
};
const StandInTracks& tracks() {
  static StandInTracks t;
  return t;
}

VesselLocation crossing(int id, int from, int to, int64_t leftMs, int64_t etaMs, double share, int64_t tsMs) {
  VesselLocation v;
  v.vesselId = id;
  v.vesselName = "Vessel " + std::to_string(id);
  v.inService = true;
  v.atDock = false;
  v.departingTerminalId = from;
  v.arrivingTerminalId = to;
  v.leftDock = leftMs;
  if (etaMs) v.eta = etaMs;
  v.timeStamp = tsMs;
  v.latitude = pos(from).lat + share * (pos(to).lat - pos(from).lat);
  v.longitude = pos(from).lon + share * (pos(to).lon - pos(from).lon);
  return v;
}

VesselLocation docked(int id, int atTerminal, int nextTo, int64_t schedMs, int64_t tsMs) {
  VesselLocation v;
  v.vesselId = id;
  v.vesselName = "Vessel " + std::to_string(id);
  v.inService = true;
  v.atDock = true;
  v.departingTerminalId = atTerminal;
  v.arrivingTerminalId = nextTo;
  if (schedMs) v.scheduledDeparture = schedMs;
  v.timeStamp = tsMs;
  v.latitude = pos(atTerminal).lat;
  v.longitude = pos(atTerminal).lon;
  return v;
}

std::pair<int, int> leg(int from, int to) { return {from, to}; }

// Schedules: {from, to, {{ms, vessel, via}, ...}}
struct LegSpec {
  int from, to;
  std::vector<LegSailing> today;
};
Legs legsOf(const std::vector<LegSpec>& specs) {
  Legs legs;
  for (const LegSpec& s : specs) legs[{s.from, s.to}].today = s.today;
  return legs;
}

struct Run {
  std::vector<VesselLocation> vessels;
  Legs legs;
  int64_t now = 0;
  int dep = 3, arr = 7;
  std::set<int64_t> canceled;
  std::function<int64_t(int)> delayMs;
  const LaneState* state = nullptr;
  TrackSet trackSet = tracks().set();
  ReferenceData ref = reference();

  Lanes build() const {
    LaneInput in;
    in.vessels = &vessels;
    in.legs = &legs;
    in.departingTerminalId = dep;
    in.arrivingTerminalId = arr;
    in.canceledDepMs = canceled;
    in.delayMs = delayMs;
    in.tracks = trackSet;
    in.reference = &ref;
    in.state = state;
    in.now = now;
    return buildLanes(in);
  }
};

std::string stateName(LaneBoatState s) {
  switch (s) {
    case LaneBoatState::Crossing: return "crossing";
    case LaneBoatState::Arrived: return "arrived";
    case LaneBoatState::Docked: return "docked";
    case LaneBoatState::NotHere: return "notHere";
  }
  return "?";
}

// "WEN:crossing,..." sorted
std::string summary(const Lane& lane) {
  std::vector<std::string> list;
  for (const LaneBoat& b : lane.boats) list.push_back(b.abbr + ":" + stateName(b.state));
  std::sort(list.begin(), list.end());
  std::string out;
  for (const std::string& s : list) out += (out.empty() ? "" : ",") + s;
  return out;
}

// Seattle (UTC−8) "08:02", with "~" when estimated
std::string hm(const std::optional<LaneTime>& t) {
  if (!t) return "-";
  int64_t minutes = ((t->ms / MIN - 8 * 60) % 1440 + 1440) % 1440;
  char text[16];
  snprintf(text, sizeof text, "%02d:%02d%s", static_cast<int>(minutes / 60), static_cast<int>(minutes % 60), t->actual ? "" : "~");
  return text;
}
std::string times(const Lane& lane) { return hm(lane.fromTime) + " " + hm(lane.toTime); }

#define ASSERT_STR(expected, actual) TEST_ASSERT_EQUAL_STRING(expected, (actual).c_str())

// ---------- buildLanes: one test per agreed scene, plus edge cases ----------

void test_scene1_one_boat_crossing_each_way() {
  Run r;
  r.now = at(8, 22);
  r.vessels = {crossing(37, 3, 7, at(8, 2), at(8, 37), 0.6, r.now), crossing(32, 7, 3, at(8, 10), at(8, 45), 0.35, r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 2), 37}, {at(8, 50), 32}}}, {7, 3, {{at(8, 10), 32}, {at(8, 40), 37}}}});
  Lanes lanes = r.build();
  // TAC is next from Bainbridge but not there yet, and WEN is crossing
  ASSERT_STR("WEN:crossing", summary(lanes.outbound));
  ASSERT_STR("08:02 08:37~", times(lanes.outbound));
  ASSERT_STR("BBI", lanes.outbound.from.abbr);
  ASSERT_STR("P52", lanes.outbound.to.abbr);
  ASSERT_STR("TAC:crossing", summary(lanes.inbound));
  ASSERT_STR("P52", lanes.inbound.from.abbr);
  ASSERT_STR("BBI", lanes.inbound.to.abbr);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TerminalKind::Arriving), static_cast<int>(lanes.inbound.from.kind));
  ASSERT_STR("08:10 08:45~", times(lanes.inbound));
  const LaneBoat& wen = lanes.outbound.boats[0];
  TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(0.01, 0.6, wen.fix.timeShare, "snapped to the track");
  TEST_ASSERT_EQUAL_INT64(r.now, wen.fix.atMs);
  TEST_ASSERT_EQUAL_INT64_MESSAGE(35 * MIN, wen.fix.expectedMs, "ETA - departure");
}

void test_scene2_both_boats_loading_estimated_arrival_adds_typical_crossing() {
  Run r;
  r.now = at(8, 40);
  r.vessels = {docked(37, 3, 7, at(8, 45), r.now), docked(32, 7, 3, at(8, 50), r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 45), 37}, {at(9, 25), 32}}}, {7, 3, {{at(8, 50), 32}, {at(9, 30), 37}}}});
  Lanes lanes = r.build();
  ASSERT_STR("WEN:docked", summary(lanes.outbound));
  ASSERT_STR("08:45~ 09:17~", times(lanes.outbound));
  ASSERT_STR("TAC:docked", summary(lanes.inbound));
  ASSERT_STR("08:50~ 09:22~", times(lanes.inbound));
}

void test_scene2_delayed_boat_adds_its_delay_and_a_late_one_leaves_now() {
  Run r;
  r.now = at(8, 40);
  r.vessels = {docked(37, 3, 7, at(8, 45), r.now), docked(32, 7, 3, at(8, 30), r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 45), 37}, {at(9, 25), 32}}}, {7, 3, {{at(8, 30), 32}, {at(9, 30), 37}}}});
  r.delayMs = [](int id) { return id == 37 ? 7 * MIN : 0; };
  Lanes lanes = r.build();
  ASSERT_STR("08:52~ 09:24~", times(lanes.outbound));
  TEST_ASSERT_EQUAL_STRING_MESSAGE("08:40~ 09:12~", times(lanes.inbound).c_str(), "scheduled 8:30, still docked at 8:40");
}

void test_scene3_arrived_boat_holds_its_lane_and_is_next_on_the_other() {
  LaneState state;
  Legs legs = legsOf({{3, 7, {{at(8, 2), 37}, {at(8, 45), 32}, {at(9, 25), 37}}}, {7, 3, {{at(8, 10), 32}, {at(8, 50), 37}}}});
  state.observe({crossing(37, 3, 7, at(8, 2), at(8, 36), 0.9, at(8, 32)), docked(32, 3, 7, at(8, 45), at(8, 32))}, at(8, 32));
  std::vector<VesselLocation> vessels = {docked(37, 7, 3, at(8, 50), at(8, 36)), docked(32, 3, 7, at(8, 45), at(8, 37))};
  state.observe(vessels, at(8, 37));
  Run r;
  r.now = at(8, 37);
  r.vessels = vessels;
  r.legs = legs;
  r.state = &state;
  Lanes lanes = r.build();
  ASSERT_STR("TAC:docked,WEN:arrived", summary(lanes.outbound));
  TEST_ASSERT_EQUAL_STRING_MESSAGE("08:02 08:36", times(lanes.outbound).c_str(), "the arrived boat's actual times");
  TEST_ASSERT_EQUAL_STRING_MESSAGE("WEN:docked", summary(lanes.inbound).c_str(), "WEN is also the next boat to leave Seattle");
  ASSERT_STR("08:50~ 09:22~", times(lanes.inbound));

  state.observe(vessels, at(8, 36) + ARRIVAL_HOLD_MS);
  r.now = at(8, 36) + ARRIVAL_HOLD_MS;
  Lanes later = r.build();
  TEST_ASSERT_EQUAL_STRING_MESSAGE("TAC:docked", summary(later.outbound).c_str(), "hold over");
  ASSERT_STR("08:45~ 09:17~", times(later.outbound));
}

void test_scene3_a_boat_that_leaves_again_ends_its_hold_early() {
  LaneState state;
  state.observe({crossing(37, 3, 7, at(8, 2), at(8, 36), 0.9, at(8, 32))}, at(8, 32));
  state.observe({docked(37, 7, 3, at(8, 38), at(8, 36))}, at(8, 37));
  TEST_ASSERT_EQUAL_size_t(1, state.arrivals().count(37));
  state.observe({crossing(37, 7, 3, at(8, 39), at(9, 11), 0.05, at(8, 40))}, at(8, 40));
  TEST_ASSERT_EQUAL_size_t(0, state.arrivals().count(37));
}

void test_scene4_next_boat_docked_at_departing_terminal_shows_alongside_a_crossing_one() {
  Run r;
  r.now = at(8, 20);
  r.vessels = {crossing(37, 3, 7, at(8, 2), at(8, 37), 0.55, r.now), docked(38, 3, 7, at(8, 35), r.now),
               crossing(32, 7, 3, at(8, 10), at(8, 45), 0.15, r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 2), 37}, {at(8, 35), 38}, {at(9, 0), 32}}}, {7, 3, {{at(8, 10), 32}, {at(8, 45), 37}}}});
  Lanes lanes = r.build();
  ASSERT_STR("WEN:crossing,YAK:docked", summary(lanes.outbound));
  TEST_ASSERT_EQUAL_STRING_MESSAGE("08:02 08:37~", times(lanes.outbound).c_str(), "times of the boat furthest along");
  ASSERT_STR("TAC:crossing", summary(lanes.inbound));
}

void test_scene5_late_boat_two_boats_crossing_one_lane() {
  Run r;
  r.now = at(8, 20);
  r.vessels = {crossing(37, 3, 7, at(8, 12), at(8, 46), 0.25, r.now), crossing(32, 3, 7, at(7, 55), at(8, 31), 0.75, r.now)};
  r.legs = legsOf({{3, 7, {{at(7, 35), 32}, {at(8, 10), 37}}}, {7, 3, {{at(8, 50), 32}, {at(9, 25), 37}}}});
  Lanes lanes = r.build();
  ASSERT_STR("TAC:crossing,WEN:crossing", summary(lanes.outbound));
  ASSERT_STR("07:55 08:31~", times(lanes.outbound));
  TEST_ASSERT_EQUAL_STRING_MESSAGE("", summary(lanes.inbound).c_str(), "nobody heading to Bainbridge");
  ASSERT_STR("- -", times(lanes.inbound));
}

void test_scene6_next_boat_not_here_yet_once_the_lane_is_free() {
  Run r;
  r.now = at(8, 50);
  r.vessels = {docked(37, 7, 3, at(9, 0), at(8, 49))};
  r.legs = legsOf({{3, 7, {{at(9, 35), 37}}}, {7, 3, {{at(9, 0), 37}}}});
  Lanes lanes = r.build();
  ASSERT_STR("WEN:notHere", summary(lanes.outbound));
  ASSERT_STR("09:35~ 10:07~", times(lanes.outbound));
  ASSERT_STR("WEN:docked", summary(lanes.inbound));
}

void test_scene6_not_here_waits_while_a_boat_is_crossing() {
  Run r;
  r.now = at(8, 20);
  r.vessels = {crossing(37, 3, 7, at(8, 2), at(8, 37), 0.5, r.now), docked(32, 7, 3, at(8, 30), r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 2), 37}, {at(9, 10), 32}}}, {7, 3, {{at(8, 30), 32}, {at(8, 50), 37}}}});
  ASSERT_STR("WEN:crossing", summary(r.build().outbound));
}

// Scene 7 in MMM-WaStateFerry (a triangle route, where the inbound lane starts at the boat's real
// origin) doesn't apply: only boats on the configured route show
void test_boats_off_the_configured_route_never_show() {
  Run r;
  r.now = at(8, 25);
  r.dep = 9;
  r.arr = 22;
  r.vessels = {docked(1, 9, 22, at(8, 40), r.now), crossing(19, 20, 9, at(8, 15), at(8, 36), 0.5, r.now),
               crossing(15, 22, 9, at(8, 20), at(8, 50), 0.2, r.now), docked(38, 20, 9, at(8, 45), r.now)};
  r.legs = legsOf({{9, 22, {{at(8, 40), 1}, {at(9, 10), 19}, {at(9, 30), 15}, {at(9, 50), 38}}},
                   {9, 20, {{at(9, 50), 1}}},
                   {20, 9, {{at(8, 15), 19}, {at(8, 45), 38}}},
                   {22, 9, {{at(8, 20), 15}}}});
  Lanes lanes = r.build();
  ASSERT_STR("CAT:docked", summary(lanes.outbound));
  ASSERT_STR("08:40~ 08:55~", times(lanes.outbound));
  ASSERT_STR("VAI", lanes.inbound.from.abbr);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TerminalKind::Arriving), static_cast<int>(lanes.inbound.from.kind));
  ASSERT_STR("FAU", lanes.inbound.to.abbr);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("ISS:crossing", summary(lanes.inbound).c_str(), "KIT and YAK come from Southworth, off the route");
}

void test_via_sailings_do_not_count_for_the_lanes() {
  Run r;
  r.now = at(8, 25);
  r.dep = 9;
  r.arr = 22;
  r.vessels = {crossing(19, 22, 9, at(8, 15), at(8, 36), 0.5, r.now), docked(1, 9, 20, at(8, 40), r.now)};
  r.legs = legsOf({{9, 22, {{at(8, 40), 1, true}, {at(9, 10), 19, true}}}, {9, 20, {{at(8, 40), 1}, {at(9, 10), 19}}}, {22, 9, {{at(8, 15), 19}}}});
  Lanes lanes = r.build();
  TEST_ASSERT_EQUAL_STRING_MESSAGE("", summary(lanes.outbound).c_str(), "CAT goes to Southworth first");
  TEST_ASSERT_EQUAL_STRING_MESSAGE("", summary(lanes.inbound).c_str(), "KIT's next sailing from Fauntleroy goes via Southworth");
}

void test_canceled_sailings_are_skipped_flagged_or_removed() {
  Run flagged;
  flagged.now = at(8, 40);
  flagged.legs = legsOf({{3, 7, {{at(8, 45), 37}, {at(9, 25), 37}}}, {7, 3, {}}});
  flagged.vessels = {docked(37, 3, 7, at(8, 45), flagged.now)};
  flagged.canceled = {at(8, 45)};
  ASSERT_STR("09:25~ 09:57~", times(flagged.build().outbound));

  Run removed;
  removed.now = at(8, 40);
  removed.legs = legsOf({{3, 7, {{at(9, 25), 37}}}, {7, 3, {}}});
  removed.vessels = {docked(37, 3, 7, at(8, 45), removed.now)};
  ASSERT_STR("09:25~ 09:57~", times(removed.build().outbound));
}

void test_out_of_service_boats_never_show() {
  Run r;
  r.now = at(8, 20);
  VesselLocation v = crossing(37, 3, 7, at(8, 2), at(8, 37), 0.5, r.now);
  v.inService = false;
  r.vessels = {v};
  r.legs = legsOf({{3, 7, {{at(8, 2), 37}}}, {7, 3, {}}});
  ASSERT_STR("", summary(r.build().outbound));
}

void test_overnight_next_boat_from_tomorrows_schedule_and_stale_feed_sailing_ignored() {
  Run r;
  r.now = at(1, 30) + 24 * 60 * MIN;  // 1:30 AM on Dec 10
  r.legs[leg(3, 7)].today = std::vector<LegSailing>{{at(0, 55) + 24 * 60 * MIN, 37, false}};
  r.legs[leg(3, 7)].tomorrow = std::vector<LegSailing>{{at(4, 45) + 24 * 60 * MIN, 37, false}};
  r.legs[leg(7, 3)].today = std::vector<LegSailing>{};
  r.legs[leg(7, 3)].tomorrow = std::vector<LegSailing>{};
  r.vessels = {docked(37, 3, 7, at(23, 55), r.now)};
  Lanes lanes = r.build();
  ASSERT_STR("WEN:docked", summary(lanes.outbound));
  ASSERT_STR("04:45~ 05:17~", times(lanes.outbound));
}

void test_empty_lanes_and_inbound_runs_from_the_arriving_terminal() {
  Run r;
  r.now = at(8, 0);
  r.legs = legsOf({{3, 7, {}}, {7, 3, {}}});
  Lanes lanes = r.build();
  TEST_ASSERT_EQUAL_size_t(0, lanes.outbound.boats.size());
  ASSERT_STR("- -", times(lanes.outbound));
  TEST_ASSERT_EQUAL_INT(7, lanes.inbound.from.terminalId);
  TEST_ASSERT_EQUAL_INT(3, lanes.inbound.to.terminalId);
}

void test_a_leg_without_a_track_uses_elapsed_time() {
  Run r;
  r.now = at(8, 19);
  r.trackSet = {};
  r.vessels = {crossing(37, 3, 7, at(8, 2), at(8, 36), 0.9, r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 2), 37}}}, {7, 3, {}}});
  Lanes lanes = r.build();
  TEST_ASSERT_NULL(lanes.outbound.track);
  TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-9, 0.5, lanes.outbound.boats[0].fix.timeShare, "17 of 34 minutes");
}

void test_names_fall_back_to_vessel_name_and_terminal_name_or_id() {
  Run r;
  r.now = at(8, 20);
  r.ref = ReferenceData{};
  r.ref.terminals = {{3, "Bainbridge Island", 0, 0, ""}};
  r.vessels = {crossing(37, 3, 7, at(8, 2), at(8, 37), 0.5, r.now)};
  r.legs = legsOf({{3, 7, {{at(8, 2), 37}}}, {7, 3, {}}});
  Lanes lanes = r.build();
  ASSERT_STR("Vessel 37", lanes.outbound.boats[0].abbr);
  ASSERT_STR("Bainbridge Island", lanes.outbound.from.abbr);
  ASSERT_STR("7", lanes.outbound.to.abbr);
}

void test_unavailable_lanes_have_terminals_only() {
  Lanes lanes = unavailableLanes(7, 3, reference());
  TEST_ASSERT_TRUE(lanes.outbound.unavailable && lanes.inbound.unavailable);
  ASSERT_STR("P52", lanes.outbound.from.abbr);
  ASSERT_STR("BBI", lanes.outbound.to.abbr);
  ASSERT_STR("BBI", lanes.inbound.from.abbr);
  ASSERT_STR("P52", lanes.inbound.to.abbr);
  TEST_ASSERT_EQUAL_size_t(0, lanes.outbound.boats.size());
}

// ---------- Route tracks and the lane math ----------

// A straight east-west track along latitude 47.6: three points, the middle one 40% of the way by distance
// but 50% of the way by time (slow start)
const float T_LAT[] = {47.6f, 47.6f, 47.6f};
const float T_LON[] = {-122.5f, -122.46f, -122.4f};
const float T_DIST[] = {0, 0.4f, 1};
const float T_TIME[] = {0, 0.5f, 1};
const RouteTrack TRACK = {1, 2, 3, T_LAT, T_LON, T_DIST, T_TIME, 600000};

void test_snap_on_the_line_interpolates_between_track_points() {
  // Track lists are floats (as built into the firmware): shares agree to about 1e-5
  Snapped s = snap(TRACK, 47.6, -122.48);  // halfway between the first two points
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, 0.2, s.distanceShare);
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, 0.25, s.timeShare);
  TEST_ASSERT_TRUE(s.offMeters < 1);
}

void test_snap_off_the_line_snaps_sideways_and_reports_how_far() {
  Snapped s = snap(TRACK, 47.6045, -122.43);  // ~500 m north of the second segment's middle
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, 0.7, s.distanceShare);
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, 0.75, s.timeShare);
  TEST_ASSERT_TRUE(s.offMeters > 450 && s.offMeters < 550);
}

void test_snap_beyond_either_end_snaps_to_that_end() {
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0, snap(TRACK, 47.6, -122.6).distanceShare);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 1, snap(TRACK, 47.6, -122.3).distanceShare);
}

void test_built_in_tracks_bainbridge_seattle_start_at_0_and_end_at_1() {
  TrackSet built = builtInRouteTracks();
  for (auto [from, to] : {std::pair<int, int>{3, 7}, {7, 3}}) {
    const RouteTrack* real = built.find(from, to);
    TEST_ASSERT_NOT_NULL(real);
    TEST_ASSERT_TRUE(real->typicalMs > 25 * MIN && real->typicalMs < 40 * MIN);
    TEST_ASSERT_TRUE(snap(*real, real->lat[0], real->lon[0]).distanceShare < 0.001);
    TEST_ASSERT_TRUE(snap(*real, real->lat[real->count - 1], real->lon[real->count - 1]).distanceShare > 0.999);
    const Snapped middle = snap(*real, 47.6106, -122.4318);  // mid-Sound, on the usual path
    TEST_ASSERT_TRUE(middle.distanceShare > 0.3 && middle.distanceShare < 0.7);
  }
  TEST_ASSERT_NULL(built.find(7, 4));
}

void test_distance_at_time_converts_and_clamps() {
  TEST_ASSERT_EQUAL_DOUBLE(0, distanceAtTime(&TRACK, 0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.4, distanceAtTime(&TRACK, 0.5));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.2, distanceAtTime(&TRACK, 0.25));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.7, distanceAtTime(&TRACK, 0.75));
  TEST_ASSERT_EQUAL_DOUBLE(1, distanceAtTime(&TRACK, 1));
  TEST_ASSERT_EQUAL_DOUBLE(0, distanceAtTime(&TRACK, -0.2));
  TEST_ASSERT_EQUAL_DOUBLE(1, distanceAtTime(&TRACK, 1.3));
  TEST_ASSERT_EQUAL_DOUBLE(0, distanceAtTime(&TRACK, NAN));
  TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-9, 0.3, distanceAtTime(nullptr, 0.3), "no track: distance = time");
  // Flat runs use their first point
  const float flatTime[] = {0, 0.5f, 0.5f, 1}, flatDist[] = {0, 0.3f, 0.6f, 1};
  const RouteTrack flat = {1, 2, 4, T_LAT, T_LON, flatDist, flatTime, 0};
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.3, distanceAtTime(&flat, 0.5));
}

void test_time_share_now_moves_the_fix_on_capped_at_arrival() {
  LaneFix fix{0.5, 1000000, 600000};
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0.5, timeShareNow(fix, 1000000));
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0.6, timeShareNow(fix, 1000000 + 60000));
  TEST_ASSERT_EQUAL_DOUBLE(1, timeShareNow(fix, 1000000 + 3600000));
  TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-9, 0.5, timeShareNow(fix, 1000000 - 60000), "a clock before the fix doesn't move it back");
  TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-9, 0.5, timeShareNow({0.5, 1000000, 0}, 1000000 + 60000), "no expected time: stays put");
}

void test_share_now_is_the_distance_share_to_draw_at() {
  LaneFix fix{0.25, 0, 600000};
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.2, shareNow(&TRACK, fix, 0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.4, shareNow(&TRACK, fix, 150000));  // time share 0.5
  TEST_ASSERT_EQUAL_DOUBLE(1, shareNow(&TRACK, fix, 10 * 600000));
}

// ---------- Feeds the lanes use ----------

std::string legJson(const std::vector<std::tuple<int64_t, int, std::vector<int>>>& times, const std::vector<std::string>& notes = {}) {
  std::string out = "{\"TerminalCombos\":[{\"Annotations\":[";
  for (size_t i = 0; i < notes.size(); i++) out += (i ? "," : "") + fx::str(notes[i]);
  out += "],\"Times\":[";
  for (size_t i = 0; i < times.size(); i++) {
    const auto& [ms, vessel, indexes] = times[i];
    out += std::string(i ? "," : "") + "{\"DepartingTime\":" + fx::str(fx::wsdot(ms, "-0800")) + ",\"VesselID\":" + std::to_string(vessel) +
           ",\"AnnotationIndexes\":[";
    for (size_t j = 0; j < indexes.size(); j++) out += (j ? "," : "") + std::to_string(indexes[j]);
    out += "]}";
  }
  return out + "]}]}";
}

void test_parse_leg_schedule_sorts_and_marks_via_sailings() {
  const int64_t now = at(10, 0);
  std::vector<LegSailing> list;
  std::string error;
  TEST_ASSERT_TRUE(parseLegSchedule(legJson({{now + 30 * MIN, 19, {0}}, {now + 10 * MIN, 1, {}}}, {"Via Southworth, crossing time 45 minutes."}), list, error));
  TEST_ASSERT_EQUAL_size_t(2, list.size());
  TEST_ASSERT_EQUAL_INT64(now + 10 * MIN, list[0].depMs);
  TEST_ASSERT_EQUAL_INT(1, list[0].vesselId);
  TEST_ASSERT_FALSE(list[0].via);
  TEST_ASSERT_TRUE(list[1].via);
  TEST_ASSERT_TRUE(parseLegSchedule("{\"TerminalCombos\":[]}", list, error));
  TEST_ASSERT_EQUAL_size_t(0, list.size());
  TEST_ASSERT_FALSE(parseLegSchedule("not json", list, error));
}

void test_parse_leg_schedule_other_annotations_are_not_via() {
  std::vector<LegSailing> list;
  std::string error;
  TEST_ASSERT_TRUE(parseLegSchedule(legJson({{at(10, 0), 1, {0, 1}}}, {"Direct route - does not stop at Vashon.", "Limited vehicle load."}), list, error));
  TEST_ASSERT_FALSE(list[0].via);
  TEST_ASSERT_TRUE(parseLegSchedule(legJson({{at(10, 0), 1, {0}}}, {"  VIA Vashon"}), list, error));
  TEST_ASSERT_TRUE(list[0].via);
  TEST_ASSERT_TRUE(parseLegSchedule(legJson({{at(10, 0), 1, {0}}}, {"Viaduct closed"}), list, error));
  TEST_ASSERT_FALSE(list[0].via);
}

void test_parse_vessels_reads_eta_and_position_time_and_terminals_their_abbreviation() {
  std::vector<VesselLocation> vessels;
  std::string error;
  TEST_ASSERT_TRUE(parseVessels(R"([{"VesselID":37,"Eta":"/Date(1796000000000-0800)/","TimeStamp":"/Date(1795999000000-0800)/"},
                                    {"VesselID":32,"Eta":null}])",
                                vessels, error));
  TEST_ASSERT_EQUAL_INT64(1796000000000LL, *vessels[0].eta);
  TEST_ASSERT_EQUAL_INT64(1795999000000LL, *vessels[0].timeStamp);
  TEST_ASSERT_FALSE(vessels[1].eta.has_value());
  std::vector<TerminalLocation> terminals;
  TEST_ASSERT_TRUE(parseTerminalLocations(R"([{"TerminalID":7,"TerminalName":"Seattle","TerminalAbbrev":"P52 ","Latitude":47.6,"Longitude":-122.3}])",
                                          terminals, error));
  ASSERT_STR("P52", terminals[0].abbrev);
}

// ---------- Leg schedules (ported from legSchedules.test.js; the route's two terminals only) ----------

const int64_t NOW = utcMs(2026, 12, 9, 18, 0);  // 10:00 Seattle

void test_next_service_date_today_before_3am_tomorrow_after() {
  ASSERT_STR("2026-12-09", nextServiceDate(utcMs(2026, 12, 9, 9, 30)));  // 01:30 Seattle
  ASSERT_STR("2026-12-10", nextServiceDate(NOW));
}

void test_legs_fetch_only_the_other_direction_and_reuse_the_main_schedule() {
  fx::FakeApi api;
  fx::LogRecorder log;
  api.set("scheduletoday/7/3/false", legJson({{NOW + 20 * MIN, 32, {}}}));
  LegSchedules legs(api.get(), log.get());
  Legs result = legs.update("KEY", 3, 7, legJson({{NOW + 5 * MIN, 37, {}}}), NOW);
  TEST_ASSERT_EQUAL_size_t(1, api.calls.size());
  ASSERT_STR("scheduletoday/7/3/false", api.calls[0]);
  TEST_ASSERT_EQUAL_size_t(2, result.size());
  TEST_ASSERT_EQUAL_INT(37, (*result[leg(3, 7)].today)[0].vesselId);
  TEST_ASSERT_EQUAL_INT(32, (*result[leg(7, 3)].today)[0].vesselId);
}

void test_legs_a_failed_leg_is_empty_with_a_warning_naming_no_url() {
  fx::FakeApi api;
  fx::LogRecorder log;
  api.set("scheduletoday/7/3/false", "x", 400);
  LegSchedules legs(api.get(), log.get());
  Legs result = legs.update("SECRET", 3, 7, legJson({{NOW + 5 * MIN, 37, {}}}), NOW);
  TEST_ASSERT_FALSE(result[leg(7, 3)].today.has_value());
  TEST_ASSERT_TRUE(result[leg(3, 7)].today.has_value());
  TEST_ASSERT_EQUAL_size_t(1, log.warn.size());
  ASSERT_STR("Route lanes: schedule 7-3 not loaded (HTTP 400 on scheduletoday)", log.warn[0]);
}

void test_legs_tomorrow_fetched_once_a_leg_has_no_sailings_left_and_reused() {
  fx::FakeApi api;
  fx::LogRecorder log;
  api.set("scheduletoday/7/3/false", legJson({{NOW + 20 * MIN, 32, {}}}));
  api.set("schedule/2026-12-10/3/7", legJson({{NOW + 19 * 60 * MIN, 37, {}}}));
  LegSchedules legs(api.get(), log.get());
  const std::string main = legJson({{NOW - 30 * MIN, 37, {}}});
  Legs first = legs.update("KEY", 3, 7, main, NOW);
  TEST_ASSERT_EQUAL_INT_MESSAGE(37, (*first[leg(3, 7)].tomorrow)[0].vesselId, "3-7 has nothing left today");
  TEST_ASSERT_FALSE_MESSAGE(first[leg(7, 3)].tomorrow.has_value(), "7-3 still has a sailing today");
  legs.update("KEY", 3, 7, main, NOW + 5 * MIN);
  TEST_ASSERT_EQUAL_INT(1, api.count("schedule/"));
}

void test_legs_tomorrow_failed_fetch_is_tried_again_next_refresh() {
  fx::FakeApi api;
  fx::LogRecorder log;
  api.set("scheduletoday/7/3/false", legJson({{NOW + 20 * MIN, 32, {}}}));
  LegSchedules legs(api.get(), log.get());
  const std::string main = legJson({{NOW - 30 * MIN, 37, {}}});
  Legs first = legs.update("KEY", 3, 7, main, NOW);
  TEST_ASSERT_FALSE(first[leg(3, 7)].tomorrow.has_value());
  ASSERT_STR("Route lanes: tomorrow's schedule 3-7 not loaded (HTTP 404 on schedule)", log.warn[0]);
  api.set("schedule/2026-12-10/3/7", legJson({{NOW + 19 * 60 * MIN, 37, {}}}));
  Legs second = legs.update("KEY", 3, 7, main, NOW + 5 * MIN);
  TEST_ASSERT_EQUAL_size_t(1, second[leg(3, 7)].tomorrow->size());
  TEST_ASSERT_EQUAL_INT(2, api.count("schedule/"));
}

// ---------- On screen (lane_view) ----------

Lane laneWith(std::vector<LaneBoat> boats, const RouteTrack* track = nullptr) {
  Lane lane;
  lane.from = {7, "P52", TerminalKind::Departing};
  lane.to = {3, "BBI", TerminalKind::Arriving};
  lane.track = track;
  lane.boats = std::move(boats);
  return lane;
}

void test_view_geometry_and_terminal_sides() {
  // width 340: squares at 24 and 316, the line between their edges, dock points 28 px further in
  Lane lane = laneWith({});
  lane.fromTime = LaneTime{at(10, 40), false};
  lane.toTime = LaneTime{at(11, 12), true};
  LaneView out = presentLane(lane, true, at(10, 0));
  TEST_ASSERT_EQUAL_DOUBLE(24, out.leftSquareX);
  TEST_ASSERT_EQUAL_DOUBLE(316, out.rightSquareX);
  TEST_ASSERT_EQUAL_DOUBLE(31, out.lineStart);
  TEST_ASSERT_EQUAL_DOUBLE(309, out.lineEnd);
  TEST_ASSERT_FALSE(out.traveledStart.has_value());
  // Seattle (P52) is SEA on the lanes; estimates end in *, actual times have no mark
  ASSERT_STR("SEA", out.left.abbr);
  ASSERT_STR("BBI", out.right.abbr);
  ASSERT_STR("10:40 AM*", out.left.time);
  TEST_ASSERT_FALSE(out.left.actual);
  ASSERT_STR("11:12 AM", out.right.time);
  TEST_ASSERT_TRUE(out.right.actual);

  // Inbound: the departing terminal (the lane's destination) on the left, with the arrival time
  Lane in;
  in.from = {3, "BBI", TerminalKind::Arriving};
  in.to = {7, "P52", TerminalKind::Departing};
  in.fromTime = LaneTime{at(10, 25), false};
  in.toTime = LaneTime{at(10, 57), false};
  LaneView back = presentLane(in, false, at(10, 0));
  ASSERT_STR("SEA", back.left.abbr);
  ASSERT_STR("10:57 AM*", back.left.time);
  ASSERT_STR("BBI", back.right.abbr);
  ASSERT_STR("10:25 AM*", back.right.time);
}

void test_view_boats_positions_fill_and_direction_marks() {
  LaneBoat crossingBoat{37, "WEN", LaneBoatState::Crossing, {0.5, at(10, 0), 30 * MIN}};
  LaneBoat waiting{32, "TAC", LaneBoatState::Docked, {}};
  LaneView out = presentLane(laneWith({crossingBoat, waiting}), true, at(10, 0));
  // Dock points 52 and 288: halfway is 170
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 170, out.boats[0].x);
  TEST_ASSERT_EQUAL_DOUBLE(52, out.boats[1].x);
  TEST_ASSERT_TRUE(out.boats[0].mark == LaneDirectionMark::None);
  TEST_ASSERT_TRUE(out.boats[1].mark == LaneDirectionMark::Right);
  TEST_ASSERT_EQUAL_DOUBLE(67, out.boats[1].markX);
  TEST_ASSERT_EQUAL_DOUBLE(31, *out.traveledStart);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 170, *out.traveledEnd);

  // 6 minutes later (a fifth of the crossing): the boat has moved on
  LaneView later = presentLane(laneWith({crossingBoat}), true, at(10, 6));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 52 + 0.7 * 236, later.boats[0].x);

  // Inbound runs right to left; an arrived boat fills the whole line
  LaneBoat arrived{37, "WEN", LaneBoatState::Arrived, {}};
  LaneBoat notHere{32, "TAC", LaneBoatState::NotHere, {}};
  LaneView in = presentLane(laneWith({arrived, notHere}), false, at(10, 0));
  TEST_ASSERT_EQUAL_DOUBLE(52, in.boats[0].x);
  TEST_ASSERT_EQUAL_DOUBLE(288, in.boats[1].x);
  TEST_ASSERT_TRUE(in.boats[1].dimmed);
  TEST_ASSERT_TRUE(in.boats[1].mark == LaneDirectionMark::Left);
  TEST_ASSERT_EQUAL_DOUBLE(273, in.boats[1].markX);
  TEST_ASSERT_EQUAL_DOUBLE(31, *in.traveledStart);
  TEST_ASSERT_EQUAL_DOUBLE(309, *in.traveledEnd);
}

void test_view_terminal_label_is_sea_only_for_seattle() {
  ASSERT_STR("SEA", laneTerminalLabel({7, "P52", TerminalKind::Departing}));
  ASSERT_STR("SEA", laneTerminalLabel({7, "7", TerminalKind::Departing}));  // before the reference data loads
  ASSERT_STR("BBI", laneTerminalLabel({3, "BBI", TerminalKind::Arriving}));
  ASSERT_STR("EDM", laneTerminalLabel({8, "EDM", TerminalKind::Other}));
}

void test_view_unavailable_lane_shows_na_and_an_empty_one_no_times() {
  Lanes lanes = unavailableLanes(7, 3, reference());
  LaneView out = presentLane(lanes.outbound, true, at(10, 0));
  ASSERT_STR("N/A", out.left.time);
  TEST_ASSERT_FALSE(out.left.actual);
  ASSERT_STR("N/A", out.right.time);
  LaneView empty = presentLane(laneWith({}), true, at(10, 0));
  ASSERT_STR("", empty.left.time);
  ASSERT_STR("", empty.right.time);
}

void test_view_custom_dock_inset() {
  LaneGeometry g;
  g.dockInset = 34;
  LaneView out = presentLane(laneWith({{32, "TAC", LaneBoatState::Docked, {}}}), true, at(10, 0), g);
  TEST_ASSERT_EQUAL_DOUBLE(58, out.boats[0].x);
}

// ---------- In the refresh cycle ----------

struct Monitor {
  fx::FakeApi api;
  fx::FakeClock clock;
  fx::LogRecorder log;
  FerryService service;
  Monitor(int64_t start) : clock{start}, service(Settings{"SECRET", 7, 3, 5, 5 * MIN}, api.get(), clock.get(), log.get(), tracks().set()) {
    // TAC leaves Seattle next; WEN comes over from Bainbridge for the sailing after
    api.set("scheduletoday/7/3/false", fx::scheduleJson({{start + 20 * MIN, 32}, {start + 50 * MIN, 37}}, "Seattle", "Bainbridge Island"));
    api.set("scheduletoday/3/7/false", legJson({{start + 10 * MIN, 37, {}}}));
    api.set("vessellocations", R"([{"VesselID":32,"VesselName":"Tacoma","InService":true,"AtDock":true,"DepartingTerminalID":7,
                                     "ArrivingTerminalID":3,"ScheduledDeparture":")" + fx::wsdot(start + 20 * MIN) + R"("},
                                    {"VesselID":37,"VesselName":"Wenatchee","InService":true,"AtDock":true,"DepartingTerminalID":3,
                                     "ArrivingTerminalID":7,"ScheduledDeparture":")" + fx::wsdot(start + 10 * MIN) + R"("}])");
    api.set("terminalsailingspace", fx::spaceJson({}, 3));
    api.set("terminallocations", R"([{"TerminalID":7,"TerminalName":"Seattle","TerminalAbbrev":"P52","Latitude":47.6,"Longitude":-122.34},
                                      {"TerminalID":3,"TerminalName":"Bainbridge Island","TerminalAbbrev":"BBI","Latitude":47.62,"Longitude":-122.51}])");
    api.set("vesselbasics", R"([{"VesselID":32,"VesselAbbrev":"TAC","VesselName":"Tacoma"},{"VesselID":37,"VesselAbbrev":"WEN","VesselName":"Wenatchee"}])");
  }
};

void test_service_builds_the_lanes_with_one_extra_request_per_refresh() {
  const int64_t start = at(10, 0);
  Monitor m(start);
  m.service.refresh();
  const FerryState& s = m.service.state();
  TEST_ASSERT_TRUE(s.lanes.has_value());
  ASSERT_STR("TAC:docked", summary(s.lanes->outbound));
  ASSERT_STR("WEN:docked", summary(s.lanes->inbound));
  ASSERT_STR("P52", s.lanes->outbound.from.abbr);
  ASSERT_STR("BBI", s.lanes->outbound.to.abbr);
  TEST_ASSERT_NOT_NULL(s.lanes->outbound.track);
  TEST_ASSERT_EQUAL_INT_MESSAGE(1, m.api.count("scheduletoday/3/7"), "the other direction, once");
  TEST_ASSERT_EQUAL_INT_MESSAGE(1, m.api.count("scheduletoday/7/3"), "the main schedule isn't fetched again");
  m.clock.now = start + 5 * MIN;
  m.service.refresh();
  TEST_ASSERT_EQUAL_INT(2, m.api.count("scheduletoday/3/7"));
  for (const std::string& w : m.log.warn) TEST_ASSERT_TRUE_MESSAGE(w.find("SECRET") == std::string::npos, w.c_str());
}

void test_service_failed_refresh_gives_unavailable_lanes() {
  Monitor m(at(10, 0));
  m.service.refresh();
  m.api.failAll = true;
  m.clock.now = at(10, 5);
  m.service.refresh();
  const FerryState& s = m.service.state();
  TEST_ASSERT_TRUE(s.lastRefreshFailed);
  TEST_ASSERT_TRUE(s.lanes->outbound.unavailable);
  TEST_ASSERT_TRUE(s.lanes->inbound.unavailable);
  ASSERT_STR("P52", s.lanes->outbound.from.abbr);
}

void test_service_failed_leg_still_builds_lanes() {
  Monitor m(at(10, 0));
  m.api.set("scheduletoday/3/7/false", "x", 500);
  m.service.refresh();
  const FerryState& s = m.service.state();
  TEST_ASSERT_FALSE(s.lastRefreshFailed);
  TEST_ASSERT_FALSE(s.lanes->outbound.unavailable);
  ASSERT_STR("TAC:docked", summary(s.lanes->outbound));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_scene1_one_boat_crossing_each_way);
  RUN_TEST(test_scene2_both_boats_loading_estimated_arrival_adds_typical_crossing);
  RUN_TEST(test_scene2_delayed_boat_adds_its_delay_and_a_late_one_leaves_now);
  RUN_TEST(test_scene3_arrived_boat_holds_its_lane_and_is_next_on_the_other);
  RUN_TEST(test_scene3_a_boat_that_leaves_again_ends_its_hold_early);
  RUN_TEST(test_scene4_next_boat_docked_at_departing_terminal_shows_alongside_a_crossing_one);
  RUN_TEST(test_scene5_late_boat_two_boats_crossing_one_lane);
  RUN_TEST(test_scene6_next_boat_not_here_yet_once_the_lane_is_free);
  RUN_TEST(test_scene6_not_here_waits_while_a_boat_is_crossing);
  RUN_TEST(test_boats_off_the_configured_route_never_show);
  RUN_TEST(test_via_sailings_do_not_count_for_the_lanes);
  RUN_TEST(test_canceled_sailings_are_skipped_flagged_or_removed);
  RUN_TEST(test_out_of_service_boats_never_show);
  RUN_TEST(test_overnight_next_boat_from_tomorrows_schedule_and_stale_feed_sailing_ignored);
  RUN_TEST(test_empty_lanes_and_inbound_runs_from_the_arriving_terminal);
  RUN_TEST(test_a_leg_without_a_track_uses_elapsed_time);
  RUN_TEST(test_names_fall_back_to_vessel_name_and_terminal_name_or_id);
  RUN_TEST(test_unavailable_lanes_have_terminals_only);
  RUN_TEST(test_snap_on_the_line_interpolates_between_track_points);
  RUN_TEST(test_snap_off_the_line_snaps_sideways_and_reports_how_far);
  RUN_TEST(test_snap_beyond_either_end_snaps_to_that_end);
  RUN_TEST(test_built_in_tracks_bainbridge_seattle_start_at_0_and_end_at_1);
  RUN_TEST(test_distance_at_time_converts_and_clamps);
  RUN_TEST(test_time_share_now_moves_the_fix_on_capped_at_arrival);
  RUN_TEST(test_share_now_is_the_distance_share_to_draw_at);
  RUN_TEST(test_parse_leg_schedule_sorts_and_marks_via_sailings);
  RUN_TEST(test_parse_leg_schedule_other_annotations_are_not_via);
  RUN_TEST(test_parse_vessels_reads_eta_and_position_time_and_terminals_their_abbreviation);
  RUN_TEST(test_next_service_date_today_before_3am_tomorrow_after);
  RUN_TEST(test_legs_fetch_only_the_other_direction_and_reuse_the_main_schedule);
  RUN_TEST(test_legs_a_failed_leg_is_empty_with_a_warning_naming_no_url);
  RUN_TEST(test_legs_tomorrow_fetched_once_a_leg_has_no_sailings_left_and_reused);
  RUN_TEST(test_legs_tomorrow_failed_fetch_is_tried_again_next_refresh);
  RUN_TEST(test_view_geometry_and_terminal_sides);
  RUN_TEST(test_view_boats_positions_fill_and_direction_marks);
  RUN_TEST(test_view_terminal_label_is_sea_only_for_seattle);
  RUN_TEST(test_view_unavailable_lane_shows_na_and_an_empty_one_no_times);
  RUN_TEST(test_view_custom_dock_inset);
  RUN_TEST(test_service_builds_the_lanes_with_one_extra_request_per_refresh);
  RUN_TEST(test_service_failed_refresh_gives_unavailable_lanes);
  RUN_TEST(test_service_failed_leg_still_builds_lanes);
  return UNITY_END();
}

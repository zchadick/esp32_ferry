// Departed sailings, space counts, cancellations (ported from MMM-WaStateFerry tests/sailings.test.js)
// and per-vessel delays (tests/delays.test.js). Hand-made API responses and a settable clock; no network.
#include <unity.h>

#include <algorithm>

#include "../fixtures.h"
#include "ferry_service.h"
#include "sailings.h"

using namespace ferry;
using fx::MIN;

void setUp() {}
void tearDown() {}

// Times on 2026-10-23 (Pacific daylight time)
int64_t at(int h, int m) { return utcMs(2026, 10, 23, h + 7, m); }

// ---------- Through the refresh cycle (like sailings.test.js's fetchAt) ----------

struct Monitor {
  fx::FakeApi api;
  fx::FakeClock clock;
  FerryService service;
  explicit Monitor(int maxSailings = 5)
      : service(Settings{"test", 3, 7, maxSailings, 5 * MIN}, api.get(), clock.get(), [](LogLevel, const std::string&) {}) {}

  // One refresh at `now` with the given responses; returns the rows for the screen
  const std::vector<SailingRow>& fetchAt(int64_t now, const std::vector<fx::S>& sailings, const std::vector<fx::V>& vessels = {},
                                         const std::vector<fx::Sp>& space = {}) {
    clock.now = now;
    api.set("scheduletoday", fx::scheduleJson(sailings));
    api.set("vessellocations", fx::vesselsJson(vessels));
    api.set("terminalsailingspace", fx::spaceJson(space));
    service.refresh();
    TEST_ASSERT_FALSE_MESSAGE(service.state().lastRefreshFailed, service.state().error.c_str());
    return service.state().sailings;
  }
};

// The row whose scheduled departure reads `time` in Seattle (e.g. "9:40 AM")
const SailingRow& row(const std::vector<SailingRow>& rows, const char* time) {
  auto it = std::find_if(rows.begin(), rows.end(), [&](const SailingRow& r) { return formatSeattleTime(r.departingTimestamp) == time; });
  if (it == rows.end()) TEST_FAIL_MESSAGE(time);
  return *it;
}

std::string departedTimes(const std::vector<SailingRow>& rows) {
  std::string out;
  for (const SailingRow& r : rows) {
    if (r.hasDeparted) out += (out.empty() ? "" : ", ") + formatSeattleTime(r.departingTimestamp);
  }
  return out;
}

const std::vector<fx::S> DAY = {{at(9, 40), 25},  {at(10, 25), 37}, {at(11, 30), 25}, {at(12, 20), 37},
                                {at(13, 15), 25}, {at(14, 5), 25},  {at(15, 0), 37}};

void test_boat_underway_shows_real_departure_time() {
  Monitor m;
  auto& rows = m.fetchAt(at(9, 50), DAY, {{25, false, 3, at(9, 40), at(9, 43)}});
  const SailingRow& r = row(rows, "9:40 AM");
  TEST_ASSERT_TRUE(r.hasDeparted);
  TEST_ASSERT_EQUAL_STRING("9:43 AM", formatSeattleTime(r.departedTimestamp).c_str());
}

void test_real_departure_time_remembered_after_boat_docks() {
  Monitor m;
  m.fetchAt(at(9, 50), DAY, {{25, false, 3, at(9, 40), at(9, 43)}});
  // Later: Puyallup is docked in Seattle, waiting for a Seattle departure (not on this route)
  auto& rows = m.fetchAt(at(10, 20), DAY, {{25, true, 7, at(10, 35)}});
  TEST_ASSERT_EQUAL_STRING("9:43 AM", formatSeattleTime(row(rows, "9:40 AM").departedTimestamp).c_str());
}

void test_different_vessel_with_same_scheduled_time_not_matched() {
  Monitor m;
  // Wenatchee leaves Seattle at a scheduled 2:05 PM; this route's 2:05 PM is Puyallup's
  auto& rows = m.fetchAt(at(14, 20), DAY, {{37, false, 7, at(14, 5), at(14, 7)}});
  const SailingRow& r = row(rows, "2:05 PM");
  TEST_ASSERT_TRUE_MESSAGE(r.hasDeparted, "departed by estimate (no real data for Puyallup)");
  TEST_ASSERT_EQUAL_STRING_MESSAGE("2:05 PM", formatSeattleTime(r.departedTimestamp).c_str(), "must not use Wenatchee's 2:07 PM");
}

void test_late_boat_still_at_dock_stays_upcoming() {
  Monitor m;
  // 2:05 PM sailing, now 2:12 PM, Puyallup still docked at Bainbridge waiting to run it
  auto& rows = m.fetchAt(at(14, 12), DAY, {{25, true, 3, at(14, 5)}});
  TEST_ASSERT_FALSE(row(rows, "2:05 PM").hasDeparted);
}

void test_departed_sailing_keeps_last_space_count() {
  Monitor m;
  m.fetchAt(at(9, 38), DAY, {{25, true, 3, at(9, 40)}}, {{at(9, 40), 75}, {at(10, 25), 190}});
  // The space feed has dropped 9:40; the boat is underway
  auto& rows = m.fetchAt(at(9, 50), DAY, {{25, false, 3, at(9, 40), at(9, 42)}}, {{at(10, 25), 180}});
  const SailingRow& r = row(rows, "9:40 AM");
  TEST_ASSERT_TRUE(r.hasDeparted);
  TEST_ASSERT_EQUAL_INT(75, *r.driveUpSpaceCount);
  TEST_ASSERT_EQUAL_INT(197, *r.maxSpaceCount);
  TEST_ASSERT_EQUAL_INT_MESSAGE(180, *row(rows, "10:25 AM").driveUpSpaceCount, "upcoming uses the live count");
}

void test_shows_every_departure_in_last_30_minutes_else_most_recent() {
  {
    Monitor m;
    auto& rows = m.fetchAt(at(10, 25), {{at(10, 0), 25}, {at(10, 20), 37}, {at(11, 0), 25}});
    TEST_ASSERT_EQUAL_STRING("10:00 AM, 10:20 AM", departedTimes(rows).c_str());
  }
  {
    // 9:40 left 60 min ago, 10:25 left 15 min ago: only 10:25 is in the window
    Monitor m;
    TEST_ASSERT_EQUAL_STRING("10:25 AM", departedTimes(m.fetchAt(at(10, 40), DAY)).c_str());
  }
  {
    // Nothing in the last 30 minutes: still show the single most recent departure
    Monitor m;
    TEST_ASSERT_EQUAL_STRING("10:25 AM", departedTimes(m.fetchAt(at(11, 10), DAY)).c_str());
  }
}

void test_departed_rows_dont_count_toward_max_sailings() {
  Monitor m(2);
  auto& rows = m.fetchAt(at(10, 40), DAY);
  TEST_ASSERT_EQUAL_INT(1, std::count_if(rows.begin(), rows.end(), [](const SailingRow& r) { return r.hasDeparted; }));
  TEST_ASSERT_EQUAL_INT(2, std::count_if(rows.begin(), rows.end(), [](const SailingRow& r) { return !r.hasDeparted; }));
  TEST_ASSERT_TRUE_MESSAGE(rows[0].hasDeparted, "departed rows come first");
}

void test_cancelled_sailings_show_are_remembered_and_count_as_most_recent_departure() {
  Monitor m;
  auto rows = m.fetchAt(at(11, 0), DAY, {}, {{at(11, 30), 197, true}, {at(12, 20), 150}});
  {
    const SailingRow& r = row(rows, "11:30 AM");
    TEST_ASSERT_TRUE(r.isCancelled);
    TEST_ASSERT_FALSE_MESSAGE(r.hasDeparted, "upcoming until its scheduled time");
    TEST_ASSERT_FALSE_MESSAGE(r.driveUpSpaceCount.has_value(), "spaces N/A");
  }
  // The space feed has dropped 11:30; the cancellation is remembered and it is now the latest "departure"
  rows = m.fetchAt(at(11, 40), DAY, {}, {{at(12, 20), 140}});
  const SailingRow& r = row(rows, "11:30 AM");
  TEST_ASSERT_TRUE(r.isCancelled);
  TEST_ASSERT_TRUE(r.hasDeparted);
  TEST_ASSERT_EQUAL_STRING("11:30 AM", departedTimes(rows).c_str());
}

void test_after_restart_departures_fall_back_to_estimate() {
  Monitor m;
  auto& rows = m.fetchAt(at(10, 40), DAY);
  const SailingRow& r = row(rows, "10:25 AM");
  TEST_ASSERT_TRUE(r.hasDeparted);
  TEST_ASSERT_EQUAL_STRING("10:25 AM", formatSeattleTime(r.departedTimestamp).c_str());
  TEST_ASSERT_FALSE(r.driveUpSpaceCount.has_value());
}

// ---------- Delays, through buildSailings directly (like delays.test.js) ----------

int64_t day1(int h, int m) { return utcMs(2026, 10, 23, h + 7, m); }
int64_t day2(int h, int m) { return utcMs(2026, 10, 24, h + 7, m); }

struct State {
  DelayTracker delays;
  SailingMemory memory;
};

VesselLocation underway(int id, int64_t scheduled, int64_t left) {
  VesselLocation v;
  v.vesselId = id;
  v.scheduledDeparture = scheduled;
  v.leftDock = left;
  return v;
}
VesselLocation docked(int id) {
  VesselLocation v;
  v.vesselId = id;
  v.atDock = true;
  return v;
}

std::vector<SailingRow> build(State& state, int64_t now, const std::vector<fx::S>& sailings, const std::vector<VesselLocation>& vessels) {
  Schedule schedule;
  schedule.departingTerminalName = "Bainbridge Island";
  schedule.arrivingTerminalName = "Seattle";
  for (const fx::S& s : sailings) schedule.sailings.push_back({s.at, s.vessel, fx::vesselName(s.vessel)});
  BuildInput in;
  in.schedule = &schedule;
  in.vessels = &vessels;
  in.departingTerminalId = 3;
  in.arrivingTerminalId = 7;
  in.now = now;
  return buildSailings(in, state.delays, state.memory).sailings;
}

const SailingRow& rowAt(const std::vector<SailingRow>& rows, int64_t ms) {
  auto it = std::find_if(rows.begin(), rows.end(), [&](const SailingRow& r) { return r.departingTimestamp == ms; });
  if (it == rows.end()) TEST_FAIL_MESSAGE("no row at that time");
  return *it;
}

const std::vector<fx::S> EVENING = {{day1(21, 0), 25}, {day1(22, 0), 37}, {day1(23, 30), 25}};
const std::vector<fx::S> MORNING = {{day2(5, 20), 25}, {day2(6, 20), 37}, {day2(7, 5), 25}};

void test_delay_added_to_later_sailings_same_day() {
  State state;
  auto rows = build(state, day1(21, 20), EVENING, {underway(25, day1(21, 0), day1(21, 12))});
  const SailingRow& later = rowAt(rows, day1(23, 30));
  TEST_ASSERT_EQUAL_INT(12, later.delayMinutes);
  TEST_ASSERT_EQUAL_INT64(day1(23, 42), later.estDeptTimestamp);
}

void test_last_nights_delay_not_applied_to_morning() {
  State state;
  build(state, day1(21, 20), EVENING, {underway(25, day1(21, 0), day1(21, 12))});
  // Next morning: the schedule has moved to a new day and the boats are still docked
  auto rows = build(state, day2(5, 0), MORNING, {docked(25), docked(37)});
  const SailingRow& first = rowAt(rows, day2(5, 20));
  TEST_ASSERT_EQUAL_INT(0, first.delayMinutes);
  TEST_ASSERT_EQUAL_INT64(day2(5, 20), first.estDeptTimestamp);
}

void test_delays_cleared_after_days_last_sailing() {
  State state;
  // 11:30 PM sailing left 12 min late; after it departs, every sailing of the day is gone
  build(state, day1(23, 50), EVENING, {underway(25, day1(23, 30), day1(23, 42))});
  TEST_ASSERT_EQUAL_INT64(0, state.delays.delayMs(25));
}

void test_crossing_from_before_clear_not_recorded_again() {
  State state;
  build(state, day1(23, 50), EVENING, {underway(25, day1(23, 30), day1(23, 42))});
  // Five minutes later the same boat is still crossing with the same LeftDock
  build(state, day1(23, 55), EVENING, {underway(25, day1(23, 30), day1(23, 42))});
  TEST_ASSERT_EQUAL_INT64(0, state.delays.delayMs(25));
}

void test_next_days_first_crossing_records_fresh_delay() {
  State state;
  build(state, day1(23, 50), EVENING, {underway(25, day1(23, 30), day1(23, 42))});
  build(state, day2(5, 0), MORNING, {docked(25), docked(37)});
  auto rows = build(state, day2(5, 30), MORNING, {underway(25, day2(5, 20), day2(5, 24))});
  TEST_ASSERT_EQUAL_INT64(4 * MIN, state.delays.delayMs(25));
  TEST_ASSERT_EQUAL_INT(4, rowAt(rows, day2(7, 5)).delayMinutes);
}

void test_crossing_underway_on_first_refresh_of_new_day_is_recorded() {
  State state;
  build(state, day1(21, 20), EVENING, {underway(25, day1(21, 0), day1(21, 12))});
  // The first refresh of the morning happens while the 5:20 boat is already crossing (left 5:24)
  auto rows = build(state, day2(5, 30), MORNING, {underway(25, day2(5, 20), day2(5, 24))});
  TEST_ASSERT_EQUAL_INT64(4 * MIN, state.delays.delayMs(25));
  TEST_ASSERT_EQUAL_INT(4, rowAt(rows, day2(7, 5)).delayMinutes);
}

void test_last_nights_crossing_still_underway_at_new_schedule_is_ignored() {
  State state;
  build(state, day1(23, 50), EVENING, {underway(25, day1(23, 30), day1(23, 42))});
  // Just after midnight the schedule has moved to the new day, but the 11:30 PM boat is still crossing
  auto rows = build(state, day2(0, 5), MORNING, {underway(25, day1(23, 30), day1(23, 42))});
  TEST_ASSERT_EQUAL_INT(0, rowAt(rows, day2(5, 20)).delayMinutes);
}

void test_delay_falls_back_to_nearest_sailing_without_scheduled_departure() {
  State state;
  // The live feed item has no ScheduledDeparture: matched to Puyallup's 9:00 PM sailing (left 9:07)
  VesselLocation v = underway(25, 0, day1(21, 7));
  v.scheduledDeparture.reset();
  auto rows = build(state, day1(21, 20), EVENING, {v});
  TEST_ASSERT_EQUAL_INT(7, rowAt(rows, day1(23, 30)).delayMinutes);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_boat_underway_shows_real_departure_time);
  RUN_TEST(test_real_departure_time_remembered_after_boat_docks);
  RUN_TEST(test_different_vessel_with_same_scheduled_time_not_matched);
  RUN_TEST(test_late_boat_still_at_dock_stays_upcoming);
  RUN_TEST(test_departed_sailing_keeps_last_space_count);
  RUN_TEST(test_shows_every_departure_in_last_30_minutes_else_most_recent);
  RUN_TEST(test_departed_rows_dont_count_toward_max_sailings);
  RUN_TEST(test_cancelled_sailings_show_are_remembered_and_count_as_most_recent_departure);
  RUN_TEST(test_after_restart_departures_fall_back_to_estimate);
  RUN_TEST(test_delay_added_to_later_sailings_same_day);
  RUN_TEST(test_last_nights_delay_not_applied_to_morning);
  RUN_TEST(test_delays_cleared_after_days_last_sailing);
  RUN_TEST(test_crossing_from_before_clear_not_recorded_again);
  RUN_TEST(test_next_days_first_crossing_records_fresh_delay);
  RUN_TEST(test_crossing_underway_on_first_refresh_of_new_day_is_recorded);
  RUN_TEST(test_last_nights_crossing_still_underway_at_new_schedule_is_ignored);
  RUN_TEST(test_delay_falls_back_to_nearest_sailing_without_scheduled_departure);
  return UNITY_END();
}

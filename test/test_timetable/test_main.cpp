// Cancellations from the season's timetable: sailings WSF removed from today's schedule show as
// cancelled (ported from MMM-WaStateFerry tests/timetable.test.js). Stand-in timetables shaped like
// WSF's `sailings` response; no network.
#include <unity.h>

#include <algorithm>
#include <cstring>

#include "../fixtures.h"
#include "sailings.h"
#include "timetable.h"

using namespace ferry;
using fx::MIN;

void setUp() {}
void tearDown() {}

// Saturday 2026-10-31 (PDT, UTC-7) and Sunday 2026-11-01 (daylight time ends at 2 AM: PST from then on)
int64_t sat(int h, int m) { return utcMs(2026, 10, 31, h + 7, m); }

// Timetable times are times of day on 1900-01-01, in Pacific standard time
std::string tod(int h, int m) { return fx::wsdot(utcMs(1900, 1, 1, h + 8, m), "-0800"); }

struct Range {
  int64_t from, thru;
};
const Range FALL = {utcMs(2026, 9, 20, 7, 0), utcMs(2026, 12, 26, 7, 0)};

std::string group(const char* dayOps, const std::vector<std::pair<int, int>>& times, int terminal = 3, Range range = FALL,
                  int vessel = 37) {
  std::string journeys = fx::jsonArray(times, [&](const std::pair<int, int>& t) {
    return "{\"VesselID\":" + std::to_string(vessel) + ",\"VesselName\":" + fx::str(fx::vesselName(vessel)) +
           ",\"TerminalTimes\":[{\"TerminalID\":" + std::to_string(terminal) + ",\"Time\":" + fx::str(tod(t.first, t.second)) +
           ",\"DepArrIndicator\":1,\"IsNA\":false}]}";
  });
  return std::string("{\"DayOpDescription\":") + fx::str(dayOps) + ",\"ActiveDateRanges\":[{\"DateFrom\":" + fx::str(fx::wsdot(range.from)) +
         ",\"DateThru\":" + fx::str(fx::wsdot(range.thru)) + "}],\"Journs\":" + journeys + "}";
}

const std::vector<std::pair<int, int>> WEEKDAY = {{4, 45}, {5, 20}, {6, 20}, {7, 5}, {16, 45}, {22, 0}};
// The last two are after midnight
const std::vector<std::pair<int, int>> WEEKEND = {{5, 20}, {7, 5}, {7, 55}, {16, 40}, {18, 30}, {0, 0}, {1, 25}};

std::string groupsJson(const std::vector<std::string>& extraFirst = {}) {
  std::vector<std::string> all = extraFirst;
  all.push_back(group("Monday through Friday", WEEKDAY));
  all.push_back(group("Saturday, Sunday and Holidays", WEEKEND));
  all.push_back(group("Monday through Friday", {{5, 30}}, 7));
  return fx::jsonArray(all, [](const std::string& g) { return g; });
}

std::vector<TimetableGroup> parsed(const std::string& json) {
  std::vector<TimetableGroup> groups;
  std::string error;
  TEST_ASSERT_TRUE_MESSAGE(parseTimetable(json, groups, error), error.c_str());
  return groups;
}

std::vector<int64_t> satWeekend() { return {sat(5, 20), sat(7, 5), sat(7, 55), sat(16, 40), sat(18, 30), sat(24, 0), sat(25, 25)}; }

std::vector<int64_t> without(std::vector<int64_t> times, std::initializer_list<int64_t> removed) {
  for (int64_t r : removed) times.erase(std::remove(times.begin(), times.end(), r), times.end());
  return times;
}

std::vector<int64_t> timesOf(const std::vector<ExpectedSailing>& expected) {
  std::vector<int64_t> out;
  for (const ExpectedSailing& s : expected) out.push_back(s.scheduledMs);
  return out;
}

void assertTimes(const std::vector<int64_t>& expected, const std::vector<int64_t>& actual, const char* message = nullptr) {
  TEST_ASSERT_EQUAL_size_t_MESSAGE(expected.size(), actual.size(), message);
  TEST_ASSERT_EQUAL_INT64_ARRAY_MESSAGE(expected.data(), actual.data(), expected.size(), message);
}

// ---------- Which timetable applies, and its times ----------

void test_picks_timetable_closest_to_todays_schedule() {
  auto expected = expectedSailings(parsed(groupsJson()), 3, "2026-10-31", without(satWeekend(), {sat(16, 40)}));
  TEST_ASSERT_TRUE(expected.has_value());
  assertTimes(satWeekend(), timesOf(*expected));
  TEST_ASSERT_EQUAL_STRING("Wenatchee", (*expected)[0].vesselName.c_str());
}

void test_holiday_on_weekday_uses_whichever_timetable_matches() {
  // Thursday 2026-11-26 (PST) running the weekend timetable
  auto thu = [](int h, int m) { return utcMs(2026, 11, 26, h + 8, m); };
  std::vector<int64_t> scheduled = {thu(5, 20), thu(7, 5), thu(7, 55), thu(16, 40), thu(18, 30), thu(24, 0), thu(25, 25)};
  auto expected = expectedSailings(parsed(groupsJson()), 3, "2026-11-26", scheduled);
  TEST_ASSERT_TRUE(expected.has_value());
  assertTimes(scheduled, timesOf(*expected));
}

void test_after_midnight_sailings_belong_to_service_day_across_end_of_daylight_time() {
  // Sunday 2026-11-01: 5:20 AM is PST; Monday's 12:00 AM and 1:25 AM too
  auto expected = expectedSailings(parsed(groupsJson()), 3, "2026-11-01", {utcMs(2026, 11, 1, 13, 20), utcMs(2026, 11, 1, 15, 55)});
  TEST_ASSERT_TRUE(expected.has_value());
  std::vector<int64_t> times = timesOf(*expected);
  TEST_ASSERT_EQUAL_INT64_MESSAGE(utcMs(2026, 11, 1, 13, 20), times.front(), "5:20 AM PST");
  TEST_ASSERT_EQUAL_INT64_MESSAGE(utcMs(2026, 11, 2, 8, 0), times[times.size() - 2], "12:00 AM Monday");
  TEST_ASSERT_EQUAL_INT64_MESSAGE(utcMs(2026, 11, 2, 9, 25), times.back(), "1:25 AM Monday");
  TEST_ASSERT_EQUAL_INT64_MESSAGE(sat(5, 20), seattleMs("2026-10-31", 5 * 60 + 20), "5:20 AM PDT the day before");
}

void test_variant_without_extras_wins() {
  // Two variants both contain today's schedule (e.g. 2-boat and 3-boat): the one without extras wins
  auto threeBoat = WEEKEND;
  threeBoat.push_back({9, 0});
  threeBoat.push_back({11, 0});
  auto expected = expectedSailings(parsed(groupsJson({group("Saturday, Sunday and Holidays", threeBoat)})), 3, "2026-10-31", satWeekend());
  TEST_ASSERT_TRUE(expected.has_value());
  assertTimes(satWeekend(), timesOf(*expected), "no extra sailings called cancelled");
}

void test_sailing_in_repeated_hour_matches_wsf_timestamp() {
  // Saturday's 1:25 AM sailing is on Sunday morning, which has 1:25 AM twice; WSF uses standard time
  std::vector<int64_t> scheduled = satWeekend();
  std::replace(scheduled.begin(), scheduled.end(), sat(25, 25), utcMs(2026, 11, 1, 9, 25));
  auto expected = expectedSailings(parsed(groupsJson()), 3, "2026-10-31", scheduled);
  TEST_ASSERT_TRUE(expected.has_value());
  assertTimes(scheduled, timesOf(*expected), "not reported as removed");
}

void test_no_timetable_when_none_active_or_special_schedule() {
  auto groups = parsed(groupsJson());
  TEST_ASSERT_FALSE_MESSAGE(expectedSailings(groups, 3, "2026-12-30", {utcMs(2026, 12, 30, 13, 20)}).has_value(), "season over");
  // Only 1 of 3 scheduled sailings is in any timetable: a special schedule, so nothing is called removed
  TEST_ASSERT_FALSE(expectedSailings(groups, 3, "2026-10-31", {sat(5, 20), sat(9, 0), sat(11, 0)}).has_value());
}

// ---------- Removed sailings in the sailing list ----------

struct State {
  DelayTracker delays;
  SailingMemory memory;
};

std::vector<SailingRow> build(State& state, int64_t now, const std::vector<int64_t>& times, const std::vector<VesselLocation>& vessels = {}) {
  Schedule schedule;
  for (int64_t ms : times) schedule.sailings.push_back({ms, 37, "Wenatchee"});
  auto expected = expectedSailings(parsed(groupsJson()), 3, "2026-10-31", times);
  BuildInput in;
  in.schedule = &schedule;
  in.vessels = &vessels;
  in.departingTerminalId = 3;
  in.arrivingTerminalId = 7;
  in.maxSailings = 10;
  in.now = now;
  in.expected = expected ? &*expected : nullptr;
  return buildSailings(in, state.delays, state.memory).sailings;
}

const SailingRow& rowAt(const std::vector<SailingRow>& rows, int64_t ms) {
  auto it = std::find_if(rows.begin(), rows.end(), [&](const SailingRow& r) { return r.departingTimestamp == ms; });
  if (it == rows.end()) TEST_FAIL_MESSAGE("no row at that time");
  return *it;
}

VesselLocation puyallup(int fromTerminal, int64_t scheduled, int64_t left) {
  VesselLocation v;
  v.vesselId = 25;
  v.vesselName = "Puyallup";
  v.departingTerminalId = fromTerminal;
  v.scheduledDeparture = scheduled;
  v.leftDock = left;
  return v;
}

void test_removed_sailing_shows_cancelled_right_away_and_normal_if_restored() {
  State state;
  // 2:26 PM: WSF removes the 4:40 and 6:30 PM sailings
  auto rows = build(state, sat(14, 26), without(satWeekend(), {sat(16, 40), sat(18, 30)}));
  TEST_ASSERT_TRUE(rowAt(rows, sat(16, 40)).isCancelled);
  TEST_ASSERT_TRUE(rowAt(rows, sat(18, 30)).isCancelled);
  TEST_ASSERT_FALSE_MESSAGE(rowAt(rows, sat(16, 40)).hasDeparted, "still upcoming, in time order");
  std::vector<int64_t> upcoming;
  for (const SailingRow& r : rows) {
    if (!r.hasDeparted) upcoming.push_back(r.departingTimestamp);
  }
  std::vector<int64_t> all = satWeekend();
  assertTimes(std::vector<int64_t>(all.begin() + 3, all.end()), upcoming);
  // 2:56 PM: restored
  rows = build(state, sat(14, 56), satWeekend());
  TEST_ASSERT_FALSE(rowAt(rows, sat(16, 40)).isCancelled);
  TEST_ASSERT_FALSE(rowAt(rows, sat(18, 30)).isCancelled);
}

void test_removed_sailing_a_boat_still_ran_shows_departed_with_that_boat() {
  State state;
  // The 4:40 PM was removed, but the Puyallup (not the timetable's Wenatchee) left on it at 4:52
  auto rows = build(state, sat(17, 0), without(satWeekend(), {sat(16, 40)}), {puyallup(3, sat(16, 40), sat(16, 52))});
  const SailingRow& r = rowAt(rows, sat(16, 40));
  TEST_ASSERT_FALSE(r.isCancelled);
  TEST_ASSERT_TRUE(r.hasDeparted);
  TEST_ASSERT_EQUAL_INT64(sat(16, 52), r.departedTimestamp);
  TEST_ASSERT_EQUAL_STRING("Puyallup", r.vesselName.c_str());
}

void test_removed_sailing_not_matched_to_boat_from_other_terminal() {
  State state;
  auto rows = build(state, sat(17, 0), without(satWeekend(), {sat(16, 40)}), {puyallup(7, sat(16, 40), sat(16, 41))});
  TEST_ASSERT_TRUE(rowAt(rows, sat(16, 40)).isCancelled);
}

void test_sailing_missing_all_day_shows_cancelled() {
  State state;
  auto rows = build(state, sat(8, 0), without(satWeekend(), {sat(7, 55)}));
  const SailingRow& r = rowAt(rows, sat(7, 55));
  TEST_ASSERT_TRUE(r.isCancelled);
  TEST_ASSERT_TRUE_MESSAGE(r.hasDeparted, "listed as the most recent departure once its time has passed");
}

// ---------- Loading (once per service day) ----------

void stubApi(fx::FakeApi& api, const char* abbrev = "sea-bi") {
  api.set("activeseasons", "[{\"ScheduleID\":198,\"ScheduleStart\":" + fx::str(fx::wsdot(utcMs(2026, 9, 20, 7, 0))) +
                               ",\"ScheduleEnd\":" + fx::str(fx::wsdot(utcMs(2026, 12, 26, 8, 0))) + "}]");
  api.set("routes/", std::string("[{\"RouteID\":5,\"RouteAbbrev\":\"") + abbrev + "\"}]");
  api.set("schedroutes/", "[{\"RouteID\":5,\"SchedRouteID\":2486,\"ContingencyOnly\":false}]");
  api.set("sailings/2486", groupsJson());
}

void test_timetable_loads_once_per_service_day() {
  fx::FakeApi api;
  fx::FakeClock clock{sat(10, 0)};
  fx::LogRecorder log;
  stubApi(api);
  Timetable timetable(api.get(), clock.get(), log.get());

  auto first = timetable.expectedFor("k", 3, 7, satWeekend());
  timetable.expectedFor("k", 3, 7, satWeekend());
  TEST_ASSERT_TRUE(first.has_value());
  TEST_ASSERT_EQUAL_size_t(7, first->size());
  TEST_ASSERT_EQUAL_size_t(4, api.calls.size());
  TEST_ASSERT_EQUAL_STRING("activeseasons", api.calls[0].c_str());
  TEST_ASSERT_EQUAL_STRING("routes/2026-10-31/3/7", api.calls[1].c_str());
  TEST_ASSERT_EQUAL_STRING("schedroutes/198", api.calls[2].c_str());
  TEST_ASSERT_EQUAL_STRING("sailings/2486", api.calls[3].c_str());

  // Next service day: loads again
  timetable.expectedFor("k", 3, 7, {utcMs(2026, 11, 1, 13, 20)});
  TEST_ASSERT_EQUAL_INT(2, api.count("sailings/2486"));
}

void test_multi_stop_routes_dont_use_timetable() {
  fx::FakeApi api;
  fx::FakeClock clock{sat(10, 0)};
  fx::LogRecorder log;
  stubApi(api, "f-v-s");
  Timetable timetable(api.get(), clock.get(), log.get());
  TEST_ASSERT_FALSE(timetable.expectedFor("k", 22, 13, satWeekend()).has_value());
  TEST_ASSERT_FALSE(timetable.expectedFor("k", 22, 13, satWeekend()).has_value());
  TEST_ASSERT_EQUAL_size_t_MESSAGE(2, api.calls.size(), "not retried the same day");
  TEST_ASSERT_EQUAL_size_t(1, log.info.size());
  TEST_ASSERT_NOT_NULL(strstr(log.info[0].c_str(), "multi-stop"));
  TEST_ASSERT_FALSE(timetable.isFailing());
}

void test_failed_load_retried_after_an_hour_not_every_refresh() {
  fx::FakeApi api;
  fx::FakeClock clock{sat(10, 0)};
  fx::LogRecorder log;
  api.failAll = true;
  Timetable timetable(api.get(), clock.get(), log.get());

  TEST_ASSERT_FALSE(timetable.expectedFor("k", 3, 7, satWeekend()).has_value());
  TEST_ASSERT_TRUE(timetable.isFailing());
  clock.now += 5 * MIN;
  timetable.expectedFor("k", 3, 7, satWeekend());
  TEST_ASSERT_EQUAL_size_t(1, api.calls.size());
  TEST_ASSERT_EQUAL_size_t(1, log.warn.size());

  clock.now += TIMETABLE_RETRY_MS;
  api.failAll = false;
  stubApi(api);
  auto expected = timetable.expectedFor("k", 3, 7, satWeekend());
  TEST_ASSERT_TRUE_MESSAGE(expected.has_value(), "loaded on the retry");
  TEST_ASSERT_EQUAL_size_t(7, expected->size());
  TEST_ASSERT_FALSE(timetable.isFailing());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_picks_timetable_closest_to_todays_schedule);
  RUN_TEST(test_holiday_on_weekday_uses_whichever_timetable_matches);
  RUN_TEST(test_after_midnight_sailings_belong_to_service_day_across_end_of_daylight_time);
  RUN_TEST(test_variant_without_extras_wins);
  RUN_TEST(test_sailing_in_repeated_hour_matches_wsf_timestamp);
  RUN_TEST(test_no_timetable_when_none_active_or_special_schedule);
  RUN_TEST(test_removed_sailing_shows_cancelled_right_away_and_normal_if_restored);
  RUN_TEST(test_removed_sailing_a_boat_still_ran_shows_departed_with_that_boat);
  RUN_TEST(test_removed_sailing_not_matched_to_boat_from_other_terminal);
  RUN_TEST(test_sailing_missing_all_day_shows_cancelled);
  RUN_TEST(test_timetable_loads_once_per_service_day);
  RUN_TEST(test_multi_stop_routes_dont_use_timetable);
  RUN_TEST(test_failed_load_retried_after_an_hour_not_every_refresh);
  return UNITY_END();
}

// The refresh cycle: regular and pre-departure refresh timing, keeping the last good data on failure,
// and the timetable reaching the rows (ported from MMM-WaStateFerry tests/refresh.test.js and
// tests/fetching.test.js; the button, multi-page and database parts don't apply here).
#include <unity.h>

#include <algorithm>
#include <cstring>

#include "../fixtures.h"
#include "ferry_service.h"

using namespace ferry;
using fx::MIN;

void setUp() {}
void tearDown() {}

int64_t at(int h, int m) { return utcMs(2026, 10, 23, h + 7, m); }  // Friday, Pacific daylight time

struct Monitor {
  fx::FakeApi api;
  fx::FakeClock clock;
  fx::LogRecorder log;
  FerryService service;

  Monitor(int64_t start, const std::vector<fx::S>& sailings, const std::vector<fx::V>& vessels = {})
      : clock{start}, service(Settings{"test", 3, 7, 5, 5 * MIN}, api.get(), clock.get(), log.get()) {
    api.set("scheduletoday", fx::scheduleJson(sailings));
    api.set("vessellocations", fx::vesselsJson(vessels));
    api.set("terminalsailingspace", fx::spaceJson({}));
  }

  // Advance the clock to `until`, running every refresh that falls due on the way (as the main loop does)
  void runUntil(int64_t until) {
    while (service.nextRefreshAt() <= until) {
      clock.now = std::max(clock.now, service.nextRefreshAt());
      service.refresh();
    }
    clock.now = until;
  }

  int refreshes() const { return api.count("vessellocations"); }
};

void test_first_refresh_is_due_immediately() {
  Monitor m(at(10, 0), {{at(11, 0), 25}});
  TEST_ASSERT_TRUE(m.service.nextRefreshAt() <= at(10, 0));
  m.runUntil(at(10, 0));
  TEST_ASSERT_EQUAL_INT(1, m.refreshes());
  TEST_ASSERT_TRUE(m.service.state().hasData);
  TEST_ASSERT_EQUAL_STRING("Bainbridge Island", m.service.state().departingTerminalName.c_str());
  TEST_ASSERT_EQUAL_INT64(at(10, 0), m.service.state().lastUpdatedMs);
}

void test_regular_refresh_at_update_interval_not_before() {
  Monitor m(at(10, 0), {{at(11, 0), 25}});
  m.runUntil(at(10, 0));
  m.runUntil(at(10, 5) - 1000);
  TEST_ASSERT_EQUAL_INT(1, m.refreshes());
  m.runUntil(at(10, 5));
  TEST_ASSERT_EQUAL_INT(2, m.refreshes());
}

void test_refreshes_one_minute_before_scheduled_departure() {
  // Next sailing 10:03 (on time); the regular 5-minute refresh would come at 10:05
  Monitor m(at(10, 0), {{at(10, 3), 25}, {at(11, 0), 25}});
  m.runUntil(at(10, 0));
  TEST_ASSERT_EQUAL_INT(1, m.refreshes());
  m.runUntil(at(10, 2) - 1000);
  TEST_ASSERT_EQUAL_INT_MESSAGE(1, m.refreshes(), "not yet");
  m.runUntil(at(10, 2));
  TEST_ASSERT_EQUAL_INT_MESSAGE(2, m.refreshes(), "refreshed at 10:02, one minute before 10:03");
}

void test_also_refreshes_one_minute_before_estimated_departure_of_late_boat() {
  // The 10:03 boat is running 8 minutes late (its previous crossing left 8 min after schedule): estimate 10:11
  Monitor m(at(10, 0), {{at(9, 15), 25}, {at(10, 3), 25}, {at(11, 0), 25}}, {{25, false, 3, at(9, 15), at(9, 23)}});
  m.runUntil(at(10, 0));
  m.runUntil(at(10, 2));  // scheduled - 1 min
  TEST_ASSERT_EQUAL_INT(2, m.refreshes());
  m.runUntil(at(10, 7));  // regular timer, 5 min after 10:02
  TEST_ASSERT_EQUAL_INT(3, m.refreshes());
  m.runUntil(at(10, 10));  // estimated (10:11) - 1 min, between regular timers
  TEST_ASSERT_EQUAL_INT(4, m.refreshes());
}

void test_no_extra_refreshes_for_departed_or_far_off_sailings() {
  Monitor m(at(10, 0), {{at(9, 50), 25}, {at(13, 0), 25}});
  // 9:50 has departed (by estimate); 13:00 is far away: only the regular 5-minute timer runs
  m.runUntil(at(10, 15));
  TEST_ASSERT_EQUAL_INT_MESSAGE(4, m.refreshes(), "10:00, 10:05, 10:10, 10:15");
}

void test_no_extra_refresh_for_cancelled_sailing() {
  Monitor m(at(10, 0), {{at(10, 3), 25}, {at(13, 0), 25}});
  m.api.set("terminalsailingspace", fx::spaceJson({{at(10, 3), 197, true}}));
  m.runUntil(at(10, 4));
  TEST_ASSERT_EQUAL_INT_MESSAGE(1, m.refreshes(), "no 10:02 refresh for the canceled 10:03");
}

void test_failed_refresh_keeps_last_good_data() {
  Monitor m(at(10, 0), {{at(11, 0), 25}});
  m.runUntil(at(10, 0));
  m.api.set("scheduletoday", "nope", 500);
  m.runUntil(at(10, 5));
  const FerryState& state = m.service.state();
  TEST_ASSERT_TRUE(state.hasData);
  TEST_ASSERT_TRUE(state.lastRefreshFailed);
  TEST_ASSERT_EQUAL_STRING("HTTP 500 on schedule", state.error.c_str());
  TEST_ASSERT_FALSE(state.lastRefreshNoResponse);
  TEST_ASSERT_EQUAL_size_t(1, state.sailings.size());
  TEST_ASSERT_EQUAL_INT64_MESSAGE(at(10, 0), state.lastUpdatedMs, "time of the rows shown, not of the failed refresh");
  TEST_ASSERT_EQUAL_size_t(1, m.log.error.size());

  // Recovers on the next refresh, still on the regular timer
  m.api.set("scheduletoday", fx::scheduleJson({{at(11, 0), 25}}));
  m.runUntil(at(10, 10));
  TEST_ASSERT_FALSE(m.service.state().lastRefreshFailed);
}

void test_unreachable_api_or_bad_json_is_a_failed_refresh() {
  Monitor m(at(10, 0), {{at(11, 0), 25}});
  m.api.responses["vessellocations"] = HttpResponse{false, 0, ""};
  m.runUntil(at(10, 0));
  TEST_ASSERT_FALSE(m.service.state().hasData);
  TEST_ASSERT_EQUAL_STRING("request failed on vessel locations", m.service.state().error.c_str());
  TEST_ASSERT_TRUE(m.service.state().lastRefreshNoResponse);

  m.api.set("vessellocations", "[{\"VesselID\":");
  m.runUntil(at(10, 5));
  TEST_ASSERT_TRUE(m.service.state().lastRefreshFailed);
  TEST_ASSERT_FALSE_MESSAGE(m.service.state().lastRefreshNoResponse, "a response came, just a bad one");
  TEST_ASSERT_NOT_NULL(strstr(m.service.state().error.c_str(), "invalid JSON"));
}

void test_sailing_space_failure_is_not_a_failed_refresh() {
  Monitor m(at(10, 0), {{at(11, 0), 25}});
  m.api.set("terminalsailingspace", "down", 503);
  m.runUntil(at(10, 0));
  const FerryState& state = m.service.state();
  TEST_ASSERT_FALSE(state.lastRefreshFailed);
  TEST_ASSERT_TRUE(state.spaceFeedFailed);
  TEST_ASSERT_FALSE(state.sailings[0].driveUpSpaceCount.has_value());
  // Logged as a warning (the stand-in API has no timetable, so that's warned about too)
  TEST_ASSERT_TRUE(std::any_of(m.log.warn.begin(), m.log.warn.end(),
                               [](const std::string& w) { return w == "HTTP 503 on sailing space"; }));
}

void test_timetable_loaded_once_and_removed_sailing_reaches_rows_as_cancelled() {
  // Timetable (Friday): 10:30, 11:00, 12:00; WSF's schedule today has dropped 11:00
  Monitor m(at(10, 0), {{at(10, 30), 25}, {at(12, 0), 25}});
  auto tod = [](int h, int min) { return fx::wsdot(utcMs(1900, 1, 1, h + 8, min), "-0800"); };
  std::string journeys;
  for (auto [h, min] : std::vector<std::pair<int, int>>{{10, 30}, {11, 0}, {12, 0}}) {
    journeys += std::string(journeys.empty() ? "" : ",") + "{\"VesselID\":25,\"VesselName\":\"Puyallup\",\"TerminalTimes\":[{\"TerminalID\":3,\"Time\":" +
                fx::str(tod(h, min)) + ",\"DepArrIndicator\":1,\"IsNA\":false}]}";
  }
  std::string season = fx::str(fx::wsdot(utcMs(2026, 9, 20, 7, 0)));
  std::string seasonEnd = fx::str(fx::wsdot(utcMs(2026, 12, 26, 8, 0)));
  m.api.set("activeseasons", "[{\"ScheduleID\":198,\"ScheduleStart\":" + season + ",\"ScheduleEnd\":" + seasonEnd + "}]");
  m.api.set("routes/", "[{\"RouteID\":5,\"RouteAbbrev\":\"sea-bi\"}]");
  m.api.set("schedroutes/", "[{\"RouteID\":5,\"SchedRouteID\":2486,\"ContingencyOnly\":false}]");
  m.api.set("sailings/2486", "[{\"DayOpDescription\":\"Monday through Friday\",\"ActiveDateRanges\":[{\"DateFrom\":" + season +
                                 ",\"DateThru\":" + seasonEnd + "}],\"Journs\":[" + journeys + "]}]");

  m.runUntil(at(10, 5));
  TEST_ASSERT_EQUAL_INT_MESSAGE(1, m.api.count("sailings/2486"), "timetable loaded once");
  TEST_ASSERT_EQUAL_INT(2, m.refreshes());
  const auto& rows = m.service.state().sailings;
  TEST_ASSERT_EQUAL_size_t(3, rows.size());
  TEST_ASSERT_EQUAL_INT64(at(10, 30), rows[0].departingTimestamp);
  TEST_ASSERT_FALSE(rows[0].isCancelled);
  TEST_ASSERT_EQUAL_INT64(at(11, 0), rows[1].departingTimestamp);
  TEST_ASSERT_TRUE(rows[1].isCancelled);
  TEST_ASSERT_EQUAL_INT64(at(12, 0), rows[2].departingTimestamp);
  TEST_ASSERT_FALSE(rows[2].isCancelled);
  TEST_ASSERT_FALSE(m.service.state().timetableFailing);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_refresh_is_due_immediately);
  RUN_TEST(test_regular_refresh_at_update_interval_not_before);
  RUN_TEST(test_refreshes_one_minute_before_scheduled_departure);
  RUN_TEST(test_also_refreshes_one_minute_before_estimated_departure_of_late_boat);
  RUN_TEST(test_no_extra_refreshes_for_departed_or_far_off_sailings);
  RUN_TEST(test_no_extra_refresh_for_cancelled_sailing);
  RUN_TEST(test_failed_refresh_keeps_last_good_data);
  RUN_TEST(test_unreachable_api_or_bad_json_is_a_failed_refresh);
  RUN_TEST(test_sailing_space_failure_is_not_a_failed_refresh);
  RUN_TEST(test_timetable_loaded_once_and_removed_sailing_reaches_rows_as_cancelled);
  return UNITY_END();
}

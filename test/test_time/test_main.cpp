// Seattle time and WSDOT date parsing. These replace JavaScript's Intl time-zone handling, so the
// daylight-time switches are tested directly.
#include <unity.h>

#include "../fixtures.h"
#include "pacific_time.h"
#include "wsdot_date.h"

using namespace ferry;

void setUp() {}
void tearDown() {}

void test_calendar_round_trip() {
  for (int64_t days : {-25567LL, -1LL, 0LL, 365LL, 20750LL, 2932896LL}) {
    int y, m, d;
    civilFromDays(days, y, m, d);
    TEST_ASSERT_EQUAL_INT64(days, daysFromCivil(y, m, d));
  }
  TEST_ASSERT_EQUAL_INT64(0, daysFromCivil(1970, 1, 1));
  TEST_ASSERT_EQUAL_INT64(-25567, daysFromCivil(1900, 1, 1));
}

void test_daylight_time_starts_second_sunday_of_march_at_2am() {
  // 2026-03-08 is the second Sunday; 2 AM PST = 10:00 UTC
  TEST_ASSERT_EQUAL_INT64(-8 * HOUR_MS, seattleOffsetMs(utcMs(2026, 3, 8, 9, 59)));
  TEST_ASSERT_EQUAL_INT64(-7 * HOUR_MS, seattleOffsetMs(utcMs(2026, 3, 8, 10, 0)));
}

void test_daylight_time_ends_first_sunday_of_november_at_2am() {
  // 2026-11-01 is the first Sunday; 2 AM PDT = 09:00 UTC
  TEST_ASSERT_EQUAL_INT64(-7 * HOUR_MS, seattleOffsetMs(utcMs(2026, 11, 1, 8, 59)));
  TEST_ASSERT_EQUAL_INT64(-8 * HOUR_MS, seattleOffsetMs(utcMs(2026, 11, 1, 9, 0)));
  // The repeated hour: 1:25 AM happens twice
  TEST_ASSERT_EQUAL_STRING("2026-11-01 01:25", seattleClock(utcMs(2026, 11, 1, 8, 25)).c_str());
  TEST_ASSERT_EQUAL_STRING("2026-11-01 01:25", seattleClock(utcMs(2026, 11, 1, 9, 25)).c_str());
}

void test_seattle_date_and_clock() {
  // 11:30 PM PDT on the 23rd is 06:30 UTC on the 24th
  TEST_ASSERT_EQUAL_STRING("2026-10-23", seattleDate(utcMs(2026, 10, 24, 6, 30)).c_str());
  TEST_ASSERT_EQUAL_STRING("2026-10-23 23:30", seattleClock(utcMs(2026, 10, 24, 6, 30)).c_str());
}

void test_format_time() {
  TEST_ASSERT_EQUAL_STRING("9:40 AM", formatSeattleTime(utcMs(2026, 10, 23, 16, 40)).c_str());
  TEST_ASSERT_EQUAL_STRING("12:05 AM", formatSeattleTime(utcMs(2026, 10, 23, 7, 5)).c_str());
  TEST_ASSERT_EQUAL_STRING("12:00 PM", formatSeattleTime(utcMs(2026, 10, 23, 19, 0)).c_str());
  TEST_ASSERT_EQUAL_STRING("11:59 PM", formatSeattleTime(utcMs(2026, 12, 1, 7, 59)).c_str());  // PST
}

void test_seattle_ms_from_date_and_minutes() {
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 10, 31, 12, 20), seattleMs("2026-10-31", 5 * 60 + 20));  // 5:20 AM PDT
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 1, 13, 20), seattleMs("2026-11-01", 5 * 60 + 20));   // 5:20 AM PST
  // Past midnight: 12:00 AM the next day
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 2, 8, 0), seattleMs("2026-11-01", 24 * 60));
}

void test_parse_wsdot_date() {
  TEST_ASSERT_EQUAL_INT64(1761237600000LL, *parseWsdotDate("/Date(1761237600000-0700)/"));
  TEST_ASSERT_EQUAL_INT64(1761237600000LL, *parseWsdotDate("/Date(1761237600000)/"));
  TEST_ASSERT_EQUAL_INT64(-2208940800000LL, *parseWsdotDate("/Date(-2208940800000-0800)/"));
  TEST_ASSERT_FALSE(parseWsdotDate("2026-10-23T10:00:00").has_value());
  TEST_ASSERT_FALSE(parseWsdotDate("/Date(abc)/").has_value());
  TEST_ASSERT_FALSE(parseWsdotDate("").has_value());
  TEST_ASSERT_FALSE(parseWsdotDate(nullptr).has_value());
}

void test_minutes_of_day() {
  // Timetable times are times of day on 1900-01-01 in Pacific standard time
  TEST_ASSERT_EQUAL_INT(5 * 60 + 20, *minutesOfDay(fx::wsdot(utcMs(1900, 1, 1, 13, 20), "-0800").c_str()));
  TEST_ASSERT_EQUAL_INT(0, *minutesOfDay(fx::wsdot(utcMs(1900, 1, 1, 8, 0), "-0800").c_str()));
  TEST_ASSERT_EQUAL_INT(23 * 60 + 59, *minutesOfDay(fx::wsdot(utcMs(1900, 1, 2, 7, 59), "-0800").c_str()));
  TEST_ASSERT_FALSE(minutesOfDay("/Date(0)/").has_value());  // needs an offset
}

void test_next_seattle_time_of_day() {
  // 4:00 AM PST = 12:00 UTC. Before it: the same day; at or after it: the next day.
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 28, 12, 0), nextSeattleTimeOfDay(utcMs(2026, 11, 28, 11, 59), 4, 0));
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 29, 12, 0), nextSeattleTimeOfDay(utcMs(2026, 11, 28, 12, 0), 4, 0));
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 29, 12, 0), nextSeattleTimeOfDay(utcMs(2026, 11, 28, 19, 15), 4, 0));
  // Late evening in Seattle is already the next day in UTC: 11:30 PM PST on the 28th
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 29, 12, 0), nextSeattleTimeOfDay(utcMs(2026, 11, 29, 7, 30), 4, 0));
  // Across the daylight-time switches, 4 AM stays 4 AM local
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 3, 8, 11, 0), nextSeattleTimeOfDay(utcMs(2026, 3, 7, 13, 0), 4, 0));   // into PDT
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 1, 12, 0), nextSeattleTimeOfDay(utcMs(2026, 10, 31, 12, 0), 4, 0));  // into PST
  TEST_ASSERT_EQUAL_STRING("2026-03-08 04:00", seattleClock(nextSeattleTimeOfDay(utcMs(2026, 3, 7, 13, 0), 4, 0)).c_str());
  TEST_ASSERT_EQUAL_STRING("2026-11-01 04:00", seattleClock(nextSeattleTimeOfDay(utcMs(2026, 10, 31, 12, 0), 4, 0)).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_calendar_round_trip);
  RUN_TEST(test_daylight_time_starts_second_sunday_of_march_at_2am);
  RUN_TEST(test_daylight_time_ends_first_sunday_of_november_at_2am);
  RUN_TEST(test_seattle_date_and_clock);
  RUN_TEST(test_format_time);
  RUN_TEST(test_seattle_ms_from_date_and_minutes);
  RUN_TEST(test_parse_wsdot_date);
  RUN_TEST(test_minutes_of_day);
  RUN_TEST(test_next_seattle_time_of_day);
  return UNITY_END();
}

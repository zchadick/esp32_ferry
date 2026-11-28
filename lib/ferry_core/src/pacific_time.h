// Seattle (US Pacific) time, worked out directly from UTC milliseconds.
// The US daylight-time rules are built in (second Sunday in March to first Sunday in November,
// switching at 2 AM local), so results never depend on the device's time zone setting.
#pragma once

#include <cstdint>
#include <string>

namespace ferry {

constexpr int64_t MINUTE_MS = 60LL * 1000;
constexpr int64_t HOUR_MS = 60 * MINUTE_MS;
constexpr int64_t DAY_MS = 24 * HOUR_MS;

struct SeattleParts {
  int year, month, day;  // month 1-12
  int hour, minute;      // 24-hour clock
  int weekday;           // 0 = Sunday
};

// Days since 1970-01-01 for a calendar date, and back (proleptic Gregorian)
int64_t daysFromCivil(int year, int month, int day);
void civilFromDays(int64_t days, int& year, int& month, int& day);

// UTC milliseconds for a UTC calendar time (like JavaScript's Date.UTC; minutes may run past 59)
int64_t utcMs(int year, int month, int day, int hour, int minute);

// Seattle's offset from UTC at a moment: -7 h (daylight) or -8 h (standard), in milliseconds
int64_t seattleOffsetMs(int64_t utc);

SeattleParts seattleParts(int64_t utc);

// "YYYY-MM-DD" of a moment in Seattle
std::string seattleDate(int64_t utc);

// "YYYY-MM-DD HH:MM" clock time in Seattle
std::string seattleClock(int64_t utc);

// UTC milliseconds of a Seattle date ("YYYY-MM-DD") plus minutes after its midnight
// (may exceed 24 h for after-midnight sailings)
int64_t seattleMs(const std::string& date, int minutes);

// The next moment, strictly after `utc`, when Seattle's clock reads hour:minute (24-hour).
// Used for the daily reboot. On the spring-forward day a time in the skipped hour lands an hour late.
int64_t nextSeattleTimeOfDay(int64_t utc, int hour, int minute);

// "9:40 AM" in Seattle time
std::string formatSeattleTime(int64_t utc);

// "Tuesday, Nov 24" in Seattle time (the date under the clock)
std::string formatSeattleDate(int64_t utc);

// "24-Nov-2026 @ 2:03 pm" in Seattle time (the "last updated" footer, as in MMM-WaStateFerry)
std::string formatLastUpdated(int64_t utc);

}  // namespace ferry

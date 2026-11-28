#include "pacific_time.h"

#include <cstdio>
#include <cstdlib>

namespace ferry {

namespace {

// Floor division (C++ division rounds toward zero, which is wrong for times before 1970)
int64_t floorDiv(int64_t a, int64_t b) {
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
  return q;
}

const char* const WEEKDAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char* const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

// 0 = Sunday
int weekdayFromDays(int64_t days) {
  return static_cast<int>(((days % 7) + 11) % 7);  // 1970-01-01 was a Thursday (4)
}

// Day of the month of the nth Sunday in a month
int nthSunday(int year, int month, int n) {
  int firstWeekday = weekdayFromDays(daysFromCivil(year, month, 1));
  return 1 + (7 - firstWeekday) % 7 + 7 * (n - 1);
}

}  // namespace

// Howard Hinnant's date algorithms
int64_t daysFromCivil(int year, int month, int day) {
  int64_t y = year - (month <= 2 ? 1 : 0);
  int64_t era = floorDiv(y, 400);
  int64_t yoe = y - era * 400;
  int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void civilFromDays(int64_t days, int& year, int& month, int& day) {
  days += 719468;
  int64_t era = floorDiv(days, 146097);
  int64_t doe = days - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int64_t mp = (5 * doy + 2) / 153;
  day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  year = static_cast<int>(yoe + era * 400 + (month <= 2 ? 1 : 0));
}

int64_t utcMs(int year, int month, int day, int hour, int minute) {
  return daysFromCivil(year, month, day) * DAY_MS + hour * HOUR_MS + minute * MINUTE_MS;
}

int64_t seattleOffsetMs(int64_t utc) {
  int year, month, day;
  civilFromDays(floorDiv(utc, DAY_MS), year, month, day);
  // 2 AM PST = 10:00 UTC (start); 2 AM PDT = 09:00 UTC (end)
  int64_t dstStart = utcMs(year, 3, nthSunday(year, 3, 2), 10, 0);
  int64_t dstEnd = utcMs(year, 11, nthSunday(year, 11, 1), 9, 0);
  return (utc >= dstStart && utc < dstEnd) ? -7 * HOUR_MS : -8 * HOUR_MS;
}

SeattleParts seattleParts(int64_t utc) {
  int64_t local = utc + seattleOffsetMs(utc);
  int64_t days = floorDiv(local, DAY_MS);
  int64_t msOfDay = local - days * DAY_MS;
  SeattleParts p{};
  civilFromDays(days, p.year, p.month, p.day);
  p.weekday = weekdayFromDays(days);
  p.hour = static_cast<int>(msOfDay / HOUR_MS);
  p.minute = static_cast<int>((msOfDay % HOUR_MS) / MINUTE_MS);
  return p;
}

std::string seattleDate(int64_t utc) {
  SeattleParts p = seattleParts(utc);
  char buf[16];
  snprintf(buf, sizeof buf, "%04d-%02d-%02d", p.year, p.month, p.day);
  return buf;
}

std::string seattleClock(int64_t utc) {
  SeattleParts p = seattleParts(utc);
  char buf[24];
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", p.year, p.month, p.day, p.hour, p.minute);
  return buf;
}

int64_t seattleMs(const std::string& date, int minutes) {
  int y = 0, m = 0, d = 0;
  sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d);
  int64_t local = utcMs(y, m, d, 0, minutes);
  int localYear, localMonth, localDay;
  civilFromDays(floorDiv(local, DAY_MS), localYear, localMonth, localDay);
  int64_t localMsOfDay = local - floorDiv(local, DAY_MS) * DAY_MS;
  // Seattle is UTC-7 or UTC-8: keep the offset that reads back as the same local time
  for (int offsetHours : {7, 8}) {
    int64_t ms = local + offsetHours * HOUR_MS;
    SeattleParts p = seattleParts(ms);
    if (p.day == localDay && p.hour == localMsOfDay / HOUR_MS && p.minute == (localMsOfDay % HOUR_MS) / MINUTE_MS) {
      return ms;
    }
  }
  return local + 8 * HOUR_MS;
}

std::string formatSeattleTime(int64_t utc) {
  SeattleParts p = seattleParts(utc);
  int hour12 = p.hour % 12 == 0 ? 12 : p.hour % 12;
  char buf[16];
  snprintf(buf, sizeof buf, "%d:%02d %s", hour12, p.minute, p.hour < 12 ? "AM" : "PM");
  return buf;
}

std::string formatSeattleDate(int64_t utc) {
  SeattleParts p = seattleParts(utc);
  char buf[32];
  snprintf(buf, sizeof buf, "%s, %s %d", WEEKDAYS[p.weekday], MONTHS[p.month - 1], p.day);
  return buf;
}

std::string formatLastUpdated(int64_t utc) {
  SeattleParts p = seattleParts(utc);
  int hour12 = p.hour % 12 == 0 ? 12 : p.hour % 12;
  char buf[40];
  snprintf(buf, sizeof buf, "%02d-%s-%04d @ %d:%02d %s", p.day, MONTHS[p.month - 1], p.year, hour12, p.minute, p.hour < 12 ? "am" : "pm");
  return buf;
}

int64_t nextSeattleTimeOfDay(int64_t utc, int hour, int minute) {
  SeattleParts today = seattleParts(utc);
  int64_t days = daysFromCivil(today.year, today.month, today.day);
  for (int step = 0; step < 3; step++) {
    int y, m, d;
    civilFromDays(days + step, y, m, d);
    char date[16];
    snprintf(date, sizeof date, "%04d-%02d-%02d", y, m, d);
    int64_t candidate = seattleMs(date, hour * 60 + minute);
    if (candidate > utc) return candidate;
  }
  return utc + DAY_MS;  // not reached
}

}  // namespace ferry

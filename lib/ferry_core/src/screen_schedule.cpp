#include "screen_schedule.h"

#include "pacific_time.h"

namespace ferry {

const uint32_t FLASH_COLORS[FLASH_COLOR_COUNT] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff, 0x000000};

bool inScreenOffHours(int64_t utc, const ScreenHours& hours) {
  const int off = hours.offHour * 60 + hours.offMinute;
  const int on = hours.onHour * 60 + hours.onMinute;
  if (off == on) return false;
  const SeattleParts p = seattleParts(utc);
  const int minute = p.hour * 60 + p.minute;
  if (off < on) return minute >= off && minute < on;
  return minute >= off || minute < on;  // wraps past midnight
}

bool ScreenSchedule::screenOn(int64_t now) const {
  return !inScreenOffHours(now, hours_) || now < wokenUntil_;
}

void ScreenSchedule::wake(int64_t now) { wokenUntil_ = nextSeattleTimeOfDay(now, hours_.offHour, hours_.offMinute); }

int64_t flashColorAt(int64_t now, int64_t rebootAt) {
  const int64_t start = rebootAt - FLASH_LEAD_MS;
  if (now < start) return -1;
  const int64_t step = (now - start) / FLASH_STEP_MS;
  if (step >= FLASH_COLOR_COUNT) return -1;
  return FLASH_COLORS[step];
}

}  // namespace ferry

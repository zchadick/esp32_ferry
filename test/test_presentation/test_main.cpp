// Display rules: delay and space colors, row text and styles, clock and footer formats
// (ported from MMM-WaStateFerry tests/display.test.js; the bottom fade was dropped)
#include <unity.h>

#include "../fixtures.h"
#include "pacific_time.h"
#include "presentation.h"

using namespace ferry;

void setUp() {}
void tearDown() {}

int64_t at(int h, int m) { return utcMs(2026, 10, 23, h + 7, m); }  // Pacific daylight time

void test_delay_tones() {
  struct Case {
    std::optional<int> minutes;
    Tone tone;
  } cases[] = {{std::nullopt, Tone::Dimmed}, {0, Tone::Dimmed},  {4, Tone::Dimmed}, {5, Tone::Yellow},  {30, Tone::Yellow},
               {31, Tone::Red},              {60, Tone::Red},    {61, Tone::Purple}, {120, Tone::Purple}};
  for (const Case& c : cases) TEST_ASSERT_EQUAL_INT(static_cast<int>(c.tone), static_cast<int>(delayTone(c.minutes)));
}

void test_space_tones() {
  struct Case {
    std::optional<int> count, max;
    Tone tone;
  } cases[] = {
      {0, 200, Tone::Purple},
      {1, 200, Tone::Red},     {20, 200, Tone::Red},      // 0.5%, 10%
      {21, 200, Tone::Yellow}, {100, 200, Tone::Yellow},  // 10.5%, 50%
      {101, 200, Tone::Dimmed}, {200, 200, Tone::Dimmed},  // 50.5%, 100%
      {std::nullopt, 200, Tone::Dimmed},                  // no space data
      {5, std::nullopt, Tone::Dimmed}, {5, 0, Tone::Dimmed}  // no capacity to compare against
  };
  for (const Case& c : cases) TEST_ASSERT_EQUAL_INT(static_cast<int>(c.tone), static_cast<int>(spaceTone(c.count, c.max)));
}

SailingRow upcoming(int delayMinutes = 0, std::optional<int> count = 150) {
  SailingRow r;
  r.departingTimestamp = at(13, 15);
  r.estDeptTimestamp = at(13, 15) + delayMinutes * fx::MIN;
  r.delayMinutes = delayMinutes;
  r.vesselName = "Wenatchee";
  r.driveUpSpaceCount = count;
  r.maxSpaceCount = 197;
  return r;
}

void test_upcoming_on_time_row() {
  RowView v = presentRow(upcoming());
  TEST_ASSERT_EQUAL_STRING("1:15 PM", v.scheduled.text.c_str());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tone::Normal), static_cast<int>(v.scheduled.tone));
  TEST_ASSERT_EQUAL_STRING_MESSAGE("1:15 PM", v.estimate.text.c_str(), "no \"Est:\" when on time");
  TEST_ASSERT_TRUE(v.estimate.italic);
  TEST_ASSERT_EQUAL_STRING("150", v.spaces.text.c_str());
  TEST_ASSERT_TRUE(v.spaces.italic);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("Wenatchee", v.vessel.text.c_str(), "full name until the abbreviation is known");
  TEST_ASSERT_FALSE(v.departed);
  TEST_ASSERT_FALSE(v.canceled);
}

void test_vessel_abbreviation_when_known() {
  SailingRow r = upcoming();
  r.vesselAbbrev = "WEN";
  TEST_ASSERT_EQUAL_STRING("WEN", presentRow(r).vessel.text.c_str());
  r.isCancelled = true;
  TEST_ASSERT_EQUAL_STRING("N/A", presentRow(r).vessel.text.c_str());
}

void test_late_row_shows_est_coloured_by_delay() {
  RowView v = presentRow(upcoming(12));
  TEST_ASSERT_EQUAL_STRING("Est: 1:27 PM", v.estimate.text.c_str());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tone::Yellow), static_cast<int>(v.estimate.tone));
  TEST_ASSERT_TRUE(v.estimate.italic);
  // A 2-minute delay still says "Est:" but isn't colored
  RowView slight = presentRow(upcoming(2));
  TEST_ASSERT_EQUAL_STRING("Est: 1:17 PM", slight.estimate.text.c_str());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tone::Dimmed), static_cast<int>(slight.estimate.tone));
}

void test_space_colours_only_for_upcoming_not_cancelled_rows() {
  SailingRow full = upcoming(0, 0);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tone::Purple), static_cast<int>(presentRow(full).spaces.tone));

  SailingRow departed = full;
  departed.hasDeparted = true;
  departed.departedTimestamp = at(13, 18);
  RowView d = presentRow(departed);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tone::Dimmed), static_cast<int>(d.spaces.tone));
  TEST_ASSERT_FALSE_MESSAGE(d.spaces.italic, "last count seen, not live");
  TEST_ASSERT_EQUAL_STRING("0", d.spaces.text.c_str());

  SailingRow canceled = full;
  canceled.isCancelled = true;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tone::Dimmed), static_cast<int>(presentRow(canceled).spaces.tone));
}

void test_departed_row() {
  SailingRow r = upcoming(3);
  r.hasDeparted = true;
  r.departedTimestamp = at(13, 19);
  RowView v = presentRow(r);
  TEST_ASSERT_TRUE(v.departed);
  TEST_ASSERT_EQUAL_STRING("Dep: 1:19 PM", v.estimate.text.c_str());
  TEST_ASSERT_FALSE(v.estimate.italic);
}

void test_cancelled_row() {
  SailingRow r = upcoming();
  r.isCancelled = true;
  r.driveUpSpaceCount.reset();
  RowView v = presentRow(r);
  TEST_ASSERT_TRUE(v.canceled);
  TEST_ASSERT_EQUAL_STRING("1:15 PM", v.scheduled.text.c_str());
  TEST_ASSERT_EQUAL_STRING("N/A", v.estimate.text.c_str());
  TEST_ASSERT_EQUAL_STRING("N/A", v.spaces.text.c_str());
  TEST_ASSERT_EQUAL_STRING("N/A", v.vessel.text.c_str());
}

void test_missing_space_count_is_na() {
  RowView v = presentRow(upcoming(0, std::nullopt));
  TEST_ASSERT_EQUAL_STRING("N/A", v.spaces.text.c_str());
}

void test_clock_and_footer_formats() {
  // Tuesday 2026-11-24, 2:03 PM PST
  int64_t t = utcMs(2026, 11, 24, 22, 3);
  TEST_ASSERT_EQUAL_STRING("2:03 PM", formatSeattleTime(t).c_str());
  TEST_ASSERT_EQUAL_STRING("Tuesday, Nov 24", formatSeattleDate(t).c_str());
  TEST_ASSERT_EQUAL_STRING("24-Nov-2026 @ 2:03 pm", formatLastUpdated(t).c_str());
  // Late evening in Seattle is already the next day in UTC
  int64_t evening = utcMs(2026, 11, 25, 6, 30);  // Tuesday 10:30 PM PST
  TEST_ASSERT_EQUAL_STRING("Tuesday, Nov 24", formatSeattleDate(evening).c_str());
  TEST_ASSERT_EQUAL_STRING("24-Nov-2026 @ 10:30 pm", formatLastUpdated(evening).c_str());
  TEST_ASSERT_EQUAL_STRING("05-Jan-2027 @ 12:00 am", formatLastUpdated(utcMs(2027, 1, 5, 8, 0)).c_str());
}

void test_rows_7_and_8_fade() {
  // By screen position: rows 1-6 full brightness, row 7 at 60%, row 8 at 35%
  for (size_t i = 0; i < 6; i++) TEST_ASSERT_EQUAL_INT(100, rowFadePercent(i));
  TEST_ASSERT_EQUAL_INT(60, rowFadePercent(6));
  TEST_ASSERT_EQUAL_INT(35, rowFadePercent(7));
  // So a short list's last rows aren't faded: with 5 rows, rows 4 and 5 are full brightness
  TEST_ASSERT_EQUAL_INT(100, rowFadePercent(3));
  TEST_ASSERT_EQUAL_INT(100, rowFadePercent(4));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_delay_tones);
  RUN_TEST(test_space_tones);
  RUN_TEST(test_upcoming_on_time_row);
  RUN_TEST(test_vessel_abbreviation_when_known);
  RUN_TEST(test_late_row_shows_est_coloured_by_delay);
  RUN_TEST(test_space_colours_only_for_upcoming_not_cancelled_rows);
  RUN_TEST(test_departed_row);
  RUN_TEST(test_cancelled_row);
  RUN_TEST(test_missing_space_count_is_na);
  RUN_TEST(test_clock_and_footer_formats);
  RUN_TEST(test_rows_7_and_8_fade);
  return UNITY_END();
}

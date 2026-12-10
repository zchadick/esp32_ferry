// Simulator replay: which recorded response a request gets at a given simulated time.
// Recordings are written to .pio/test_tmp (inside the project, ignored by git).
#include <unity.h>

#include <filesystem>
#include <fstream>

#include "replay.h"

namespace fs = std::filesystem;

const fs::path DIR = fs::path(".pio") / "test_tmp" / "replay";
const std::string API = "https://www.wsdot.wa.gov/ferries/api";

void write(const std::string& name, const std::string& body) { std::ofstream(DIR / name) << body; }

void setUp() {
  fs::remove_all(DIR);
  fs::create_directories(DIR);
}
void tearDown() { fs::remove_all(DIR); }

void test_endpoint_name_and_recording_name() {
  // One direction's schedule names its terminals (the route lanes ask for both directions)
  TEST_ASSERT_EQUAL_STRING("scheduletoday_7_3", sim::endpointName(API + "/schedule/rest/scheduletoday/7/3/false?apiaccesscode=k").c_str());
  TEST_ASSERT_EQUAL_STRING("scheduletoday_3_7", sim::endpointName(API + "/schedule/rest/scheduletoday/3/7/false?apiaccesscode=k").c_str());
  TEST_ASSERT_EQUAL_STRING("schedule_3_7", sim::endpointName(API + "/schedule/rest/schedule/2026-12-11/3/7?apiaccesscode=k").c_str());
  TEST_ASSERT_EQUAL_STRING("vessellocations", sim::endpointName(API + "/vessels/rest/vessellocations?apiaccesscode=k").c_str());
  TEST_ASSERT_EQUAL_STRING("routes", sim::endpointName(API + "/schedule/rest/routes/2026-11-24/7/3?apiaccesscode=k").c_str());
  TEST_ASSERT_EQUAL_STRING("unknown", sim::endpointName("https://example.com/").c_str());
  // The API key in the URL never reaches the file name
  TEST_ASSERT_EQUAL_STRING("1000-terminalsailingspace-200.json",
                           sim::recordingName(1000, API + "/terminals/rest/terminalsailingspace/7?apiaccesscode=secret", 200).c_str());
}

void test_request_gets_latest_recording_at_or_before_clock() {
  write("1000-scheduletoday_7_3-200.json", "first");
  write("2000-scheduletoday_7_3-200.json", "second");
  write("1500-vessellocations-503.json", "down");
  write("notes.txt", "ignored");
  write("bad-name.json", "ignored");

  sim::Replay replay;
  std::string error;
  TEST_ASSERT_TRUE_MESSAGE(replay.load(DIR.string(), error), error.c_str());
  TEST_ASSERT_EQUAL_INT64(1000, replay.firstMs());
  TEST_ASSERT_EQUAL_INT64(2000, replay.lastMs());

  int64_t now = 0;
  ferry::HttpGet http = replay.http([&] { return now; });
  const std::string schedule = API + "/schedule/rest/scheduletoday/7/3/false?apiaccesscode=k";

  now = 999;
  TEST_ASSERT_FALSE_MESSAGE(http(schedule).reached, "nothing recorded yet: like no network");
  now = 1000;
  TEST_ASSERT_EQUAL_STRING("first", http(schedule).body.c_str());
  now = 1999;
  TEST_ASSERT_EQUAL_STRING("first", http(schedule).body.c_str());
  now = 5000;
  TEST_ASSERT_EQUAL_STRING("second", http(schedule).body.c_str());

  ferry::HttpResponse vessels = http(API + "/vessels/rest/vessellocations?apiaccesscode=k");
  TEST_ASSERT_TRUE(vessels.reached);
  TEST_ASSERT_EQUAL_INT_MESSAGE(503, vessels.status, "recorded HTTP status is replayed");
  TEST_ASSERT_FALSE(vessels.ok());
}

void test_load_fails_for_missing_or_empty_folder() {
  sim::Replay replay;
  std::string error;
  TEST_ASSERT_FALSE(replay.load((DIR / "nope").string(), error));
  TEST_ASSERT_FALSE(replay.load(DIR.string(), error));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_endpoint_name_and_recording_name);
  RUN_TEST(test_request_gets_latest_recording_at_or_before_clock);
  RUN_TEST(test_load_fails_for_missing_or_empty_folder);
  return UNITY_END();
}

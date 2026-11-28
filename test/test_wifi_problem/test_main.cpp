// Wi-Fi failure reasons and their on-screen text
#include <unity.h>

#include "wifi_problem.h"

using namespace ferry;

void setUp() {}
void tearDown() {}

void test_no_reason_means_the_join_timed_out() {
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::NoAnswer), static_cast<int>(classifyWifiFailure(0)));
}

void test_password_failures() {
  for (uint8_t reason : {WIFI_REASON_CODE_AUTH_FAIL, WIFI_REASON_CODE_4WAY_HANDSHAKE_TIMEOUT,
                         WIFI_REASON_CODE_HANDSHAKE_TIMEOUT, WIFI_REASON_CODE_MIC_FAILURE}) {
    TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::PasswordRejected), static_cast<int>(classifyWifiFailure(reason)));
  }
}

void test_network_gone_before_the_join() {
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::NoKnownNetwork),
                    static_cast<int>(classifyWifiFailure(WIFI_REASON_CODE_NO_AP_FOUND)));
}

void test_other_reasons_are_a_refusal() {
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::Refused), static_cast<int>(classifyWifiFailure(1)));   // unspecified
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::Refused), static_cast<int>(classifyWifiFailure(5)));   // too many devices
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::Refused), static_cast<int>(classifyWifiFailure(203))); // association failed
}

void test_screen_text() {
  TEST_ASSERT_EQUAL_STRING("", wifiProblemScreenText(WifiProblem::None).c_str());
  for (WifiProblem p : {WifiProblem::NoKnownNetwork, WifiProblem::PasswordRejected, WifiProblem::Refused,
                        WifiProblem::NoAnswer}) {
    const std::string text = wifiProblemScreenText(p);
    TEST_ASSERT_FALSE(text.empty());
    // Only ASCII and the ellipsis, which the fonts have
    const std::string ellipsis = "\xE2\x80\xA6";
    std::string rest = text;
    for (size_t at; (at = rest.find(ellipsis)) != std::string::npos;) rest.erase(at, ellipsis.size());
    for (unsigned char c : rest) TEST_ASSERT_TRUE(c >= 0x20 && c <= 0x7E);
  }
  TEST_ASSERT_NOT_EQUAL(std::string::npos, wifiProblemScreenText(WifiProblem::PasswordRejected).find("password"));
}

void test_log_text() {
  TEST_ASSERT_EQUAL_STRING("no saved network in range", wifiProblemLogText(WifiProblem::NoKnownNetwork).c_str());
  TEST_ASSERT_EQUAL_STRING("password rejected", wifiProblemLogText(WifiProblem::PasswordRejected).c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_no_reason_means_the_join_timed_out);
  RUN_TEST(test_password_failures);
  RUN_TEST(test_network_gone_before_the_join);
  RUN_TEST(test_other_reasons_are_a_refusal);
  RUN_TEST(test_screen_text);
  RUN_TEST(test_log_text);
  return UNITY_END();
}

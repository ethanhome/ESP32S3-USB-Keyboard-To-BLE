#include <SerialInject.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

static constexpr uint32_t MINUTE = 60UL * 1000UL;

void test_injection_starts_off() {
  SerialInject inject;
  TEST_ASSERT_FALSE(inject.isOn());
  TEST_ASSERT_FALSE(inject.accept(0));
}

void test_injection_is_accepted_only_while_on() {
  SerialInject inject;
  inject.turnOn(1000);
  TEST_ASSERT_TRUE(inject.isOn());
  TEST_ASSERT_TRUE(inject.accept(2000));
  inject.turnOff();
  TEST_ASSERT_FALSE(inject.isOn());
  TEST_ASSERT_FALSE(inject.accept(3000));
}

void test_injection_turns_off_after_30_idle_minutes() {
  SerialInject inject;
  inject.turnOn(0);
  TEST_ASSERT_TRUE(inject.accept(30 * MINUTE - 1));
  // Each accepted report restarts the 30 minutes.
  TEST_ASSERT_TRUE(inject.accept(60 * MINUTE - 2));
  TEST_ASSERT_FALSE(inject.accept(90 * MINUTE - 2));
  TEST_ASSERT_FALSE(inject.isOn());
}

void test_refused_report_does_not_keep_injection_on() {
  SerialInject inject;
  inject.turnOn(0);
  inject.turnOff();
  TEST_ASSERT_FALSE(inject.accept(MINUTE));
  inject.turnOn(2 * MINUTE);
  TEST_ASSERT_FALSE(inject.accept(32 * MINUTE));
}

void test_timeout_is_reported_once() {
  SerialInject inject;
  TEST_ASSERT_FALSE(inject.expire(0)); // never on
  inject.turnOn(0);
  TEST_ASSERT_FALSE(inject.expire(30 * MINUTE - 1));
  TEST_ASSERT_TRUE(inject.expire(30 * MINUTE));
  TEST_ASSERT_FALSE(inject.isOn());
  TEST_ASSERT_FALSE(inject.expire(31 * MINUTE));
}

void test_turning_off_by_command_is_not_a_timeout() {
  SerialInject inject;
  inject.turnOn(0);
  inject.turnOff();
  TEST_ASSERT_FALSE(inject.expire(31 * MINUTE));
}

void test_timeout_survives_millis_wraparound() {
  SerialInject inject;
  const uint32_t start = 0xFFFFFFFFUL - MINUTE;
  inject.turnOn(start);
  TEST_ASSERT_TRUE(inject.accept(start + 29 * MINUTE));
  TEST_ASSERT_TRUE(inject.expire(start + 59 * MINUTE));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_injection_starts_off);
  RUN_TEST(test_injection_is_accepted_only_while_on);
  RUN_TEST(test_injection_turns_off_after_30_idle_minutes);
  RUN_TEST(test_refused_report_does_not_keep_injection_on);
  RUN_TEST(test_timeout_is_reported_once);
  RUN_TEST(test_turning_off_by_command_is_not_a_timeout);
  RUN_TEST(test_timeout_survives_millis_wraparound);
  return UNITY_END();
}

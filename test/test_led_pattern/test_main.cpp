#include <LedPattern.h>
#include <unity.h>

namespace {
LedPattern led;
} // namespace

void setUp() { led = LedPattern(); }
void tearDown() {}

void test_locked_lights_for_one_second() {
  led.play(LedPattern::Locked, 5000);
  TEST_ASSERT_TRUE(led.isOn(5000));
  TEST_ASSERT_TRUE(led.isOn(5999));
  TEST_ASSERT_FALSE(led.isOn(6000));
}

void test_unlocked_blinks_twice() {
  led.play(LedPattern::Unlocked, 0);
  TEST_ASSERT_TRUE(led.isOn(0));
  TEST_ASSERT_TRUE(led.isOn(59));
  TEST_ASSERT_FALSE(led.isOn(60));
  TEST_ASSERT_FALSE(led.isOn(119));
  TEST_ASSERT_TRUE(led.isOn(120));
  TEST_ASSERT_TRUE(led.isOn(179));
  TEST_ASSERT_FALSE(led.isOn(180));
  TEST_ASSERT_FALSE(led.isOn(500));
}

void test_key_press_flashes_briefly() {
  led.play(LedPattern::KeyPress, 0);
  TEST_ASSERT_TRUE(led.isOn(49));
  TEST_ASSERT_FALSE(led.isOn(50));
}

void test_pattern_in_progress_is_not_interrupted() {
  led.play(LedPattern::Locked, 0);
  led.play(LedPattern::KeyPress, 500);
  TEST_ASSERT_TRUE(led.isOn(999));
  TEST_ASSERT_FALSE(led.isOn(1000));
  TEST_ASSERT_FALSE(led.isOn(1040));

  led.play(LedPattern::KeyPress, 1100);
  TEST_ASSERT_TRUE(led.isOn(1100));
  TEST_ASSERT_FALSE(led.isOn(1150));
}

void test_finished_pattern_stays_off_when_the_clock_wraps() {
  led.play(LedPattern::KeyPress, 0);
  TEST_ASSERT_FALSE(led.isOn(100));
  // millis() wraps after ~49.7 days and comes back round to small values.
  TEST_ASSERT_FALSE(led.isOn(10));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_locked_lights_for_one_second);
  RUN_TEST(test_unlocked_blinks_twice);
  RUN_TEST(test_key_press_flashes_briefly);
  RUN_TEST(test_pattern_in_progress_is_not_interrupted);
  RUN_TEST(test_finished_pattern_stays_off_when_the_clock_wraps);
  return UNITY_END();
}

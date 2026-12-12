#include <MouseMerger.h>
#include <unity.h>

namespace {
constexpr uint16_t MOUSE_A = 0x0100;
constexpr uint16_t MOUSE_B = 0x0200;
constexpr uint8_t LEFT = 0x01;
constexpr uint8_t RIGHT = 0x02;

MouseMerger merger;

void assertNext(uint8_t buttons, int8_t x, int8_t y, int8_t wheel) {
  MouseReport report;
  TEST_ASSERT_TRUE_MESSAGE(merger.next(report), "expected a report");
  TEST_ASSERT_EQUAL_HEX8(buttons, report.buttons);
  TEST_ASSERT_EQUAL_INT8(x, report.x);
  TEST_ASSERT_EQUAL_INT8(y, report.y);
  TEST_ASSERT_EQUAL_INT8(wheel, report.wheel);
}

void assertNothing() {
  MouseReport report;
  TEST_ASSERT_FALSE_MESSAGE(merger.next(report), "expected no report");
}
} // namespace

void setUp() { merger = MouseMerger(); }
void tearDown() {}

void test_one_mouse_reports_come_out_unchanged() {
  assertNothing();
  merger.onReport(MOUSE_A, LEFT, 5, -3, 1);
  assertNext(LEFT, 5, -3, 1);
  assertNothing();
  merger.onReport(MOUSE_A, LEFT, -7, 2, 0);
  assertNext(LEFT, -7, 2, 0);
  merger.onReport(MOUSE_A, 0, 0, 0, 0);
  assertNext(0, 0, 0, 0);
  assertNothing();
}

void test_summed_movement_is_clamped_and_the_rest_carries_over() {
  merger.onReport(MOUSE_A, 0, 100, -100, 3);
  merger.onReport(MOUSE_A, 0, 100, -100, 3);
  merger.onReport(MOUSE_A, 0, 100, -40, 0);
  assertNext(0, 127, -127, 6);
  assertNext(0, 127, -113, 0);
  assertNext(0, 46, 0, 0);
  assertNothing();
}

void test_one_large_16_bit_move_comes_out_over_several_reports() {
  merger.onReport(MOUSE_A, 0, 300, -300, 0);
  assertNext(0, 127, -127, 0);
  assertNext(0, 127, -127, 0);
  assertNext(0, 46, -46, 0);
  assertNothing();
}

void test_a_large_16_bit_wheel_comes_out_over_several_reports() {
  merger.onReport(MOUSE_A, 0, 0, 0, -200);
  assertNext(0, 0, 0, -127);
  assertNext(0, 0, 0, -73);
  assertNothing();
}

void test_press_and_release_between_takes_both_come_out_in_order() {
  merger.onReport(MOUSE_A, 0, 4, 0, 0);
  merger.onReport(MOUSE_A, LEFT, 2, 0, 0);
  merger.onReport(MOUSE_A, LEFT, 1, 0, 0);
  merger.onReport(MOUSE_A, 0, 0, 0, 0);
  assertNext(0, 4, 0, 0);
  assertNext(LEFT, 3, 0, 0);
  assertNext(0, 0, 0, 0);
  assertNothing();
}

void test_a_click_with_no_movement_is_still_two_reports() {
  merger.onReport(MOUSE_A, LEFT, 0, 0, 0);
  merger.onReport(MOUSE_A, 0, 0, 0, 0);
  assertNext(LEFT, 0, 0, 0);
  assertNext(0, 0, 0, 0);
  assertNothing();
}

void test_two_mice_buttons_are_or_ed_and_movement_added() {
  merger.onReport(MOUSE_A, LEFT, 3, 0, 0);
  merger.onReport(MOUSE_B, RIGHT, 4, -2, 1);
  assertNext(LEFT, 3, 0, 0);
  assertNext(LEFT | RIGHT, 4, -2, 1);
  merger.onReport(MOUSE_A, 0, 1, 1, 0);
  merger.onReport(MOUSE_B, RIGHT, 1, 1, 0);
  assertNext(RIGHT, 2, 2, 0);
  assertNothing();
}

void test_a_button_held_on_either_mouse_stays_down() {
  merger.onReport(MOUSE_A, LEFT, 0, 0, 0);
  merger.onReport(MOUSE_B, LEFT, 0, 0, 0);
  assertNext(LEFT, 0, 0, 0);
  merger.onReport(MOUSE_A, 0, 0, 0, 0);
  assertNothing();
}

void test_a_gone_mouse_releases_its_buttons() {
  merger.onReport(MOUSE_A, LEFT, 0, 0, 0);
  merger.onReport(MOUSE_B, RIGHT, 0, 0, 0);
  assertNext(LEFT, 0, 0, 0);
  assertNext(LEFT | RIGHT, 0, 0, 0);
  merger.onGone(MOUSE_B);
  assertNext(LEFT, 0, 0, 0);
  assertNothing();
  merger.onGone(MOUSE_B);
  assertNothing();
}

void test_a_gone_mouse_holding_nothing_sends_nothing() {
  merger.onReport(MOUSE_A, 0, 0, 0, 0);
  merger.onGone(MOUSE_A);
  assertNothing();
}

void test_clear_leaves_nothing_to_send() {
  merger.onReport(MOUSE_A, LEFT, 100, 0, 0);
  merger.onReport(MOUSE_A, 0, 100, 0, 0);
  merger.onReport(MOUSE_A, RIGHT, 100, 0, 0);
  merger.clear();
  assertNothing();
}

void test_after_clear_a_held_button_is_sent_again() {
  // The caller released the computer when it cleared, so a button still
  // held on the mouse has to be pressed again.
  merger.onReport(MOUSE_A, LEFT, 0, 0, 0);
  assertNext(LEFT, 0, 0, 0);
  merger.clear();
  merger.onReport(MOUSE_A, LEFT, 1, 0, 0);
  assertNext(LEFT, 1, 0, 0);
  assertNothing();
}

void test_a_full_queue_drops_movement_but_keeps_button_changes() {
  // Each drag carries far more movement than the queue has room for.
  for (int click = 0; click < 4; click++) {
    for (int i = 0; i < 20; i++)
      merger.onReport(MOUSE_A, LEFT, 127, 0, 0);
    merger.onReport(MOUSE_A, 0, 0, 0, 0);
  }

  int clicks = 0;
  uint8_t last = 0;
  MouseReport report;
  for (int taken = 0; merger.next(report); taken++) {
    TEST_ASSERT_LESS_THAN(MouseMerger::QUEUE_SIZE + 1, taken);
    if (report.buttons == LEFT && last == 0)
      clicks++;
    last = report.buttons;
  }
  TEST_ASSERT_EQUAL(4, clicks);
  TEST_ASSERT_EQUAL_HEX8(0, last);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_one_mouse_reports_come_out_unchanged);
  RUN_TEST(test_summed_movement_is_clamped_and_the_rest_carries_over);
  RUN_TEST(test_one_large_16_bit_move_comes_out_over_several_reports);
  RUN_TEST(test_a_large_16_bit_wheel_comes_out_over_several_reports);
  RUN_TEST(test_press_and_release_between_takes_both_come_out_in_order);
  RUN_TEST(test_a_click_with_no_movement_is_still_two_reports);
  RUN_TEST(test_two_mice_buttons_are_or_ed_and_movement_added);
  RUN_TEST(test_a_button_held_on_either_mouse_stays_down);
  RUN_TEST(test_a_gone_mouse_releases_its_buttons);
  RUN_TEST(test_a_gone_mouse_holding_nothing_sends_nothing);
  RUN_TEST(test_clear_leaves_nothing_to_send);
  RUN_TEST(test_after_clear_a_held_button_is_sent_again);
  RUN_TEST(test_a_full_queue_drops_movement_but_keeps_button_changes);
  return UNITY_END();
}

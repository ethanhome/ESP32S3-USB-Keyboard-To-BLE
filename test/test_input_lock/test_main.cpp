#include <InputLock.h>
#include <unity.h>

namespace {
constexpr uint8_t SCROLL_LOCK = InputLock::KEY_SCROLL_LOCK;
constexpr uint8_t KEY_L = InputLock::KEY_L;
constexpr uint8_t KEY_A = 0x04;
constexpr uint8_t LEFT_SHIFT = 0x02;
constexpr uint8_t LEFT_BUTTON = 0x01;
constexpr uint8_t RIGHT_BUTTON = 0x02;

InputLock lock;

// The keys held right now; no arguments means every key is released.
InputLock::Action report(uint8_t a = 0, uint8_t b = 0, uint8_t c = 0,
                        uint8_t modifiers = 0) {
  const uint8_t keys[6] = {a, b, c};
  return lock.onReport(keys, modifiers);
}
} // namespace

void setUp() { lock = InputLock(); }
void tearDown() {}

void test_lock_combo_locks() {
  TEST_ASSERT_EQUAL(InputLock::Lock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_input_lock_blocks_keys_and_flashes_on_new_press() {
  report(SCROLL_LOCK, KEY_L);
  TEST_ASSERT_EQUAL(InputLock::Block, report());
  TEST_ASSERT_EQUAL(InputLock::BlockAndFlash, report(KEY_A));
  TEST_ASSERT_EQUAL(InputLock::Block, report());
  TEST_ASSERT_EQUAL(InputLock::BlockAndFlash, report(0, 0, 0, LEFT_SHIFT));
}

void test_lock_combo_again_unlocks() {
  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(InputLock::BlockAndFlash, report(SCROLL_LOCK));
  TEST_ASSERT_EQUAL(InputLock::Unlock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_FALSE(lock.isLocked());
  report();
  TEST_ASSERT_EQUAL(InputLock::Forward, report(KEY_A));
}

void test_holding_lock_combo_toggles_once_and_is_never_forwarded() {
  TEST_ASSERT_EQUAL(InputLock::Lock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(InputLock::Block, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());

  report();
  TEST_ASSERT_EQUAL(InputLock::Unlock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(InputLock::Block, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_FALSE(lock.isLocked());
}

void test_lock_combo_must_be_exactly_scroll_lock_and_l() {
  TEST_ASSERT_EQUAL(InputLock::Forward, report(SCROLL_LOCK, KEY_L, KEY_A));
  report();
  TEST_ASSERT_EQUAL(InputLock::Forward, report(SCROLL_LOCK, KEY_L, 0, LEFT_SHIFT));
  report();
  TEST_ASSERT_FALSE(lock.isLocked());

  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(InputLock::BlockAndFlash, report(SCROLL_LOCK, KEY_L, KEY_A));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_lock_combo_keys_can_be_pressed_in_either_order() {
  report(KEY_L);
  TEST_ASSERT_EQUAL(InputLock::Lock, report(KEY_L, SCROLL_LOCK));
}

void test_unlock_blocks_until_combo_keys_are_released() {
  report(SCROLL_LOCK, KEY_L);
  report();
  report(SCROLL_LOCK);
  TEST_ASSERT_EQUAL(InputLock::Unlock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(InputLock::Block, report(KEY_L));
  TEST_ASSERT_EQUAL(InputLock::Block, report(KEY_L, KEY_A));
  TEST_ASSERT_EQUAL(InputLock::Forward, report(KEY_A));
}

void test_releasing_extra_keys_down_to_the_combo_does_not_toggle() {
  report(SCROLL_LOCK, KEY_L);
  report();
  report(SCROLL_LOCK, KEY_L, KEY_A);
  TEST_ASSERT_EQUAL(InputLock::Block, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_mouse_reports_are_forwarded_while_unlocked() {
  TEST_ASSERT_EQUAL(InputLock::Forward, lock.onMouseReport(0));
  TEST_ASSERT_EQUAL(InputLock::Forward, lock.onMouseReport(LEFT_BUTTON));
  TEST_ASSERT_EQUAL(InputLock::Forward, lock.onMouseReport(0));
}

void test_mouse_movement_is_blocked_without_flash_while_locked() {
  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(InputLock::Block, lock.onMouseReport(0));
}

void test_mouse_button_press_flashes_while_locked() {
  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(InputLock::BlockAndFlash, lock.onMouseReport(LEFT_BUTTON));
  TEST_ASSERT_EQUAL(InputLock::Block, lock.onMouseReport(LEFT_BUTTON));
  TEST_ASSERT_EQUAL(InputLock::BlockAndFlash,
                    lock.onMouseReport(LEFT_BUTTON | RIGHT_BUTTON));
  TEST_ASSERT_EQUAL(InputLock::Block, lock.onMouseReport(RIGHT_BUTTON));
  TEST_ASSERT_EQUAL(InputLock::Block, lock.onMouseReport(0));
}

void test_mouse_button_held_from_before_the_lock_does_not_flash() {
  lock.onMouseReport(LEFT_BUTTON);
  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(InputLock::Block, lock.onMouseReport(LEFT_BUTTON));
}

void test_mouse_reports_neither_lock_nor_unlock() {
  lock.onMouseReport(LEFT_BUTTON | RIGHT_BUTTON);
  lock.onMouseReport(0);
  TEST_ASSERT_FALSE(lock.isLocked());

  report(SCROLL_LOCK, KEY_L);
  report();
  lock.onMouseReport(LEFT_BUTTON | RIGHT_BUTTON);
  lock.onMouseReport(0);
  TEST_ASSERT_TRUE(lock.isLocked());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_lock_combo_locks);
  RUN_TEST(test_input_lock_blocks_keys_and_flashes_on_new_press);
  RUN_TEST(test_lock_combo_again_unlocks);
  RUN_TEST(test_holding_lock_combo_toggles_once_and_is_never_forwarded);
  RUN_TEST(test_lock_combo_must_be_exactly_scroll_lock_and_l);
  RUN_TEST(test_lock_combo_keys_can_be_pressed_in_either_order);
  RUN_TEST(test_unlock_blocks_until_combo_keys_are_released);
  RUN_TEST(test_releasing_extra_keys_down_to_the_combo_does_not_toggle);
  RUN_TEST(test_mouse_reports_are_forwarded_while_unlocked);
  RUN_TEST(test_mouse_movement_is_blocked_without_flash_while_locked);
  RUN_TEST(test_mouse_button_press_flashes_while_locked);
  RUN_TEST(test_mouse_button_held_from_before_the_lock_does_not_flash);
  RUN_TEST(test_mouse_reports_neither_lock_nor_unlock);
  return UNITY_END();
}

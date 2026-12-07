#include <KeyboardLock.h>
#include <unity.h>

namespace {
constexpr uint8_t SCROLL_LOCK = KeyboardLock::KEY_SCROLL_LOCK;
constexpr uint8_t KEY_L = KeyboardLock::KEY_L;
constexpr uint8_t KEY_A = 0x04;
constexpr uint8_t LEFT_SHIFT = 0x02;

KeyboardLock lock;

// The keys held right now; no arguments means every key is released.
KeyboardLock::Action report(uint8_t a = 0, uint8_t b = 0, uint8_t c = 0,
                           uint8_t modifiers = 0) {
  const uint8_t keys[6] = {a, b, c};
  return lock.onReport(keys, modifiers);
}
} // namespace

void setUp() { lock = KeyboardLock(); }
void tearDown() {}

void test_lock_combo_locks() {
  TEST_ASSERT_EQUAL(KeyboardLock::Lock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_locked_keyboard_blocks_keys_and_flashes_on_new_press() {
  report(SCROLL_LOCK, KEY_L);
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report());
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, report(KEY_A));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report());
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, report(0, 0, 0, LEFT_SHIFT));
}

void test_lock_combo_again_unlocks() {
  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, report(SCROLL_LOCK));
  TEST_ASSERT_EQUAL(KeyboardLock::Unlock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_FALSE(lock.isLocked());
  report();
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, report(KEY_A));
}

void test_holding_lock_combo_toggles_once_and_is_never_forwarded() {
  TEST_ASSERT_EQUAL(KeyboardLock::Lock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());

  report();
  TEST_ASSERT_EQUAL(KeyboardLock::Unlock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_FALSE(lock.isLocked());
}

void test_lock_combo_must_be_exactly_scroll_lock_and_l() {
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, report(SCROLL_LOCK, KEY_L, KEY_A));
  report();
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, report(SCROLL_LOCK, KEY_L, 0, LEFT_SHIFT));
  report();
  TEST_ASSERT_FALSE(lock.isLocked());

  report(SCROLL_LOCK, KEY_L);
  report();
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, report(SCROLL_LOCK, KEY_L, KEY_A));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_lock_combo_keys_can_be_pressed_in_either_order() {
  report(KEY_L);
  TEST_ASSERT_EQUAL(KeyboardLock::Lock, report(KEY_L, SCROLL_LOCK));
}

void test_unlock_blocks_until_combo_keys_are_released() {
  report(SCROLL_LOCK, KEY_L);
  report();
  report(SCROLL_LOCK);
  TEST_ASSERT_EQUAL(KeyboardLock::Unlock, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report(KEY_L));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report(KEY_L, KEY_A));
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, report(KEY_A));
}

void test_releasing_extra_keys_down_to_the_combo_does_not_toggle() {
  report(SCROLL_LOCK, KEY_L);
  report();
  report(SCROLL_LOCK, KEY_L, KEY_A);
  TEST_ASSERT_EQUAL(KeyboardLock::Block, report(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_lock_combo_locks);
  RUN_TEST(test_locked_keyboard_blocks_keys_and_flashes_on_new_press);
  RUN_TEST(test_lock_combo_again_unlocks);
  RUN_TEST(test_holding_lock_combo_toggles_once_and_is_never_forwarded);
  RUN_TEST(test_lock_combo_must_be_exactly_scroll_lock_and_l);
  RUN_TEST(test_lock_combo_keys_can_be_pressed_in_either_order);
  RUN_TEST(test_unlock_blocks_until_combo_keys_are_released);
  RUN_TEST(test_releasing_extra_keys_down_to_the_combo_does_not_toggle);
  return UNITY_END();
}

#include <KeyboardLock.h>
#include <unity.h>

namespace {
constexpr uint8_t SCROLL_LOCK = 0x47;
constexpr uint8_t KEY_L = 0x0F;
constexpr uint8_t KEY_A = 0x04;

KeyboardLock lock;

constexpr uint8_t LEFT_SHIFT = 0x02;

KeyboardLock::Action press(uint8_t a = 0, uint8_t b = 0, uint8_t c = 0,
                           uint8_t modifiers = 0) {
  const uint8_t keys[6] = {a, b, c};
  return lock.onReport(keys, modifiers);
}
} // namespace

void setUp() { lock = KeyboardLock(); }
void tearDown() {}

void test_lock_combo_locks() {
  TEST_ASSERT_EQUAL(KeyboardLock::Lock, press(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_locked_keyboard_blocks_keys_and_flashes_on_new_press() {
  press(SCROLL_LOCK, KEY_L);
  TEST_ASSERT_EQUAL(KeyboardLock::Block, press());
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, press(KEY_A));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, press());
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, press(0, 0, 0, LEFT_SHIFT));
}

void test_lock_combo_again_unlocks() {
  press(SCROLL_LOCK, KEY_L);
  press();
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, press(SCROLL_LOCK));
  TEST_ASSERT_EQUAL(KeyboardLock::Unlock, press(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_FALSE(lock.isLocked());
  press();
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, press(KEY_A));
}

void test_holding_lock_combo_toggles_once_and_is_never_forwarded() {
  TEST_ASSERT_EQUAL(KeyboardLock::Lock, press(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, press(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_TRUE(lock.isLocked());

  press();
  TEST_ASSERT_EQUAL(KeyboardLock::Unlock, press(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_EQUAL(KeyboardLock::Block, press(SCROLL_LOCK, KEY_L));
  TEST_ASSERT_FALSE(lock.isLocked());
}

void test_lock_combo_must_be_exactly_scroll_lock_and_l() {
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, press(SCROLL_LOCK, KEY_L, KEY_A));
  press();
  TEST_ASSERT_EQUAL(KeyboardLock::Forward, press(SCROLL_LOCK, KEY_L, 0, LEFT_SHIFT));
  press();
  TEST_ASSERT_FALSE(lock.isLocked());

  press(SCROLL_LOCK, KEY_L);
  press();
  TEST_ASSERT_EQUAL(KeyboardLock::BlockAndFlash, press(SCROLL_LOCK, KEY_L, KEY_A));
  TEST_ASSERT_TRUE(lock.isLocked());
}

void test_lock_combo_keys_can_be_pressed_in_either_order() {
  press(KEY_L);
  TEST_ASSERT_EQUAL(KeyboardLock::Lock, press(KEY_L, SCROLL_LOCK));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_lock_combo_locks);
  RUN_TEST(test_locked_keyboard_blocks_keys_and_flashes_on_new_press);
  RUN_TEST(test_lock_combo_again_unlocks);
  RUN_TEST(test_holding_lock_combo_toggles_once_and_is_never_forwarded);
  RUN_TEST(test_lock_combo_must_be_exactly_scroll_lock_and_l);
  RUN_TEST(test_lock_combo_keys_can_be_pressed_in_either_order);
  return UNITY_END();
}

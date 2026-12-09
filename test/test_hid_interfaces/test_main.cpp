#include <HidInterfaces.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

namespace {
constexpr bool MOUSE_ON = true;
constexpr bool MOUSE_OFF = false;

// Configuration descriptors as devices return them: the configuration header,
// then per interface its interface, HID and endpoint descriptors.
#define CONFIG(total, interfaces) 9, 0x02, total, 0, interfaces, 1, 0, 0xA0, 50
#define INTERFACE(num, sub, proto) 9, 0x04, num, 0, 1, 0x03, sub, proto, 0
#define HID_DESC 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 64, 0
#define ENDPOINT(addr) 7, 0x05, addr, 0x03, 8, 0, 10

// Cherry keyboard: a boot keyboard and a boot mouse interface that only
// ever sends empty reports.
const uint8_t cherry[] = {CONFIG(59, 2),
                          INTERFACE(0, 1, 1), HID_DESC, ENDPOINT(0x81),
                          INTERFACE(1, 1, 2), HID_DESC, ENDPOINT(0x82)};

// A wired mouse or 2.4G receiver with only a boot mouse interface.
const uint8_t mouse[] = {CONFIG(34, 1),
                         INTERFACE(0, 1, 2), HID_DESC, ENDPOINT(0x81)};

// A boot mouse next to a report-protocol-only interface (subclass 0).
const uint8_t receiver[] = {CONFIG(59, 2),
                            INTERFACE(0, 1, 2), HID_DESC, ENDPOINT(0x81),
                            INTERFACE(1, 0, 0), HID_DESC, ENDPOINT(0x82)};

HidInterfaceUse choose(const uint8_t *config, size_t length, uint8_t num,
                       bool mouseEnabled) {
  return chooseHidInterface(config, length, num, mouseEnabled);
}
} // namespace

void test_keyboard_interface_is_opened_as_keyboard() {
  TEST_ASSERT_EQUAL(HidInterfaceUse::Keyboard,
                    choose(cherry, sizeof(cherry), 0, MOUSE_ON));
}

void test_mouse_interface_on_a_keyboard_device_is_skipped() {
  TEST_ASSERT_EQUAL(HidInterfaceUse::SkipMouseOnKeyboard,
                    choose(cherry, sizeof(cherry), 1, MOUSE_ON));
}

void test_mouse_on_its_own_device_is_opened_as_mouse() {
  TEST_ASSERT_EQUAL(HidInterfaceUse::Mouse,
                    choose(mouse, sizeof(mouse), 0, MOUSE_ON));
  TEST_ASSERT_EQUAL(HidInterfaceUse::Mouse,
                    choose(receiver, sizeof(receiver), 0, MOUSE_ON));
}

void test_keyboard_listed_after_the_mouse_still_skips_the_mouse() {
  const uint8_t keyboardLast[] = {CONFIG(59, 2),
                                  INTERFACE(0, 1, 2), HID_DESC, ENDPOINT(0x81),
                                  INTERFACE(1, 1, 1), HID_DESC, ENDPOINT(0x82)};
  TEST_ASSERT_EQUAL(HidInterfaceUse::SkipMouseOnKeyboard,
                    choose(keyboardLast, sizeof(keyboardLast), 0, MOUSE_ON));
}

void test_mouse_is_skipped_when_mouse_support_is_off() {
  TEST_ASSERT_EQUAL(HidInterfaceUse::SkipMouseOff,
                    choose(mouse, sizeof(mouse), 0, MOUSE_OFF));
  TEST_ASSERT_EQUAL(HidInterfaceUse::Keyboard,
                    choose(cherry, sizeof(cherry), 0, MOUSE_OFF));
}

void test_interface_without_boot_support_is_skipped() {
  TEST_ASSERT_EQUAL(HidInterfaceUse::Skip,
                    choose(receiver, sizeof(receiver), 1, MOUSE_ON));
}

void test_unknown_interface_or_truncated_descriptor_is_skipped() {
  TEST_ASSERT_EQUAL(HidInterfaceUse::Skip,
                    choose(mouse, sizeof(mouse), 3, MOUSE_ON));
  // Cut inside the mouse's interface descriptor.
  TEST_ASSERT_EQUAL(HidInterfaceUse::Skip, choose(mouse, 14, 0, MOUSE_ON));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_keyboard_interface_is_opened_as_keyboard);
  RUN_TEST(test_mouse_interface_on_a_keyboard_device_is_skipped);
  RUN_TEST(test_mouse_on_its_own_device_is_opened_as_mouse);
  RUN_TEST(test_keyboard_listed_after_the_mouse_still_skips_the_mouse);
  RUN_TEST(test_mouse_is_skipped_when_mouse_support_is_off);
  RUN_TEST(test_interface_without_boot_support_is_skipped);
  RUN_TEST(test_unknown_interface_or_truncated_descriptor_is_skipped);
  return UNITY_END();
}

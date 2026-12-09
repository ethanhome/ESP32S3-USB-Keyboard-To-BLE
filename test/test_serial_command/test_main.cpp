#include <SerialCommand.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

static void assertSwitch(uint8_t slot, const char *line) {
  const SerialCommand cmd = parseSerialCommand(line);
  TEST_ASSERT_EQUAL(SerialCommand::Switch, cmd.type);
  TEST_ASSERT_EQUAL_UINT8(slot, cmd.slot);
}

static void assertUnknown(const char *line) {
  TEST_ASSERT_EQUAL(SerialCommand::Unknown, parseSerialCommand(line).type);
}

void test_switch_command_names_its_slot() {
  assertSwitch(1, "switch 1");
  assertSwitch(2, "switch 2");
  assertSwitch(3, "switch 3");
}

void test_blank_line_is_ignored() {
  TEST_ASSERT_EQUAL(SerialCommand::Blank, parseSerialCommand("").type);
  TEST_ASSERT_EQUAL(SerialCommand::Blank, parseSerialCommand(" \r").type);
}

void test_anything_else_is_not_a_command() {
  assertUnknown("switch");
  assertUnknown("switch 0");
  assertUnknown("switch 4");
  assertUnknown("switch 12");
  assertUnknown("switch 1x");
  assertUnknown("Switch 1");
  assertUnknown("wake");
  assertUnknown("\x1b[A");
}

void test_surrounding_whitespace_is_ignored() {
  assertSwitch(2, "switch 2\r");
  assertSwitch(2, "  switch 2 \r\n");
}

void test_inject_commands_turn_injection_on_and_off() {
  TEST_ASSERT_EQUAL(SerialCommand::InjectOn, parseSerialCommand("inject on").type);
  TEST_ASSERT_EQUAL(SerialCommand::InjectOff,
                    parseSerialCommand(" inject off\r\n").type);
  assertUnknown("inject");
  assertUnknown("inject yes");
  assertUnknown("Inject on");
}

void test_key_command_carries_a_boot_report() {
  const SerialCommand cmd = parseSerialCommand("key 02 04 1d 00 00 00 FF\r");
  TEST_ASSERT_EQUAL(SerialCommand::Key, cmd.type);
  TEST_ASSERT_EQUAL_HEX8(0x02, cmd.modifiers);
  const uint8_t keys[6] = {0x04, 0x1D, 0x00, 0x00, 0x00, 0xFF};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(keys, cmd.keys, 6);
}

void test_malformed_key_command_is_not_a_command() {
  assertUnknown("key");
  assertUnknown("key 00 04 00 00 00 00");       // too few bytes
  assertUnknown("key 00 04 00 00 00 00 00 00"); // too many bytes
  assertUnknown("key 00 4 00 00 00 00 00");     // one digit
  assertUnknown("key 00 004 00 00 00 00");      // three digits
  assertUnknown("key 00 0g 00 00 00 00 00");    // not hex
  assertUnknown("key 00  04 00 00 00 00 00");   // double space
  assertUnknown("Key 00 04 00 00 00 00 00");
}

void test_mouse_command_carries_a_mouse_report() {
  const SerialCommand cmd = parseSerialCommand("mouse 01 05 FB 81\r");
  TEST_ASSERT_EQUAL(SerialCommand::Mouse, cmd.type);
  TEST_ASSERT_EQUAL_HEX8(0x01, cmd.buttons);
  TEST_ASSERT_EQUAL_INT8(5, cmd.x);
  TEST_ASSERT_EQUAL_INT8(-5, cmd.y);
  TEST_ASSERT_EQUAL_INT8(-127, cmd.wheel);
}

void test_malformed_mouse_command_is_not_a_command() {
  assertUnknown("mouse");
  assertUnknown("mouse 01 05 FB");    // too few bytes
  assertUnknown("mouse 01 05 FB 81 00"); // too many bytes
  assertUnknown("mouse 01 5 FB 81");  // one digit
  assertUnknown("mouse 01 05 FG 81"); // not hex
  assertUnknown("Mouse 01 05 FB 81");
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_switch_command_names_its_slot);
  RUN_TEST(test_blank_line_is_ignored);
  RUN_TEST(test_anything_else_is_not_a_command);
  RUN_TEST(test_surrounding_whitespace_is_ignored);
  RUN_TEST(test_inject_commands_turn_injection_on_and_off);
  RUN_TEST(test_key_command_carries_a_boot_report);
  RUN_TEST(test_malformed_key_command_is_not_a_command);
  RUN_TEST(test_mouse_command_carries_a_mouse_report);
  RUN_TEST(test_malformed_mouse_command_is_not_a_command);
  return UNITY_END();
}

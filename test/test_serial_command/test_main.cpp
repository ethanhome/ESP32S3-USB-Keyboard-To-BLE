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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_switch_command_names_its_slot);
  RUN_TEST(test_blank_line_is_ignored);
  RUN_TEST(test_anything_else_is_not_a_command);
  RUN_TEST(test_surrounding_whitespace_is_ignored);
  return UNITY_END();
}

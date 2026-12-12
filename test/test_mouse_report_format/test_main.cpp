#include <MouseReportFormat.h>
#include <unity.h>

#include <initializer_list>

namespace {
// The 2.4G receiver from the spec: mouse is report ID 1, next to consumer,
// system and vendor collections.
const uint8_t RECEIVER[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
    0x95, 0x05, 0x81, 0x02, 0x75, 0x03, 0x95, 0x01, 0x81, 0x01, 0x05, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x16, 0x01, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10,
    0x95, 0x02, 0x81, 0x06, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08,
    0x95, 0x01, 0x81, 0x06, 0xC0, 0xC0, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01,
    0x85, 0x02, 0x75, 0x10, 0x95, 0x01, 0x15, 0x01, 0x26, 0x8C, 0x02, 0x19,
    0x01, 0x2A, 0x8C, 0x02, 0x81, 0x00, 0xC0, 0x05, 0x01, 0x09, 0x80, 0xA1,
    0x01, 0x85, 0x03, 0x09, 0x82, 0x09, 0x81, 0x09, 0x83, 0x15, 0x00, 0x25,
    0x01, 0x19, 0x01, 0x29, 0x03, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02, 0x95,
    0x05, 0x81, 0x01, 0xC0, 0x06, 0x00, 0xFF, 0x09, 0x00, 0xA1, 0x01, 0x85,
    0x05, 0x09, 0x00, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x07,
    0x81, 0x02, 0x09, 0x01, 0x91, 0x02, 0x09, 0x02, 0xB1, 0x02, 0xC0, 0x06,
    0x01, 0xFF, 0x09, 0x00, 0xA1, 0x01, 0x85, 0x04, 0x09, 0x01, 0x15, 0x00,
    0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x07, 0xB1, 0x02, 0xC0};

// The wired mouse from the spec: no report ID, same 4 bytes as its boot report.
const uint8_t WIRED[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
    0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
    0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xC0, 0xC0};

// Report ID 2, 3 buttons, X and Y packed as 12 bits each, 8-bit wheel.
const uint8_t COMPACT[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03,
    0x75, 0x01, 0x81, 0x02, 0x95, 0x05, 0x75, 0x01, 0x81, 0x01, 0x05, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x16, 0x01, 0xF8, 0x26, 0xFF, 0x07, 0x75, 0x0C,
    0x95, 0x02, 0x81, 0x06, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08,
    0x95, 0x01, 0x81, 0x06, 0xC0, 0xC0};

// The wired mouse without its wheel: 3 bytes.
const uint8_t NO_WHEEL[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
    0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
    0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0};

// The wired mouse with its axis globals wrapped in Push/Pop.
const uint8_t PUSH_POP[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
    0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0xA4, 0x05, 0x01, 0x09,
    0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95,
    0x03, 0x81, 0x06, 0xB4, 0xC0, 0xC0};

// A mouse collection with buttons and a wheel but no Y.
const uint8_t NO_Y[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
    0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0};

void assertField(uint16_t bitOffset, uint8_t bitSize, const MouseField &field) {
  TEST_ASSERT_EQUAL_UINT16(bitOffset, field.bitOffset);
  TEST_ASSERT_EQUAL_UINT8(bitSize, field.bitSize);
}

MouseInput decoded;

void assertDecoded(MouseDecode expected, const MouseReportLayout &layout,
                   MouseProtocolState state, const uint8_t *report,
                   size_t length) {
  decoded = {};
  TEST_ASSERT_EQUAL_INT(int(expected), int(decodeMouseReport(layout, state, report,
                                                         length, decoded)));
}

void assertInput(uint8_t buttons, int16_t x, int16_t y, int16_t wheel) {
  TEST_ASSERT_EQUAL_HEX8(buttons, decoded.buttons);
  TEST_ASSERT_EQUAL_INT16(x, decoded.x);
  TEST_ASSERT_EQUAL_INT16(y, decoded.y);
  TEST_ASSERT_EQUAL_INT16(wheel, decoded.wheel);
}

MouseReportLayout receiver() {
  return parseMouseReportLayout(RECEIVER, sizeof(RECEIVER));
}
} // namespace

void setUp() {}
void tearDown() {}

void test_receiver_descriptor_gives_the_report_id_1_mouse_layout() {
  TEST_ASSERT_EQUAL(178, sizeof(RECEIVER));
  MouseReportLayout layout = parseMouseReportLayout(RECEIVER, sizeof(RECEIVER));
  TEST_ASSERT_TRUE(layout.recognized);
  TEST_ASSERT_EQUAL_UINT8(1, layout.reportId);
  TEST_ASSERT_EQUAL(7, layout.length);
  assertField(0, 5, layout.buttons);
  assertField(8, 16, layout.x);
  assertField(24, 16, layout.y);
  assertField(40, 8, layout.wheel);
  TEST_ASSERT_TRUE(layout.hasWheel());
}

void test_wired_descriptor_gives_a_4_byte_layout_without_report_id() {
  MouseReportLayout layout = parseMouseReportLayout(WIRED, sizeof(WIRED));
  TEST_ASSERT_TRUE(layout.recognized);
  TEST_ASSERT_EQUAL_UINT8(0, layout.reportId);
  TEST_ASSERT_EQUAL(4, layout.length);
  assertField(0, 3, layout.buttons);
  assertField(8, 8, layout.x);
  assertField(16, 8, layout.y);
  assertField(24, 8, layout.wheel);
}

void test_compact_descriptor_gives_12_bit_x_and_y() {
  MouseReportLayout layout = parseMouseReportLayout(COMPACT, sizeof(COMPACT));
  TEST_ASSERT_TRUE(layout.recognized);
  TEST_ASSERT_EQUAL_UINT8(2, layout.reportId);
  TEST_ASSERT_EQUAL(6, layout.length);
  assertField(0, 3, layout.buttons);
  assertField(8, 12, layout.x);
  assertField(20, 12, layout.y);
  assertField(32, 8, layout.wheel);
}

void test_descriptor_without_wheel_is_recognized_with_no_wheel() {
  MouseReportLayout layout = parseMouseReportLayout(NO_WHEEL, sizeof(NO_WHEEL));
  TEST_ASSERT_TRUE(layout.recognized);
  TEST_ASSERT_EQUAL(3, layout.length);
  TEST_ASSERT_FALSE(layout.hasWheel());
}

void test_descriptor_with_push_and_pop_is_unrecognized() {
  TEST_ASSERT_FALSE(parseMouseReportLayout(PUSH_POP, sizeof(PUSH_POP)).recognized);
}

void test_descriptor_without_y_is_unrecognized() {
  TEST_ASSERT_FALSE(parseMouseReportLayout(NO_Y, sizeof(NO_Y)).recognized);
}

void test_truncated_descriptor_is_unrecognized() {
  TEST_ASSERT_FALSE(parseMouseReportLayout(WIRED, sizeof(WIRED) - 3).recognized);
}

void test_receiver_report_decodes_movement() {
  const uint8_t report[] = {0x01, 0x00, 0xFC, 0xFF, 0x02, 0x00, 0x00};
  assertDecoded(MouseDecode::Layout, receiver(), MouseProtocolState::Report,
                report, sizeof(report));
  assertInput(0, -4, 2, 0);
}

void test_receiver_report_decodes_wheel_down() {
  const uint8_t report[] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF};
  assertDecoded(MouseDecode::Layout, receiver(), MouseProtocolState::Report,
                report, sizeof(report));
  assertInput(0, 0, 0, -1);
}

void test_receiver_report_decodes_side_buttons_and_wide_movement() {
  const uint8_t report[] = {0x01, 0x19, 0x2C, 0x01, 0x00, 0x80, 0x01};
  assertDecoded(MouseDecode::Layout, receiver(), MouseProtocolState::Report,
                report, sizeof(report));
  assertInput(0x19, 300, -32768, 1);
}

void test_compact_report_decodes_negative_12_bit_values() {
  MouseReportLayout layout = parseMouseReportLayout(COMPACT, sizeof(COMPACT));
  const uint8_t left[] = {0x02, 0x01, 0xFB, 0x3F, 0x00, 0xFF};
  assertDecoded(MouseDecode::Layout, layout, MouseProtocolState::Report, left,
                sizeof(left));
  assertInput(0x01, -5, 3, -1);
  const uint8_t up[] = {0x02, 0x00, 0x64, 0x40, 0xED, 0x00};
  assertDecoded(MouseDecode::Layout, layout, MouseProtocolState::Report, up,
                sizeof(up));
  assertInput(0, 100, -300, 0);
}

void test_report_from_another_id_is_dropped() {
  const uint8_t vendor[] = {0x05, 0x00, 0xFC, 0xFF, 0x02, 0x00, 0x00};
  for (MouseProtocolState state :
       {MouseProtocolState::Switching, MouseProtocolState::Report}) {
    assertDecoded(MouseDecode::Dropped, receiver(), state, vendor,
                  sizeof(vendor));
  }
  const uint8_t consumer[] = {0x02, 0xE9, 0x00};
  assertDecoded(MouseDecode::Dropped, receiver(), MouseProtocolState::Report,
                consumer, sizeof(consumer));
}

void test_boot_reports_decode_as_boot_until_report_protocol() {
  const uint8_t three[] = {0x01, 0xFE, 0x03};
  const uint8_t four[] = {0x02, 0x05, 0xFB, 0xFF};
  for (MouseProtocolState state :
       {MouseProtocolState::Boot, MouseProtocolState::Switching}) {
    assertDecoded(MouseDecode::Boot, receiver(), state, three, sizeof(three));
    assertInput(0x01, -2, 3, 0);
    assertDecoded(MouseDecode::Boot, receiver(), state, four, sizeof(four));
    assertInput(0x02, 5, -5, -1);
  }
  assertDecoded(MouseDecode::Dropped, receiver(), MouseProtocolState::Report,
                three, sizeof(three));
}

void test_longer_boot_reports_decode_their_first_4_bytes_in_boot() {
  // Boot reports may carry extra bytes after the first four.
  const uint8_t five[] = {0x01, 0xFE, 0x03, 0xFF, 0x7A};
  assertDecoded(MouseDecode::Boot, receiver(), MouseProtocolState::Boot, five,
                sizeof(five));
  assertInput(0x01, -2, 3, -1);
}

void test_5_byte_reports_are_dropped_while_switching() {
  const uint8_t five[] = {0x01, 0xFE, 0x03, 0xFF, 0x7A};
  assertDecoded(MouseDecode::Dropped, receiver(), MouseProtocolState::Switching,
                five, sizeof(five));
}

void test_boot_reports_of_an_unrecognized_mouse_decode_as_boot() {
  const uint8_t four[] = {0x01, 0x01, 0x02, 0x01};
  assertDecoded(MouseDecode::Boot, MouseReportLayout{}, MouseProtocolState::Boot,
                four, sizeof(four));
  assertInput(0x01, 1, 2, 1);
}

void test_layout_is_not_used_while_in_boot_protocol() {
  // In boot protocol the compact mouse's 6-byte report is a boot report too.
  MouseReportLayout layout = parseMouseReportLayout(COMPACT, sizeof(COMPACT));
  const uint8_t report[] = {0x02, 0x01, 0xFB, 0x3F, 0x00, 0xFF};
  assertDecoded(MouseDecode::Boot, layout, MouseProtocolState::Boot, report,
                sizeof(report));
  assertInput(0x02, 1, -5, 0x3F);
}

void assertDecision(MouseSwitchDecision expected, size_t firstReportLength,
                    const MouseReportLayout &layout) {
  TEST_ASSERT_EQUAL_INT(int(expected),
                        int(decideMouseProtocolSwitch(firstReportLength, layout)));
}

void test_wheelless_boot_report_with_a_wheel_in_the_layout_switches() {
  assertDecision(MouseSwitchDecision::Switch, 3, receiver());
}

void test_first_report_with_a_wheel_byte_stays_in_boot() {
  assertDecision(MouseSwitchDecision::StayNotThreeBytes, 4, receiver());
  assertDecision(MouseSwitchDecision::StayNotThreeBytes, 4,
                 parseMouseReportLayout(WIRED, sizeof(WIRED)));
}

void test_layout_without_wheel_stays_in_boot() {
  assertDecision(MouseSwitchDecision::StayNoWheel, 3,
                 parseMouseReportLayout(NO_WHEEL, sizeof(NO_WHEEL)));
}

void test_unrecognized_layout_stays_in_boot() {
  assertDecision(MouseSwitchDecision::StayUnrecognized, 3,
                 parseMouseReportLayout(PUSH_POP, sizeof(PUSH_POP)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_receiver_descriptor_gives_the_report_id_1_mouse_layout);
  RUN_TEST(test_wired_descriptor_gives_a_4_byte_layout_without_report_id);
  RUN_TEST(test_compact_descriptor_gives_12_bit_x_and_y);
  RUN_TEST(test_descriptor_without_wheel_is_recognized_with_no_wheel);
  RUN_TEST(test_descriptor_with_push_and_pop_is_unrecognized);
  RUN_TEST(test_descriptor_without_y_is_unrecognized);
  RUN_TEST(test_truncated_descriptor_is_unrecognized);
  RUN_TEST(test_receiver_report_decodes_movement);
  RUN_TEST(test_receiver_report_decodes_wheel_down);
  RUN_TEST(test_receiver_report_decodes_side_buttons_and_wide_movement);
  RUN_TEST(test_compact_report_decodes_negative_12_bit_values);
  RUN_TEST(test_report_from_another_id_is_dropped);
  RUN_TEST(test_boot_reports_decode_as_boot_until_report_protocol);
  RUN_TEST(test_longer_boot_reports_decode_their_first_4_bytes_in_boot);
  RUN_TEST(test_5_byte_reports_are_dropped_while_switching);
  RUN_TEST(test_boot_reports_of_an_unrecognized_mouse_decode_as_boot);
  RUN_TEST(test_layout_is_not_used_while_in_boot_protocol);
  RUN_TEST(test_wheelless_boot_report_with_a_wheel_in_the_layout_switches);
  RUN_TEST(test_first_report_with_a_wheel_byte_stays_in_boot);
  RUN_TEST(test_layout_without_wheel_stays_in_boot);
  RUN_TEST(test_unrecognized_layout_stays_in_boot);
  return UNITY_END();
}

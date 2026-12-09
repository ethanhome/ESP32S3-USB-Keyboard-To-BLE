#include "HidInterfaces.h"

namespace {
constexpr uint8_t DESC_INTERFACE = 0x04;
constexpr uint8_t CLASS_HID = 0x03;
constexpr uint8_t SUBCLASS_BOOT = 0x01;
constexpr uint8_t PROTOCOL_KEYBOARD = 0x01;
constexpr uint8_t PROTOCOL_MOUSE = 0x02;

// Interface descriptor fields, as byte offsets.
constexpr size_t NUMBER = 2, ALTERNATE = 3, CLASS = 5, SUBCLASS = 6,
                 PROTOCOL = 7, INTERFACE_LENGTH = 9;

/** @brief Calls visit(number, protocol) for each boot HID interface. */
template <typename Visit>
void forEachBootInterface(const uint8_t *config, size_t length, Visit visit) {
  size_t offset = 0;
  // Every descriptor starts with bLength and bDescriptorType.
  while (offset + 2 <= length) {
    const uint8_t *desc = config + offset;
    const uint8_t descLength = desc[0];
    if (descLength < 2 || offset + descLength > length)
      return;
    if (desc[1] == DESC_INTERFACE && descLength >= INTERFACE_LENGTH &&
        desc[ALTERNATE] == 0 && desc[CLASS] == CLASS_HID &&
        desc[SUBCLASS] == SUBCLASS_BOOT)
      visit(desc[NUMBER], desc[PROTOCOL]);
    offset += descLength;
  }
}
} // namespace

HidInterfaceUse chooseHidInterface(const uint8_t *config, size_t length,
                                   uint8_t interfaceNumber, bool mouseEnabled) {
  uint8_t protocol = 0;
  bool deviceHasKeyboard = false;
  forEachBootInterface(config, length, [&](uint8_t number, uint8_t proto) {
    if (number == interfaceNumber)
      protocol = proto;
    if (proto == PROTOCOL_KEYBOARD)
      deviceHasKeyboard = true;
  });

  if (protocol == PROTOCOL_KEYBOARD)
    return HidInterfaceUse::Keyboard;
  if (protocol != PROTOCOL_MOUSE)
    return HidInterfaceUse::Skip;
  if (!mouseEnabled)
    return HidInterfaceUse::SkipMouseOff;
  if (deviceHasKeyboard)
    return HidInterfaceUse::SkipMouseOnKeyboard;
  return HidInterfaceUse::Mouse;
}

#include "MouseReportFormat.h"

namespace {
constexpr uint16_t PAGE_GENERIC_DESKTOP = 0x01;
constexpr uint16_t PAGE_BUTTON = 0x09;
constexpr uint16_t USAGE_MOUSE = 0x02;
constexpr uint16_t USAGE_X = 0x30;
constexpr uint16_t USAGE_Y = 0x31;
constexpr uint16_t USAGE_WHEEL = 0x38;

constexpr uint8_t TYPE_MAIN = 0;
constexpr uint8_t TYPE_GLOBAL = 1;
constexpr uint8_t TYPE_LOCAL = 2;

constexpr uint8_t MAIN_INPUT = 0x8;
constexpr uint8_t MAIN_OUTPUT = 0x9;
constexpr uint8_t MAIN_COLLECTION = 0xA;
constexpr uint8_t MAIN_FEATURE = 0xB;
constexpr uint8_t MAIN_END_COLLECTION = 0xC;

constexpr uint8_t GLOBAL_USAGE_PAGE = 0x0;
constexpr uint8_t GLOBAL_LOGICAL_MIN = 0x1;
constexpr uint8_t GLOBAL_UNIT = 0x6;
constexpr uint8_t GLOBAL_REPORT_SIZE = 0x7;
constexpr uint8_t GLOBAL_REPORT_ID = 0x8;
constexpr uint8_t GLOBAL_REPORT_COUNT = 0x9;

constexpr uint8_t LOCAL_USAGE = 0x0;
constexpr uint8_t LOCAL_USAGE_MIN = 0x1;
constexpr uint8_t LOCAL_USAGE_MAX = 0x2;
constexpr uint8_t LOCAL_DESIGNATOR_INDEX = 0x3;
constexpr uint8_t LOCAL_DESIGNATOR_MAX = 0x5;
constexpr uint8_t LOCAL_STRING_INDEX = 0x7;
constexpr uint8_t LOCAL_STRING_MAX = 0x9;

constexpr uint8_t INPUT_CONSTANT = 0x01;
constexpr uint8_t INPUT_VARIABLE = 0x02;
constexpr uint8_t COLLECTION_APPLICATION = 0x01;

constexpr size_t MAX_USAGES = 16;
constexpr size_t MAX_DEPTH = 8;
/** Longer mouse reports than this are not ones we understand. */
constexpr uint32_t MAX_MOUSE_BITS = 64 * 8;
constexpr uint8_t MIN_AXIS_BITS = 8;
constexpr uint8_t MAX_AXIS_BITS = 16;

/** Usage with its page in the high 16 bits, as an extended usage. */
using Usage = uint32_t;

Usage usageOn(uint16_t page, uint16_t id) { return (Usage(page) << 16) | id; }

struct Locals {
  Usage usages[MAX_USAGES];
  size_t usageCount;
  Usage usageMin;
  Usage usageMax;
  bool hasRange;

  /** Usage of the field at `index` in a main item. */
  Usage at(uint32_t index) const {
    if (hasRange) {
      Usage usage = usageMin + index;
      return usage > usageMax ? usageMax : usage;
    }
    if (usageCount == 0) return 0;
    return usages[index < usageCount ? size_t(index) : usageCount - 1];
  }
};

/** Parses one descriptor; any unsupported item makes it unrecognized. */
class Parser {
public:
  MouseReportLayout run(const uint8_t *data, size_t length) {
    size_t pos = 0;
    while (pos < length && _ok) {
      uint8_t prefix = data[pos++];
      if (prefix == 0xFE) return unrecognized(); // Long item.
      size_t size = prefix & 0x03;
      if (size == 3) size = 4;
      if (pos + size > length) return unrecognized();
      uint32_t value = 0;
      for (size_t i = 0; i < size; i++) value |= uint32_t(data[pos + i]) << (8 * i);
      pos += size;
      item((prefix >> 2) & 0x03, prefix >> 4, value, size);
    }
    if (!_ok || _depth != 0 || !_foundMouse) return unrecognized();
    if (_layout.x.bitSize == 0 || _layout.y.bitSize == 0) return unrecognized();
    _layout.recognized = true;
    _layout.length = (_mouseBits + 7) / 8 + (_layout.reportId != 0 ? 1 : 0);
    return _layout;
  }

private:
  MouseReportLayout _layout = {};
  bool _ok = true;
  uint16_t _usagePage = 0;
  uint32_t _reportSize = 0;
  uint32_t _reportCount = 0;
  uint8_t _reportId = 0;
  Locals _locals = {};
  size_t _depth = 0;
  /** Depth of the mouse collection's contents; 0 when outside it. */
  size_t _mouseDepth = 0;
  bool _foundMouse = false;
  bool _mouseIdKnown = false;
  uint32_t _mouseBits = 0;

  MouseReportLayout unrecognized() {
    _ok = false;
    return MouseReportLayout{};
  }

  Usage extended(uint32_t value, size_t size) const {
    return size == 4 ? value : usageOn(_usagePage, uint16_t(value));
  }

  void item(uint8_t type, uint8_t tag, uint32_t value, size_t size) {
    switch (type) {
    case TYPE_MAIN:
      mainItem(tag, value);
      _locals = {};
      break;
    case TYPE_GLOBAL:
      globalItem(tag, value);
      break;
    case TYPE_LOCAL:
      localItem(tag, value, size);
      break;
    default:
      _ok = false;
    }
  }

  void globalItem(uint8_t tag, uint32_t value) {
    if (tag == GLOBAL_USAGE_PAGE) {
      _usagePage = uint16_t(value);
    } else if (tag == GLOBAL_REPORT_SIZE) {
      _reportSize = value;
    } else if (tag == GLOBAL_REPORT_COUNT) {
      _reportCount = value;
    } else if (tag == GLOBAL_REPORT_ID) {
      if (value == 0 || value > 0xFF) _ok = false;
      _reportId = uint8_t(value);
    } else if (tag < GLOBAL_LOGICAL_MIN || tag > GLOBAL_UNIT) {
      _ok = false; // Push, Pop and reserved tags.
    }
  }

  void localItem(uint8_t tag, uint32_t value, size_t size) {
    if (tag == LOCAL_USAGE) {
      if (_locals.usageCount == MAX_USAGES) {
        _ok = false;
        return;
      }
      _locals.usages[_locals.usageCount++] = extended(value, size);
    } else if (tag == LOCAL_USAGE_MIN) {
      _locals.usageMin = extended(value, size);
      _locals.hasRange = true;
    } else if (tag == LOCAL_USAGE_MAX) {
      _locals.usageMax = extended(value, size);
      _locals.hasRange = true;
    } else if (!(tag >= LOCAL_DESIGNATOR_INDEX && tag <= LOCAL_DESIGNATOR_MAX) &&
               !(tag >= LOCAL_STRING_INDEX && tag <= LOCAL_STRING_MAX)) {
      _ok = false; // Delimiter and reserved tags.
    }
  }

  void mainItem(uint8_t tag, uint32_t value) {
    switch (tag) {
    case MAIN_COLLECTION:
      openCollection(uint8_t(value));
      break;
    case MAIN_END_COLLECTION:
      if (_depth == 0) {
        _ok = false;
        return;
      }
      if (_mouseDepth == _depth) _mouseDepth = 0;
      _depth--;
      break;
    case MAIN_INPUT:
      input(value);
      break;
    case MAIN_OUTPUT:
    case MAIN_FEATURE:
      break;
    default:
      _ok = false;
    }
  }

  void openCollection(uint8_t kind) {
    if (_depth == MAX_DEPTH) {
      _ok = false;
      return;
    }
    _depth++;
    bool isMouse = _depth == 1 && kind == COLLECTION_APPLICATION &&
                   _locals.at(0) == usageOn(PAGE_GENERIC_DESKTOP, USAGE_MOUSE);
    if (isMouse && !_foundMouse) {
      _foundMouse = true;
      _mouseDepth = _depth;
    }
  }

  void input(uint32_t flags) {
    if (_mouseDepth == 0) return;
    if (!_mouseIdKnown) {
      _layout.reportId = _reportId;
      _mouseIdKnown = true;
    }
    if (_reportId != _layout.reportId) return; // Another report in the mouse.
    if (_reportSize > MAX_MOUSE_BITS || _reportCount > MAX_MOUSE_BITS ||
        _mouseBits + _reportSize * _reportCount > MAX_MOUSE_BITS) {
      _ok = false;
      return;
    }
    bool data = (flags & INPUT_CONSTANT) == 0 && (flags & INPUT_VARIABLE) != 0;
    for (uint32_t i = 0; i < _reportCount && _ok; i++) {
      if (data) field(_locals.at(i), uint16_t(_mouseBits));
      _mouseBits += _reportSize;
    }
  }

  void field(Usage usage, uint16_t offset) {
    uint16_t page = uint16_t(usage >> 16);
    uint16_t id = uint16_t(usage);
    if (page == PAGE_BUTTON) {
      button(id, offset);
    } else if (page == PAGE_GENERIC_DESKTOP && id == USAGE_X) {
      axis(_layout.x, offset);
    } else if (page == PAGE_GENERIC_DESKTOP && id == USAGE_Y) {
      axis(_layout.y, offset);
    } else if (page == PAGE_GENERIC_DESKTOP && id == USAGE_WHEEL) {
      axis(_layout.wheel, offset);
    }
  }

  /** Buttons 1..8 must be one-bit fields that follow each other. */
  void button(uint16_t number, uint16_t offset) {
    if (number < 1 || number > 8) return;
    MouseField &buttons = _layout.buttons;
    if (_reportSize != 1) {
      _ok = false;
    } else if (number == 1 && buttons.bitSize == 0) {
      buttons = {offset, 1};
    } else if (number == buttons.bitSize + 1 && buttons.bitSize != 0 &&
               offset == buttons.bitOffset + buttons.bitSize) {
      buttons.bitSize++;
    } else {
      _ok = false;
    }
  }

  void axis(MouseField &axis, uint16_t offset) {
    if (axis.bitSize != 0 || _reportSize < MIN_AXIS_BITS ||
        _reportSize > MAX_AXIS_BITS) {
      _ok = false;
      return;
    }
    axis = {offset, uint8_t(_reportSize)};
  }
};
} // namespace

MouseReportLayout parseMouseReportLayout(const uint8_t *descriptor,
                                         size_t length) {
  return Parser().run(descriptor, length);
}

namespace {
/** Reads a little-endian bit field; the value is never wider than 16 bits. */
uint16_t readBits(const uint8_t *data, const MouseField &field) {
  uint32_t value = 0;
  for (uint8_t i = 0; i < field.bitSize; i++) {
    uint16_t bit = field.bitOffset + i;
    if (data[bit / 8] & (1u << (bit % 8))) value |= 1u << i;
  }
  return uint16_t(value);
}

int16_t readSigned(const uint8_t *data, const MouseField &field) {
  if (field.bitSize == 0) return 0;
  uint32_t value = readBits(data, field);
  uint32_t sign = 1u << (field.bitSize - 1);
  return int16_t(int32_t(value ^ sign) - int32_t(sign));
}

bool matchesLayout(const MouseReportLayout &layout, const uint8_t *report,
                   size_t length) {
  return layout.recognized && length == layout.length &&
         (layout.reportId == 0 || report[0] == layout.reportId);
}
} // namespace

MouseDecode decodeMouseReport(const MouseReportLayout &layout,
                              MouseProtocolState state, const uint8_t *report,
                              size_t length, MouseInput &out) {
  if (state != MouseProtocolState::Boot &&
      matchesLayout(layout, report, length)) {
    const uint8_t *data = layout.reportId != 0 ? report + 1 : report;
    out.buttons = uint8_t(readBits(data, layout.buttons));
    out.x = readSigned(data, layout.x);
    out.y = readSigned(data, layout.y);
    out.wheel = readSigned(data, layout.wheel);
    return MouseDecode::Layout;
  }
  // In Boot, any report of 3 bytes or more is a boot report: the spec lets
  // a mouse append bytes after the first four. While switching, only 3 or 4
  // bytes, so other report-protocol reports (vendor ID 5) are not taken.
  const bool bootReport =
      state == MouseProtocolState::Boot
          ? length >= 3
          : state == MouseProtocolState::Switching &&
                (length == 3 || length == 4);
  if (bootReport) {
    out.buttons = report[0];
    out.x = int8_t(report[1]);
    out.y = int8_t(report[2]);
    out.wheel = length >= 4 ? int8_t(report[3]) : 0;
    return MouseDecode::Boot;
  }
  return MouseDecode::Dropped;
}

MouseSwitchDecision decideMouseProtocolSwitch(size_t firstReportLength,
                                              const MouseReportLayout &layout) {
  if (firstReportLength != 3) return MouseSwitchDecision::StayNotThreeBytes;
  if (!layout.recognized) return MouseSwitchDecision::StayUnrecognized;
  if (!layout.hasWheel()) return MouseSwitchDecision::StayNoWheel;
  return MouseSwitchDecision::Switch;
}

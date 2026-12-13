#pragma once
#include <stddef.h>
#include <stdint.h>

/** @brief Where one value sits in a mouse report, after the report ID byte. */
struct MouseField {
  uint16_t bitOffset;
  uint8_t bitSize; ///< 0 when the report has no such value.
};

/** @brief The mouse report of a HID interface in report protocol. */
struct MouseReportLayout {
  bool recognized;  ///< false: the descriptor is not one we understand.
  uint8_t reportId; ///< 0 when the interface has no report IDs.
  size_t length;    ///< Bytes in one mouse report, report ID included.
  MouseField buttons; ///< Button 1 in the lowest bit; at most 8 buttons.
  MouseField x;
  MouseField y;
  MouseField wheel;
  bool hasWheel() const { return wheel.bitSize != 0; }
};

/** @brief Reads the mouse report layout out of a HID report descriptor. */
MouseReportLayout parseMouseReportLayout(const uint8_t *descriptor,
                                         size_t length);

/** @brief One mouse report, decoded from either protocol. */
struct MouseInput {
  uint8_t buttons; ///< Button bits, button 1 in bit 0.
  int16_t x;
  int16_t y;
  int16_t wheel;
};

/** @brief Which protocol a mouse interface is in during one connection. */
enum class MouseProtocolState {
  Boot,      ///< Opened in boot protocol; no switch requested.
  Switching, ///< SET_PROTOCOL(REPORT) sent; no report-protocol report yet.
  Report,    ///< A report-protocol report has arrived.
};

/** @brief How a raw report was decoded. */
enum class MouseDecode {
  Layout,  ///< Decoded by the layout; the caller moves the state to Report.
  Boot,    ///< Decoded as a 3- or 4-byte boot report.
  Dropped, ///< Not a mouse report; nothing was decoded.
};

/**
 * @brief Decodes one raw report from a mouse interface.
 *
 * Outside Boot, a report as long as the layout's that starts with its report
 * ID (if it has one) is decoded by the layout. Otherwise it is decoded as a
 * boot report, the 4th byte being the wheel, if it has 3 bytes or more in
 * Boot (bytes after the 4th are ignored), or 3 or 4 bytes while Switching.
 * Everything else, such as reports with other report IDs, is dropped.
 *
 * @param layout The interface's parsed layout; may be unrecognized.
 * @param out Set only when the report is not dropped.
 */
MouseDecode decodeMouseReport(const MouseReportLayout &layout,
                              MouseProtocolState state, const uint8_t *report,
                              size_t length, MouseInput &out);

/** @brief Whether to switch a boot mouse interface to report protocol. */
enum class MouseSwitchDecision {
  Switch,
  StayNotThreeBytes, ///< The first report is not a wheelless 3-byte boot report.
  StayUnrecognized,  ///< The report descriptor is not one we understand.
  StayNoWheel,       ///< The report descriptor has no wheel either.
};

/**
 * @brief Decides, on an interface's first report, whether to switch it to
 * report protocol: only a 3-byte boot report, whose wheel the device drops,
 * with a recognized layout that has a wheel. See ADR 0002.
 */
MouseSwitchDecision decideMouseProtocolSwitch(size_t firstReportLength,
                                              const MouseReportLayout &layout);

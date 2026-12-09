#pragma once
#include <stdint.h>

/**
 * @brief One line received on the serial port, as used by the hardware
 * self-test:
 *   "switch N"       press Scroll Lock + N (N = 1-3)
 *   "inject on"      allow "key" and "mouse" commands (Serial Inject)
 *   "inject off"     refuse them again
 *   "key MM K1..K6"  feed one keyboard boot report: the modifier byte and six
 *                    key codes, each exactly two hex digits, single spaces
 *   "mouse BB XX YY WW"  feed one mouse report: the button byte, then X, Y and
 *                    wheel as signed bytes in two's complement (FF = -1),
 *                    same hex format as "key"
 *   "mouseN BB XX YY WW" the same from injected mouse N (1-9); plain "mouse"
 *                    is mouse 1
 *   "mouse[N] gone"  injected mouse N went away, as if unplugged
 */
struct SerialCommand {
  enum Type { Blank, Unknown, Switch, InjectOn, InjectOff, Key, Mouse,
              MouseGone };
  Type type;
  uint8_t slot;      ///< Target slot number 1-3 for Switch, otherwise 0.
  uint8_t modifiers; ///< Modifier byte for Key, otherwise 0.
  uint8_t keys[6];   ///< Key codes for Key, otherwise all 0.
  uint8_t buttons;   ///< Button byte for Mouse, otherwise 0.
  int8_t x;          ///< X movement for Mouse, otherwise 0.
  int8_t y;          ///< Y movement for Mouse, otherwise 0.
  int8_t wheel;      ///< Wheel movement for Mouse, otherwise 0.
  uint8_t mouse;     ///< Injected mouse number 1-9 for Mouse and MouseGone.
};

/**
 * @brief Parses one serial line. Surrounding whitespace (including CR/LF) is
 * ignored; command words match exactly and case-sensitively.
 */
SerialCommand parseSerialCommand(const char *line);

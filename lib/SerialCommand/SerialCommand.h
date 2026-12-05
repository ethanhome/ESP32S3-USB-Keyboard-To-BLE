#pragma once
#include <stdint.h>

/**
 * @brief One line received on the serial port, as used by the hardware
 * self-test. The whole command surface is deliberately one command:
 *   "switch N"  press Scroll Lock + N (N = 1-3)
 */
struct SerialCommand {
  enum Type { Blank, Unknown, Switch };
  Type type;
  uint8_t slot; ///< Target slot number 1-3 for Switch, otherwise 0.
};

/**
 * @brief Parses one serial line. Surrounding whitespace (including CR/LF) is
 * ignored; matching is exact and case-sensitive.
 */
SerialCommand parseSerialCommand(const char *line);

#include "SerialCommand.h"
#include <ctype.h>
#include <string.h>

namespace {
bool isSpace(char c) { return isspace(static_cast<unsigned char>(c)); }
} // namespace

SerialCommand parseSerialCommand(const char *line) {
  while (isSpace(*line))
    line++;
  size_t length = strlen(line);
  while (length > 0 && isSpace(line[length - 1]))
    length--;

  if (length == 0)
    return {SerialCommand::Blank, 0};

  static const char SWITCH[] = "switch ";
  const size_t prefixLength = sizeof(SWITCH) - 1;
  if (length == prefixLength + 1 && strncmp(line, SWITCH, prefixLength) == 0) {
    const char digit = line[prefixLength];
    if (digit >= '1' && digit <= '3')
      return {SerialCommand::Switch, static_cast<uint8_t>(digit - '0')};
  }
  return {SerialCommand::Unknown, 0};
}

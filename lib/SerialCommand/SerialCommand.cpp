#include "SerialCommand.h"
#include <ctype.h>
#include <string.h>

namespace {
bool isSpace(char c) { return isspace(static_cast<unsigned char>(c)); }

int hexValue(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

bool equalsWord(const char *line, size_t length, const char *word) {
  return length == strlen(word) && strncmp(line, word, length) == 0;
}

// "key MM K1 K2 K3 K4 K5 K6": the modifier byte and six key codes, each a
// field of one space and two hex digits after the word.
bool parseKey(const char *line, size_t length, SerialCommand &cmd) {
  static const char KEY[] = "key";
  const size_t wordLength = sizeof(KEY) - 1;
  const size_t byteCount = 1 + sizeof(cmd.keys);
  const size_t fieldWidth = 3;
  if (length != wordLength + byteCount * fieldWidth ||
      strncmp(line, KEY, wordLength) != 0)
    return false;

  uint8_t bytes[byteCount];
  for (size_t i = 0; i < byteCount; i++) {
    const char *field = line + wordLength + i * fieldWidth;
    const int high = hexValue(field[1]);
    const int low = hexValue(field[2]);
    if (field[0] != ' ' || high < 0 || low < 0)
      return false;
    bytes[i] = static_cast<uint8_t>(high << 4 | low);
  }
  cmd.type = SerialCommand::Key;
  cmd.modifiers = bytes[0];
  memcpy(cmd.keys, bytes + 1, sizeof(cmd.keys));
  return true;
}
} // namespace

SerialCommand parseSerialCommand(const char *line) {
  while (isSpace(*line))
    line++;
  size_t length = strlen(line);
  while (length > 0 && isSpace(line[length - 1]))
    length--;

  SerialCommand cmd = {SerialCommand::Unknown, 0, 0, {}};
  if (length == 0) {
    cmd.type = SerialCommand::Blank;
    return cmd;
  }
  if (equalsWord(line, length, "inject on")) {
    cmd.type = SerialCommand::InjectOn;
    return cmd;
  }
  if (equalsWord(line, length, "inject off")) {
    cmd.type = SerialCommand::InjectOff;
    return cmd;
  }
  if (parseKey(line, length, cmd))
    return cmd;

  static const char SWITCH[] = "switch ";
  const size_t prefixLength = sizeof(SWITCH) - 1;
  if (length == prefixLength + 1 && strncmp(line, SWITCH, prefixLength) == 0) {
    const char digit = line[prefixLength];
    if (digit >= '1' && digit <= '3') {
      cmd.type = SerialCommand::Switch;
      cmd.slot = static_cast<uint8_t>(digit - '0');
    }
  }
  return cmd;
}

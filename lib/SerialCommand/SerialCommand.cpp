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

// "<word> B1 B2 ...": exactly `count` bytes, each a field of one space and
// two hex digits after the word.
bool parseBytes(const char *line, size_t length, const char *word,
                uint8_t *bytes, size_t count) {
  const size_t wordLength = strlen(word);
  const size_t fieldWidth = 3;
  if (length != wordLength + count * fieldWidth ||
      strncmp(line, word, wordLength) != 0)
    return false;

  for (size_t i = 0; i < count; i++) {
    const char *field = line + wordLength + i * fieldWidth;
    const int high = hexValue(field[1]);
    const int low = hexValue(field[2]);
    if (field[0] != ' ' || high < 0 || low < 0)
      return false;
    bytes[i] = static_cast<uint8_t>(high << 4 | low);
  }
  return true;
}

// "key MM K1 K2 K3 K4 K5 K6": the modifier byte and six key codes.
bool parseKey(const char *line, size_t length, SerialCommand &cmd) {
  uint8_t bytes[1 + sizeof(cmd.keys)];
  if (!parseBytes(line, length, "key", bytes, sizeof(bytes)))
    return false;
  cmd.type = SerialCommand::Key;
  cmd.modifiers = bytes[0];
  memcpy(cmd.keys, bytes + 1, sizeof(cmd.keys));
  return true;
}

// "mouse" or "mouseN" (N = 1-9, "mouse" is mouse 1): sets cmd.mouse and
// returns the length of the word, or 0 if the line does not start with it.
size_t parseMouseWord(const char *line, size_t length, SerialCommand &cmd) {
  static const char WORD[] = "mouse";
  const size_t wordLength = sizeof(WORD) - 1;
  if (length < wordLength || strncmp(line, WORD, wordLength) != 0)
    return 0;
  if (length > wordLength && line[wordLength] >= '1' &&
      line[wordLength] <= '9') {
    cmd.mouse = static_cast<uint8_t>(line[wordLength] - '0');
    return wordLength + 1;
  }
  cmd.mouse = 1;
  return wordLength;
}

// "mouse[N] BB XX YY WW": the button byte, then X, Y and wheel as signed
// bytes; "mouse[N] gone": that mouse went away.
bool parseMouse(const char *line, size_t length, SerialCommand &cmd) {
  const size_t wordLength = parseMouseWord(line, length, cmd);
  if (wordLength == 0)
    return false;
  const char *rest = line + wordLength;
  const size_t restLength = length - wordLength;
  if (equalsWord(rest, restLength, " gone")) {
    cmd.type = SerialCommand::MouseGone;
    return true;
  }
  uint8_t bytes[4];
  if (!parseBytes(rest, restLength, "", bytes, sizeof(bytes))) {
    cmd.mouse = 0;
    return false;
  }
  cmd.type = SerialCommand::Mouse;
  cmd.buttons = bytes[0];
  cmd.x = static_cast<int8_t>(bytes[1]);
  cmd.y = static_cast<int8_t>(bytes[2]);
  cmd.wheel = static_cast<int8_t>(bytes[3]);
  return true;
}
} // namespace

SerialCommand parseSerialCommand(const char *line) {
  while (isSpace(*line))
    line++;
  size_t length = strlen(line);
  while (length > 0 && isSpace(line[length - 1]))
    length--;

  SerialCommand cmd = {SerialCommand::Unknown, 0, 0, {}, 0, 0, 0, 0, 0};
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
  if (parseKey(line, length, cmd) || parseMouse(line, length, cmd))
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

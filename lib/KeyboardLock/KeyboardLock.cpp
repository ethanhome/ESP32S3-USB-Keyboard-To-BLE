#include "KeyboardLock.h"
#include <string.h>

namespace {
constexpr uint8_t SCROLL_LOCK = 0x47;
constexpr uint8_t KEY_L = 0x0F;

bool contains(const uint8_t *keys, uint8_t key) {
  for (int i = 0; i < 6; i++)
    if (keys[i] == key)
      return true;
  return false;
}

// Exactly Scroll Lock and L, nothing else: a child mashing several keys at
// once must not unlock the keyboard.
bool isLockCombo(const uint8_t *keys, uint8_t modifiers) {
  int pressed = 0;
  for (int i = 0; i < 6; i++)
    if (keys[i] != 0)
      pressed++;
  return modifiers == 0 && pressed == 2 && contains(keys, SCROLL_LOCK) &&
         contains(keys, KEY_L);
}
} // namespace

KeyboardLock::Action KeyboardLock::onReport(const uint8_t *keys,
                                            uint8_t modifiers) {
  const bool wasLockCombo = isLockCombo(_lastKeys, _lastModifiers);
  bool newPress = (modifiers & ~_lastModifiers) != 0;
  for (int i = 0; i < 6; i++)
    if (keys[i] != 0 && !contains(_lastKeys, keys[i]))
      newPress = true;
  memcpy(_lastKeys, keys, sizeof(_lastKeys));
  _lastModifiers = modifiers;

  if (isLockCombo(keys, modifiers)) {
    if (wasLockCombo)
      return Block;
    _locked = !_locked;
    return _locked ? Lock : Unlock;
  }
  if (_locked)
    return newPress ? BlockAndFlash : Block;
  return Forward;
}

#include "InputLock.h"
#include <string.h>

namespace {
constexpr uint8_t SCROLL_LOCK = InputLock::KEY_SCROLL_LOCK;
constexpr uint8_t KEY_L = InputLock::KEY_L;

bool contains(const uint8_t *keys, uint8_t key) {
  for (int i = 0; i < 6; i++)
    if (keys[i] == key)
      return true;
  return false;
}

// Exactly Scroll Lock and L, nothing else: a child mashing several keys at
// once must not unlock.
bool isLockCombo(const uint8_t *keys, uint8_t modifiers) {
  int pressed = 0;
  for (int i = 0; i < 6; i++)
    if (keys[i] != 0)
      pressed++;
  return modifiers == 0 && pressed == 2 && contains(keys, SCROLL_LOCK) &&
         contains(keys, KEY_L);
}
// Scroll Lock and/or L at most: the only states the combo can be pressed from.
bool isComboPrefix(const uint8_t *keys, uint8_t modifiers) {
  for (int i = 0; i < 6; i++)
    if (keys[i] != 0 && keys[i] != SCROLL_LOCK && keys[i] != KEY_L)
      return false;
  return modifiers == 0 && !isLockCombo(keys, modifiers);
}
} // namespace

InputLock::Action InputLock::onReport(const uint8_t *keys,
                                      uint8_t modifiers) {
  // Holding the combo, or releasing extra keys down to it, is not a new press.
  const bool canPressCombo = isComboPrefix(_lastKeys, _lastModifiers);
  bool newPress = (modifiers & ~_lastModifiers) != 0;
  for (int i = 0; i < 6; i++)
    if (keys[i] != 0 && !contains(_lastKeys, keys[i]))
      newPress = true;
  memcpy(_lastKeys, keys, sizeof(_lastKeys));
  _lastModifiers = modifiers;

  if (isLockCombo(keys, modifiers)) {
    if (!canPressCombo)
      return Block;
    _locked = !_locked;
    _awaitingComboRelease = !_locked;
    return _locked ? Lock : Unlock;
  }
  // Right after unlocking, Scroll Lock or L may still be held; forwarding them
  // would type an "l" or toggle Scroll Lock on the computer.
  if (_awaitingComboRelease) {
    if (contains(keys, SCROLL_LOCK) || contains(keys, KEY_L))
      return Block;
    _awaitingComboRelease = false;
  }
  if (_locked)
    return newPress ? BlockAndFlash : Block;
  return Forward;
}

InputLock::Action InputLock::onMouseReport(uint8_t buttons) {
  // Tracked while unlocked too, so a button held into the lock is not a press.
  const bool newPress = (buttons & ~_lastMouseButtons) != 0;
  _lastMouseButtons = buttons;
  if (!_locked)
    return Forward;
  return newPress ? BlockAndFlash : Block;
}

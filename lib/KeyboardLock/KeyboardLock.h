#pragma once
#include <stdint.h>

/**
 * @brief Keyboard Lock: decides, report by report, whether keys reach the
 * computer. The Lock Combo (exactly Scroll Lock + L, no modifiers, either
 * order) toggles the lock once per press; while locked nothing else gets
 * through. The state lives in RAM only, so a restart unlocks.
 */
class KeyboardLock {
public:
  /** HID usage IDs, kept here so the library builds without TinyUSB. */
  static constexpr uint8_t KEY_SCROLL_LOCK = 0x47;
  static constexpr uint8_t KEY_L = 0x0F;

  enum Action {
    Forward,       ///< Not locked: pass the report on as usual.
    Lock,          ///< Just locked: release every key on the computer.
    Unlock,        ///< Just unlocked: drop this report.
    Block,         ///< Drop this report.
    BlockAndFlash, ///< Locked and a key went down: drop it, flash the LED.
  };

  /** @brief Feeds one boot-protocol report: 6 key codes and the modifier byte. */
  Action onReport(const uint8_t keys[6], uint8_t modifiers);
  /** @brief Whether keys are currently kept from the computer. */
  bool isLocked() const { return _locked; }

private:
  bool _locked = false;
  bool _awaitingComboRelease = false;
  uint8_t _lastKeys[6] = {};
  uint8_t _lastModifiers = 0;
};

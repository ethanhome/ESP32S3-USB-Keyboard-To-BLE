#pragma once
#include <stdint.h>

/**
 * @brief Input Lock: decides, report by report, whether keys and mouse input
 * reach the computer. The Lock Combo (exactly Scroll Lock + L, no modifiers,
 * either order) toggles the lock once per press; while locked nothing else
 * gets through, from the keyboard or the mouse. Only the keyboard locks and
 * unlocks. The state lives in RAM only, so a restart unlocks.
 */
class InputLock {
public:
  /** HID usage IDs, kept here so the library builds without TinyUSB. */
  static constexpr uint8_t KEY_SCROLL_LOCK = 0x47;
  static constexpr uint8_t KEY_L = 0x0F;

  enum Action {
    Forward,       ///< Not locked: pass the report on as usual.
    Lock,          ///< Just locked: release every key and mouse button.
    Unlock,        ///< Just unlocked: drop this report.
    Block,         ///< Drop this report.
    BlockAndFlash, ///< Locked and a key or button went down: drop it, flash.
  };

  /** @brief Feeds one boot-protocol report: 6 key codes and the modifier byte. */
  Action onReport(const uint8_t keys[6], uint8_t modifiers);
  /**
   * @brief Feeds one boot mouse report's button byte; movement and the wheel
   * need no inspection. Returns Forward, Block or BlockAndFlash only: mouse
   * reports never lock or unlock.
   */
  Action onMouseReport(uint8_t buttons);
  /** @brief Whether input is currently kept from the computer. */
  bool isLocked() const { return _locked; }

private:
  bool _locked = false;
  bool _awaitingComboRelease = false;
  uint8_t _lastKeys[6] = {};
  uint8_t _lastModifiers = 0;
  uint8_t _lastMouseButtons = 0;
};

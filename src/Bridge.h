/**
 * @file Bridge.h
 * @brief The application logic that bridges USB HID keyboard inputs to BLE HID outputs.
 * Also handles device slot switching logic.
 */

#ifndef BRIDGE_H
#define BRIDGE_H

#include "BLEManager.h"
#include "Config.h"
#include "USBManager.h"
#include <Arduino.h>
#include <InputLock.h>
#include <LedPattern.h>
#include <MouseMerger.h>
#include <Preferences.h>
#include <SerialCommand.h>
#include <SerialInject.h>
#include <atomic>

class Bridge {
public:
  /**
   * @brief Initializes the application: loads preferences, bonds, BLE, and USB.
   */
  static void begin();

  /**
   * @brief Main loop hook; USB and BLE are handled by background tasks.
   */
  static void loop();

  /**
   * @brief Switches the active device slot, saves bonds, and restarts the
   * ESP32.
   * @param slot New slot index (0-based).
   */
  static void switchToSlot(uint8_t slot);

private:
  static uint8_t _currentSlot;
  static BLEManager _bleManager;
  static Preferences _preferences;
  static InputLock _inputLock;
  static LedPattern _ledPattern;
  static SerialInject _serialInject;
  /** @brief Whether the last injected report still holds a key or modifier. */
  static bool _injectedKeysHeld;
  static bool _ledOn;
  /** @brief LedPattern::Kind requested by the USB task, or -1 for none. */
  static std::atomic<int> _pendingLed;
  /** @brief Written by the USB task, read by the loop; guarded by
   * _mouseMutex, which also covers sending mouse reports so a release cannot
   * be overtaken by a report taken before it. */
  static MouseMerger _mouseMerger;
  static SemaphoreHandle_t _mouseMutex;

  /** @brief Callback for processing USB keyboard reports. */
  static void onKeyboardReport(const uint8_t *data, size_t length);

  /**
   * @brief Callback for boot mouse reports: buttons, X, Y and, when the report
   * is long enough, the wheel. Dropped while Input Lock is on; never switches
   * slots, locks or unlocks.
   */
  static void onMouseReport(MouseId mouse, const uint8_t *data, size_t length);

  /** @brief Callback for a mouse that went away; releases its buttons. */
  static void onMouseGone(MouseId mouse);

  /**
   * @brief Sends the merged mouse reports waiting in MouseMerger; drops them
   * while no computer is connected. Runs on the loop task.
   */
  static void sendMouseReports();

  /** @brief Drops pending mouse reports and releases all mouse buttons on the
   * connected computer. */
  static void releaseMouse();

  /**
   * @brief Sends the signal key for the target slot to the connected computer.
   * @param slot Target slot index (0-based).
   */
  static void sendSwitchSignal(uint8_t slot);

  /**
   * @brief Reads serial input and runs complete command lines (see
   * SerialCommand). Used by the hardware self-test.
   */
  static void pollSerialCommand();

  /**
   * @brief Asks Serial Inject to accept one injection command now; if it is
   * off, says the command was refused.
   */
  static bool acceptInjection(const char *command);

  /** @brief Runs one parsed serial command. */
  static void runSerialCommand(const SerialCommand &cmd);

  /**
   * @brief Feeds an injected report through the keyboard path if Serial
   * Inject is on, otherwise says why it was refused.
   */
  static void injectKeyboardReport(const SerialCommand &cmd);

  /**
   * @brief Feeds an injected mouse report through the mouse path if Serial
   * Inject is on, otherwise says why it was refused.
   */
  static void injectMouseReport(const SerialCommand &cmd);

  /**
   * @brief Feeds "injected mouse N went away" through the mouse path if
   * Serial Inject is on, otherwise says why it was refused.
   */
  static void injectMouseGone(const SerialCommand &cmd);

  /**
   * @brief Turns Serial Inject off; releases keys an injected report left
   * held and makes every injected mouse go away, so the serial port cannot
   * keep typing or dragging once injection is off.
   */
  static void turnInjectOff(const char *reason);

  /**
   * @brief Feeds a Scroll Lock + N press and release through the keyboard path.
   * @param slot Target slot number (1-based).
   */
  static void pressSwitchCombo(uint8_t slot);

  /**
   * @brief Applies Input Lock to a report.
   * @return true if the report must not be processed further.
   */
  static bool applyInputLock(const uint8_t *keys, uint8_t modifiers);

  /**
   * @brief Applies Input Lock to a mouse report's button byte. Must be called
   * without holding _mouseMutex.
   * @return true if the report must be dropped.
   */
  static bool applyInputLockToMouse(uint8_t buttons);

  /**
   * @brief Carries out what Input Lock decided: on Lock releases every key and
   * mouse button on the computer, and requests the matching LED pattern.
   * @return true if the report must not be processed further.
   */
  static bool actOnInputLock(InputLock::Action action);

  /** @brief Asks the loop task to play an LED pattern (USB task safe). */
  static void requestLed(LedPattern::Kind kind);

  /** @brief Drives the LED from the current lock feedback pattern. */
  static void updateLed();

  /** @brief Checks if the current keyboard input matches the device switch
   * combo. */
  static bool checkDeviceSwitchCombo(const uint8_t *keys);
};

#endif // BRIDGE_H

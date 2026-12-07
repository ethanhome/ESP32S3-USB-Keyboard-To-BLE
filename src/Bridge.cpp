#include "Bridge.h"
#include "NVSUtils.h"
#include <SerialCommand.h>
#include <hid_usage_keyboard.h>

namespace {
// Signal key for target slot 1; slots 2 and 3 use F17 and F18. monctl listens
// for the same keys, so change both together. F14/F15 are unusable because
// macOS treats them as brightness keys.
constexpr uint8_t SIGNAL_FIRST_KEY = HID_KEY_F16;
constexpr uint32_t SIGNAL_PRESS_MS = 30;
// Longest serial line kept; longer lines are rejected as unknown commands.
constexpr size_t SERIAL_LINE_MAX = 32;
} // namespace

uint8_t Bridge::_currentSlot = 0;
BLEManager Bridge::_bleManager;
Preferences Bridge::_preferences;
KeyboardLock Bridge::_keyboardLock;
LedPattern Bridge::_ledPattern;
bool Bridge::_ledOn = false;
std::atomic<int> Bridge::_pendingLed{-1};

void Bridge::begin() {
  // 1. Load saved slot
  _preferences.begin("usb-ble", false);
  _currentSlot = _preferences.getUChar("slot", 0);
  bool restoreBonds = _preferences.getBool("restore_bonds", false);
  if (_currentSlot >= NUM_DEVICE_SLOTS)
    _currentSlot = 0;
  Serial.printf("[Config] Starting on device slot %d\n", _currentSlot + 1);

  // Normal reboots retain the bonds NimBLE already persisted. Restore a slot
  // backup only after a deliberate slot change, before starting BLE.
  if (restoreBonds) {
    NVSUtils::loadSlotBonds(_currentSlot);
    _preferences.putBool("restore_bonds", false);
  }
  _preferences.end();

  // 3. Init BLE
  const char *deviceNames[NUM_DEVICE_SLOTS] = {DEVICE_NAME_1, DEVICE_NAME_2,
                                               DEVICE_NAME_3};
  _bleManager.begin(_currentSlot, deviceNames[_currentSlot]);

  // 4. Init USB
  USBManager::setKeyboardCallback(onKeyboardReport);
  USBManager::begin();
}

void Bridge::loop() {
  // USB and BLE run in background tasks. Idle operation stays silent so UART
  // status logs do not blink the board's TX LED every five seconds.
  pollSerialCommand();
  updateLed();
}

void Bridge::updateLed() {
  if (LED_FEEDBACK_PIN < 0)
    return;
  // Patterns are requested from the USB task but played here, so LedPattern
  // only ever runs on the loop task.
  const int pending = _pendingLed.exchange(-1);
  if (pending >= 0)
    _ledPattern.play(static_cast<LedPattern::Kind>(pending), millis());

  // Write only on change, so the blocking slot switch blinks are left alone.
  const bool on = _ledPattern.isOn(millis());
  if (on != _ledOn) {
    digitalWrite(LED_FEEDBACK_PIN, on ? HIGH : LOW);
    _ledOn = on;
  }
}

void Bridge::pollSerialCommand() {
  static char line[SERIAL_LINE_MAX + 1];
  static size_t length = 0;
  static bool tooLong = false;

  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c != '\n') {
      if (length < SERIAL_LINE_MAX)
        line[length++] = c;
      else
        tooLong = true;
      continue;
    }

    line[length] = '\0';
    const SerialCommand cmd = tooLong ? SerialCommand{SerialCommand::Unknown, 0}
                                      : parseSerialCommand(line);
    length = 0;
    tooLong = false;

    switch (cmd.type) {
    case SerialCommand::Switch:
      // Without switching the combo would be forwarded as real keys, and the
      // serial port must never type on the computer.
      if (!ENABLE_DEVICE_SWITCHING) {
        Serial.println("[Serial] unknown command");
        break;
      }
      // A locked keyboard ignores the switch combo, so say why nothing happens.
      if (ENABLE_KEYBOARD_LOCK && _keyboardLock.isLocked()) {
        Serial.println("[Serial] keyboard locked");
        break;
      }
      Serial.printf("[Serial] switch %d\n", cmd.slot);
      pressSwitchCombo(cmd.slot);
      break;
    case SerialCommand::Unknown:
      Serial.println("[Serial] unknown command");
      break;
    case SerialCommand::Blank:
      break;
    }
  }
}

void Bridge::pressSwitchCombo(uint8_t slot) {
  // Feed the same reports a real keyboard sends for Scroll Lock + N, so the
  // serial path exercises combo detection as well as the switch itself.
  // This runs on the loop task while USB reports arrive on the USB host task;
  // nothing serialises the two, which is acceptable for a test path used
  // while nobody types.
  hid_keyboard_input_report_boot_t report = {};
  report.key[0] = HID_KEY_SCROLL_LOCK;
  report.key[1] = HID_KEY_1 + slot - 1;
  onKeyboardReport(reinterpret_cast<const uint8_t *>(&report), sizeof(report));

  // Only reached when no restart happened, e.g. already on this slot.
  const hid_keyboard_input_report_boot_t release = {};
  onKeyboardReport(reinterpret_cast<const uint8_t *>(&release),
                   sizeof(release));
}

void Bridge::switchToSlot(uint8_t slot) {
  if (slot >= NUM_DEVICE_SLOTS)
    return;

  if (slot == _currentSlot) {
    Serial.printf("[BLE] Already on slot %d\n", slot + 1);
    if (LED_FEEDBACK_PIN >= 0) {
      for (int i = 0; i <= slot; i++) {
        digitalWrite(LED_FEEDBACK_PIN, HIGH);
        delay(150);
        digitalWrite(LED_FEEDBACK_PIN, LOW);
        delay(150);
      }
    }
    return;
  }

  Serial.printf("[BLE] Switching from slot %d to slot %d\n", _currentSlot + 1,
                slot + 1);

  // 1. Tell the current computer where the keyboard is going. This comes first
  // so the notification has the rest of this function to reach the host.
  sendSwitchSignal(slot);

  // 2. Save current BLE bonds
  NVSUtils::saveSlotBonds(_currentSlot);

  // 3. Save new slot index
  _preferences.begin("usb-ble", false);
  _preferences.putUChar("slot", slot);
  _preferences.putBool("restore_bonds", true);
  _preferences.end();

  // 4. LED feedback
  if (LED_FEEDBACK_PIN >= 0) {
    for (int i = 0; i <= slot; i++) {
      digitalWrite(LED_FEEDBACK_PIN, HIGH);
      delay(150);
      digitalWrite(LED_FEEDBACK_PIN, LOW);
      delay(150);
    }
  }

  // 5. Cleanup USB
  usb_host_device_free_all();

  Serial.println("[System] Restarting to apply new slot settings...");
  // Also gives the current computer time to receive the switch signal.
  delay(500);
  ESP.restart();
}

void Bridge::sendSwitchSignal(uint8_t slot) {
  const uint8_t press[6] = {
      static_cast<uint8_t>(SIGNAL_FIRST_KEY + slot)};
  const uint8_t release[6] = {0};

  // Best effort: a missing connection or failed notification must never stop
  // the switch. The empty report also releases keys forwarded earlier, such as
  // Scroll Lock, so nothing stays held on the computer being left.
  _bleManager.sendKeyboardReport(press, 0);
  delay(SIGNAL_PRESS_MS);
  _bleManager.sendKeyboardReport(release, 0);
}

void Bridge::onKeyboardReport(const uint8_t *data, size_t length) {
  if (length < sizeof(hid_keyboard_input_report_boot_t))
    return;

  hid_keyboard_input_report_boot_t *kb_report =
      (hid_keyboard_input_report_boot_t *)data;

  if (applyKeyboardLock(kb_report->key, kb_report->modifier.val))
    return;

  // Check for device switching combo
  if (checkDeviceSwitchCombo(kb_report->key)) {
    return;
  }

  // Debug output
  Serial.printf("[KB] mod:0x%02X keys:[%02X %02X %02X %02X %02X %02X]\n",
                kb_report->modifier.val, kb_report->key[0], kb_report->key[1],
                kb_report->key[2], kb_report->key[3], kb_report->key[4],
                kb_report->key[5]);

  // Forward to BLE
  _bleManager.sendKeyboardReport(kb_report->key, kb_report->modifier.val);
}

void Bridge::requestLed(LedPattern::Kind kind) {
  // A key flash must not overwrite a lock or unlock request the loop has not
  // picked up yet, or the 1 s lock light would turn into a 50 ms flash.
  if (kind == LedPattern::KeyPress) {
    int none = -1;
    _pendingLed.compare_exchange_strong(none, kind);
  } else {
    _pendingLed = kind;
  }
}

bool Bridge::applyKeyboardLock(const uint8_t *keys, uint8_t modifiers) {
  if (!ENABLE_KEYBOARD_LOCK)
    return false;

  switch (_keyboardLock.onReport(keys, modifiers)) {
  case KeyboardLock::Forward:
    return false;
  case KeyboardLock::Lock: {
    // Keys forwarded before the combo, such as Scroll Lock or a held Shift,
    // would otherwise stay down on the computer for the whole lock.
    const uint8_t release[6] = {0};
    _bleManager.sendKeyboardReport(release, 0);
    Serial.println("[Lock] Keyboard locked");
    requestLed(LedPattern::Locked);
    return true;
  }
  case KeyboardLock::Unlock:
    Serial.println("[Lock] Keyboard unlocked");
    requestLed(LedPattern::Unlocked);
    return true;
  case KeyboardLock::BlockAndFlash:
    requestLed(LedPattern::KeyPress);
    return true;
  case KeyboardLock::Block:
    return true;
  }
  return true;
}

bool Bridge::checkDeviceSwitchCombo(const uint8_t *keys) {
  if (!ENABLE_DEVICE_SWITCHING)
    return false;

  bool hasScrollLock = false;
  uint8_t numberKey = 0;

  for (int i = 0; i < 6; i++) {
    if (keys[i] == HID_KEY_SCROLL_LOCK)
      hasScrollLock = true;
    if (keys[i] >= HID_KEY_1 && keys[i] <= HID_KEY_3) {
      numberKey = keys[i] - HID_KEY_1 + 1;
    }
  }

  if (hasScrollLock && numberKey > 0 && numberKey <= NUM_DEVICE_SLOTS) {
    Serial.printf("[Switch] Scroll Lock + %d detected\n", numberKey);
    switchToSlot(numberKey - 1);
    return true;
  }

  return false;
}

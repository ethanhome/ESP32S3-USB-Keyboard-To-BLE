#include "Bridge.h"
#include "NVSUtils.h"
#include <hid_usage_keyboard.h>

namespace {
// Signal key for target slot 1; slots 2 and 3 use F17 and F18. monctl listens
// for the same keys, so change both together. F14/F15 are unusable because
// macOS treats them as brightness keys.
constexpr uint8_t SIGNAL_FIRST_KEY = HID_KEY_F16;
constexpr uint32_t SIGNAL_PRESS_MS = 30;
// Longest serial line kept; longer lines are rejected as unknown commands.
constexpr size_t SERIAL_LINE_MAX = 32;
// Injected mouse N has id 0xFF00 + N; real mice have a USB address of at most
// 127 in the high byte, so these never collide with one.
constexpr MouseId INJECTED_MOUSE_BASE = 0xFF00;
constexpr uint8_t INJECTED_MICE = 9;

// Holds Bridge's mouse mutex for one scope.
class MouseLock {
public:
  explicit MouseLock(SemaphoreHandle_t mutex) : _mutex(mutex) {
    xSemaphoreTake(_mutex, portMAX_DELAY);
  }
  ~MouseLock() { xSemaphoreGive(_mutex); }
  MouseLock(const MouseLock &) = delete;
  MouseLock &operator=(const MouseLock &) = delete;

private:
  SemaphoreHandle_t _mutex;
};
} // namespace

uint8_t Bridge::_currentSlot = 0;
BLEManager Bridge::_bleManager;
Preferences Bridge::_preferences;
InputLock Bridge::_inputLock;
LedPattern Bridge::_ledPattern;
SerialInject Bridge::_serialInject;
bool Bridge::_injectedKeysHeld = false;
bool Bridge::_ledOn = false;
std::atomic<int> Bridge::_pendingLed{-1};
MouseMerger Bridge::_mouseMerger;
SemaphoreHandle_t Bridge::_mouseMutex = nullptr;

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
  _mouseMutex = xSemaphoreCreateMutex();
  USBManager::setKeyboardCallback(onKeyboardReport);
  USBManager::setMouseCallbacks(onMouseReport, onMouseGone);
  USBManager::begin();
}

void Bridge::loop() {
  // USB and BLE run in background tasks. Idle operation stays silent so UART
  // status logs do not blink the board's TX LED every five seconds.
  pollSerialCommand();
  if (_serialInject.expire(millis()))
    turnInjectOff("idle timeout");
  sendMouseReports();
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

    runSerialCommand(cmd);
  }
}

// The serial port may only type on the computer after Serial Inject has been
// turned on explicitly with "inject on".
void Bridge::runSerialCommand(const SerialCommand &cmd) {
  switch (cmd.type) {
  case SerialCommand::Switch:
    // Without switching the combo would be forwarded as real keys, which is
    // typing; "switch N" works the same whether or not injection is on.
    if (!ENABLE_DEVICE_SWITCHING) {
      Serial.println("[Serial] unknown command");
      break;
    }
    // Input Lock ignores the switch combo, so say why nothing happens.
    if (ENABLE_INPUT_LOCK && _inputLock.isLocked()) {
      Serial.println("[Serial] keyboard locked");
      break;
    }
    Serial.printf("[Serial] switch %d\n", cmd.slot);
    pressSwitchCombo(cmd.slot);
    break;
  case SerialCommand::InjectOn:
    _serialInject.turnOn(millis());
    Serial.printf("[Serial] !!! INJECT ON: serial \"key\" and \"mouse\" "
                  "commands now reach the computer (off on restart, after "
                  "%lu min without injection, or \"inject off\") !!!\n",
                  static_cast<unsigned long>(SerialInject::IDLE_TIMEOUT_MS /
                                             60000UL));
    break;
  case SerialCommand::InjectOff:
    turnInjectOff("command");
    break;
  case SerialCommand::Key:
    injectKeyboardReport(cmd);
    break;
  case SerialCommand::Mouse:
    injectMouseReport(cmd);
    break;
  case SerialCommand::MouseGone:
    injectMouseGone(cmd);
    break;
  case SerialCommand::Unknown:
    Serial.println("[Serial] unknown command");
    break;
  case SerialCommand::Blank:
    break;
  }
}

bool Bridge::acceptInjection(const char *command) {
  if (_serialInject.accept(millis()))
    return true;
  Serial.printf("[Serial] %s refused: inject is off, send \"inject on\"\n",
                command);
  return false;
}

void Bridge::injectKeyboardReport(const SerialCommand &cmd) {
  if (!acceptInjection("key"))
    return;
  Serial.printf("[Serial] key %02X %02X %02X %02X %02X %02X %02X\n",
                cmd.modifiers, cmd.keys[0], cmd.keys[1], cmd.keys[2],
                cmd.keys[3], cmd.keys[4], cmd.keys[5]);
  // Same entry as the USB keyboard callback, so Input Lock, the Switch Combo
  // and the Lock Combo apply to injected reports too. Like pressSwitchCombo this runs
  // on the loop task, unserialised with the USB host task.
  hid_keyboard_input_report_boot_t report = {};
  report.modifier.val = cmd.modifiers;
  memcpy(report.key, cmd.keys, sizeof(report.key));
  _injectedKeysHeld = cmd.modifiers != 0;
  for (uint8_t key : cmd.keys)
    _injectedKeysHeld = _injectedKeysHeld || key != 0;
  onKeyboardReport(reinterpret_cast<const uint8_t *>(&report), sizeof(report));
}

void Bridge::injectMouseReport(const SerialCommand &cmd) {
  if (!acceptInjection("mouse"))
    return;
  Serial.printf("[Serial] mouse%d %02X %d %d %d\n", cmd.mouse, cmd.buttons,
                cmd.x, cmd.y, cmd.wheel);
  // Same entry as the USB mouse callback; each injected mouse is one more
  // mouse.
  const uint8_t report[4] = {cmd.buttons, static_cast<uint8_t>(cmd.x),
                             static_cast<uint8_t>(cmd.y),
                             static_cast<uint8_t>(cmd.wheel)};
  onMouseReport(INJECTED_MOUSE_BASE + cmd.mouse, report, sizeof(report));
}

void Bridge::injectMouseGone(const SerialCommand &cmd) {
  if (!acceptInjection("mouse"))
    return;
  Serial.printf("[Serial] mouse%d gone\n", cmd.mouse);
  // Same entry as a USB mouse that went away.
  onMouseGone(INJECTED_MOUSE_BASE + cmd.mouse);
}

void Bridge::turnInjectOff(const char *reason) {
  _serialInject.turnOff();
  Serial.printf("[Serial] inject off (%s)\n", reason);
  // Only when injection left a key down, so a routine "inject off" does not
  // release a real keyboard's held keys. Injected mice go away instead, which
  // releases only their own buttons.
  if (_injectedKeysHeld) {
    _injectedKeysHeld = false;
    const hid_keyboard_input_report_boot_t release = {};
    onKeyboardReport(reinterpret_cast<const uint8_t *>(&release),
                     sizeof(release));
  }
  for (uint8_t mouse = 1; mouse <= INJECTED_MICE; mouse++)
    onMouseGone(INJECTED_MOUSE_BASE + mouse);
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

  // 1. Release mouse buttons on the computer being left, so it is not stuck
  // dragging; then tell it where the keyboard is going. Both come first so
  // the notifications have the rest of this function to reach the host.
  releaseMouse();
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

  if (applyInputLock(kb_report->key, kb_report->modifier.val))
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

void Bridge::onMouseReport(MouseId mouse, const uint8_t *data, size_t length) {
  // Boot mouse report: buttons, X, Y, and the wheel if the mouse sends it.
  // Not logged: a moving mouse sends about 100 reports a second. Merged here,
  // sent by the loop (sendMouseReports).
  if (length < 3)
    return;
  // Decided before taking _mouseMutex, which locking Input Lock also takes.
  // Injected reports run on the loop task, so a report forwarded here can
  // still land after a lock from the USB task; acceptable for a test path.
  if (applyInputLockToMouse(data[0]))
    return;
  const int8_t wheel = length >= 4 ? static_cast<int8_t>(data[3]) : 0;
  MouseLock lock(_mouseMutex);
  _mouseMerger.onReport(mouse, data[0], static_cast<int8_t>(data[1]),
                        static_cast<int8_t>(data[2]), wheel);
}

void Bridge::onMouseGone(MouseId mouse) {
  // Its buttons count as released; if that changes what the computer holds,
  // the merger queues the release report. Not blocked by Input Lock: locking
  // cleared the merger, and blocked reports never reach it, so a mouse gone
  // while locked releases nothing.
  MouseLock lock(_mouseMutex);
  _mouseMerger.onGone(mouse);
}

void Bridge::sendMouseReports() {
  // One report per round, about 100 a second like the mice themselves; what
  // arrives in between is merged. Taken and sent under the lock, so a release
  // from another task cannot overtake a report already taken.
  MouseLock lock(_mouseMutex);
  // Without a computer the reports would be dropped anyway; clearing also
  // keeps movement made meanwhile from arriving after it reconnects.
  if (!_bleManager.isConnected()) {
    _mouseMerger.clear();
    return;
  }
  MouseReport report;
  if (_mouseMerger.next(report))
    _bleManager.sendMouseReport(report.buttons, report.x, report.y,
                                report.wheel);
}

void Bridge::releaseMouse() {
  // Pending reports could press a button again after the release.
  MouseLock lock(_mouseMutex);
  _mouseMerger.clear();
  _bleManager.sendMouseReport(0, 0, 0, 0);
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

bool Bridge::applyInputLock(const uint8_t *keys, uint8_t modifiers) {
  if (!ENABLE_INPUT_LOCK)
    return false;
  return actOnInputLock(_inputLock.onReport(keys, modifiers));
}

bool Bridge::applyInputLockToMouse(uint8_t buttons) {
  if (!ENABLE_INPUT_LOCK)
    return false;
  return actOnInputLock(_inputLock.onMouseReport(buttons));
}

bool Bridge::actOnInputLock(InputLock::Action action) {
  switch (action) {
  case InputLock::Forward:
    return false;
  case InputLock::Lock: {
    // Flushed before sending: NimBLE's debug log for those sends would
    // otherwise land inside this line, which the HIL test waits for.
    Serial.println("[Lock] Input locked");
    Serial.flush();
    // Keys and mouse buttons forwarded before the combo, such as Scroll Lock,
    // a held Shift or a drag, would otherwise stay down on the computer for
    // the whole lock.
    const uint8_t release[6] = {0};
    _bleManager.sendKeyboardReport(release, 0);
    releaseMouse();
    requestLed(LedPattern::Locked);
    return true;
  }
  case InputLock::Unlock:
    Serial.println("[Lock] Input unlocked");
    requestLed(LedPattern::Unlocked);
    return true;
  case InputLock::BlockAndFlash:
    requestLed(LedPattern::KeyPress);
    return true;
  case InputLock::Block:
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

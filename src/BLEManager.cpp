#include "BLEManager.h"
#include "BondStore.h"
#include "Config.h"
#include <esp_mac.h>

namespace {
constexpr uint8_t KEYBOARD_REPORT_ID = 1;
constexpr uint8_t MOUSE_REPORT_ID = 2;
constexpr uint8_t MOUSE_BUTTON_MASK = 0x1F;

// Fixed whatever ENABLE_MOUSE says: computers cache the report map when they
// pair, so changing it would mean pairing every slot again.
uint8_t reportMap[] = {
    // Report ID 1: modifier byte, reserved byte, six keyboard usage codes.
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01,
    0x29, 0x05, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03,
    0x91, 0x01, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00,
    0x26, 0xFF, 0x00, 0x05, 0x07, 0x19, 0x00,
    0x2A, 0xFF, 0x00, 0x81, 0x00, 0xC0,
    // Report ID 2: five button bits and three padding bits, then X, Y and
    // wheel as signed 8-bit relative values. Five buttons leave room for side
    // buttons without pairing again.
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02,
    0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00,
    0x25, 0x01, 0x95, 0x05, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xC0, 0xC0};

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *server, NimBLEConnInfo &info) override {
    Serial.printf("[BLE] Connected: %s\n", info.getAddress().toString().c_str());
    server->updateConnParams(info.getConnHandle(), 6, 12, 0, 200);
  }
  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int reason) override {
    Serial.printf("[BLE] Disconnected, reason: %d\n", reason);
  }
  void onAuthenticationComplete(NimBLEConnInfo &info) override {
    Serial.printf("[BLE] Authentication: encrypted=%d bonded=%d\n",
                  info.isEncrypted(), info.isBonded());
    BondStore::onAuthenticated(info);
  }
} serverCallbacks;

class InputCallbacks : public NimBLECharacteristicCallbacks {
public:
  explicit InputCallbacks(const char *name) : _name(name) {}

private:
  const char *_name;
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &,
                   uint16_t value) override {
    Serial.printf("[BLE] %s notifications: %s\n", _name,
                  (value & 1) ? "enabled" : "disabled");
  }
  void onStatus(NimBLECharacteristic *, int code) override {
    if (code != 0)
      Serial.printf("[BLE] %s notification error: %d\n", _name, code);
  }
};
InputCallbacks keyboardCallbacks("Keyboard");
InputCallbacks mouseCallbacks("Mouse");
} // namespace

BLEManager::BLEManager()
    : _server(nullptr), _hid(nullptr), _keyboardInput(nullptr),
      _mouseInput(nullptr) {}

void BLEManager::begin(uint8_t slot, const char *deviceName) {
  setUniqueMac(slot);

  Serial.printf("[BLE] Initializing slot %d: '%s'\n", slot + 1, deviceName);
  NimBLEDevice::init(deviceName);
  // Bond and encrypt using the no-input/no-output pairing method.
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setSecurityAuth(true, false, true);
  // Before advertising, so no computer connects while bonds are deleted.
  BondStore::attach();
  _server = NimBLEDevice::createServer();
  _server->setCallbacks(&serverCallbacks);
  _server->advertiseOnDisconnect(true);
  _hid = new NimBLEHIDDevice(_server);
  _keyboardInput = _hid->getInputReport(KEYBOARD_REPORT_ID);
  _keyboardInput->setCallbacks(&keyboardCallbacks);
  _hid->getOutputReport(KEYBOARD_REPORT_ID);
  _mouseInput = _hid->getInputReport(MOUSE_REPORT_ID);
  _mouseInput->setCallbacks(&mouseCallbacks);
  _hid->setManufacturer(DEVICE_MANUFACTURER);
  // Version 0x0200 since the mouse was added, hinting computers that cached
  // the keyboard-only report map that the device changed.
  _hid->setPnp(0x02, 0x05AC, 0x8210, 0x0200);
  _hid->setHidInfo(0x00, 0x01);
  _hid->setReportMap(reportMap, sizeof(reportMap));
  _server->start();
  _hid->setBatteryLevel(BATTERY_LEVEL);
  NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
  advertising->setAppearance(HID_KEYBOARD);
  advertising->setName(deviceName);
  advertising->addServiceUUID(_hid->getHidService()->getUUID());
  advertising->enableScanResponse(true);
  advertising->start();

  Serial.printf("[BLE] Advertising as '%s'\n", deviceName);
}

bool BLEManager::isConnected() {
  return (_server != nullptr && _server->getConnectedCount() > 0);
}

void BLEManager::sendKeyboardReport(const uint8_t *keys, uint8_t modifiers) {
  if (!isConnected())
    return;

  uint8_t report[8] = {modifiers, 0};
  memcpy(report + 2, keys, 6);
  _keyboardInput->setValue(report, sizeof(report));
  if (!_keyboardInput->notify())
    Serial.println("[BLE] Keyboard report not sent (check pairing/subscription)");
}

void BLEManager::sendMouseReport(uint8_t buttons, int8_t x, int8_t y,
                                 int8_t wheel) {
  if (!isConnected())
    return;

  const uint8_t report[4] = {static_cast<uint8_t>(buttons & MOUSE_BUTTON_MASK),
                             static_cast<uint8_t>(x), static_cast<uint8_t>(y),
                             static_cast<uint8_t>(wheel)};
  // Sent without setValue(): mouse reports come from both the USB task and the
  // loop task, and the stored value would be shared between them. Not logged
  // on failure: a mouse sends about 100 reports a second.
  _mouseInput->notify(report, sizeof(report));
}

namespace {
// Changing the last byte based on slot ensures each slot is a unique device.
void slotBaseMac(uint8_t slot, uint8_t mac[6]) {
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  mac[5] = (mac[5] & 0xF0) | (slot & 0x0F);
}
} // namespace

SlotBonds::PeerAddress BLEManager::slotAddress(uint8_t slot) {
  // The BLE address is the base MAC plus a fixed offset in the last byte.
  uint8_t base[6], bt[6];
  esp_read_mac(base, ESP_MAC_WIFI_STA);
  esp_read_mac(bt, ESP_MAC_BT);
  uint8_t mac[6];
  slotBaseMac(slot, mac);
  mac[5] += bt[5] - base[5];
  SlotBonds::PeerAddress addr{BLE_ADDR_PUBLIC, {}};
  for (int i = 0; i < 6; i++)
    addr.val[i] = mac[5 - i];
  return addr;
}

void BLEManager::setUniqueMac(uint8_t slot) {
  uint8_t mac[6];
  slotBaseMac(slot, mac);

  esp_err_t err = esp_base_mac_addr_set(mac);
  if (err != ESP_OK) {
    Serial.printf("[BLE] Failed to set MAC address: %s\n",
                  esp_err_to_name(err));
  } else {
    Serial.printf("[BLE] Set MAC address to: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  }
}

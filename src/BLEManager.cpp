#include "BLEManager.h"
#include "Config.h"
#include <esp_mac.h>

namespace {
// Report ID 1: modifier byte, reserved byte, six keyboard usage codes.
uint8_t keyboardReportMap[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01,
    0x29, 0x05, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03,
    0x91, 0x01, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00,
    0x26, 0xFF, 0x00, 0x05, 0x07, 0x19, 0x00,
    0x2A, 0xFF, 0x00, 0x81, 0x00, 0xC0};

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
  }
} serverCallbacks;

class KeyboardCallbacks : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &,
                   uint16_t value) override {
    Serial.printf("[BLE] Keyboard notifications: %s\n",
                  (value & 1) ? "enabled" : "disabled");
  }
  void onStatus(NimBLECharacteristic *, int code) override {
    if (code != 0)
      Serial.printf("[BLE] Keyboard notification error: %d\n", code);
  }
} keyboardCallbacks;
} // namespace

BLEManager::BLEManager()
    : _server(nullptr), _hid(nullptr), _keyboardInput(nullptr) {}

void BLEManager::begin(uint8_t slot, const char *deviceName) {
  setUniqueMac(slot);

  Serial.printf("[BLE] Initializing slot %d: '%s'\n", slot + 1, deviceName);
  NimBLEDevice::init(deviceName);
  // Bond and encrypt using the no-input/no-output pairing method.
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setSecurityAuth(true, false, true);
  _server = NimBLEDevice::createServer();
  _server->setCallbacks(&serverCallbacks);
  _server->advertiseOnDisconnect(true);
  _hid = new NimBLEHIDDevice(_server);
  _keyboardInput = _hid->getInputReport(1);
  _keyboardInput->setCallbacks(&keyboardCallbacks);
  _hid->getOutputReport(1);
  _hid->setManufacturer(DEVICE_MANUFACTURER);
  _hid->setPnp(0x02, 0x05AC, 0x8210, 0x0100);
  _hid->setHidInfo(0x00, 0x01);
  _hid->setReportMap(keyboardReportMap, sizeof(keyboardReportMap));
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

void BLEManager::setUniqueMac(uint8_t slot) {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);

  // Changing the last byte based on slot ensures each slot is a unique device
  mac[5] = (mac[5] & 0xF0) | (slot & 0x0F);

  esp_err_t err = esp_base_mac_addr_set(mac);
  if (err != ESP_OK) {
    Serial.printf("[BLE] Failed to set MAC address: %s\n",
                  esp_err_to_name(err));
  } else {
    Serial.printf("[BLE] Set MAC address to: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  }
}

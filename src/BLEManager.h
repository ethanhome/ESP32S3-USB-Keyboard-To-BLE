/**
 * @file BLEManager.h
 * @brief Manages Bluetooth Low Energy (BLE) HID functionality.
 */

#ifndef BLE_MANAGER_H
#define BLE_MANAGER_H

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <SlotBonds.h>

class BLEManager {
public:
  BLEManager();

  /**
   * @brief Initializes BLE with a specific slot name and a unique MAC.
   * @param slot Slot index (0-based) used to derivate the MAC.
   * @param deviceName Bluetooth display name.
   */
  void begin(uint8_t slot, const char *deviceName);

  /**
   * @brief Checks if a BLE host is currently connected.
   * @return true if connected.
   */
  bool isConnected();

  /**
   * @brief Sends a raw HID keyboard report.
   * @param keys Array of 6 key codes.
   * @param modifiers Modifier byte.
   */
  void sendKeyboardReport(const uint8_t *keys, uint8_t modifiers);

  /**
   * @brief Sends a mouse report; dropped while no computer is connected.
   * @param buttons Button bits, button 1 in bit 0; only buttons 1-5 are sent.
   * @param x, y, wheel Relative movement.
   */
  void sendMouseReport(uint8_t buttons, int8_t x, int8_t y, int8_t wheel);

  /**
   * @brief The board's public BLE address on a slot, which keys the slot's
   * local_irk record.
   */
  static SlotBonds::PeerAddress slotAddress(uint8_t slot);

private:
  NimBLEServer *_server;
  NimBLEHIDDevice *_hid;
  NimBLECharacteristic *_keyboardInput;
  NimBLECharacteristic *_mouseInput;

  /**
   * @brief Sets a unique MAC address derived from the base MAC and slot index.
   * This ensures different slots appear as different devices to the host.
   */
  void setUniqueMac(uint8_t slot);
};

#endif // BLE_MANAGER_H

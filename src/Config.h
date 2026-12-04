/**
 * @file Config.h
 * @brief Global configuration constants for the USB-to-BLE Bridge.
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ============================================================================
// CONFIGURATION - Edit these to customize behavior
// ============================================================================

/** @brief Device names for each slot (will show up in Bluetooth settings) */
#define DEVICE_NAME_1 "USB-BLE Dev 1"
#define DEVICE_NAME_2 "USB-BLE Dev 2"
#define DEVICE_NAME_3 "USB-BLE Dev 3"

/** @brief Manufacturer name reported over BLE */
#define DEVICE_MANUFACTURER "ESP32-S3"

/** @brief Battery level reported over BLE (0-100) */
#define BATTERY_LEVEL 100

/** @brief Number of available device slots (maximum 3 recommended) */
#define NUM_DEVICE_SLOTS 3

/** @brief Key combo for device switching: Scroll Lock + number key */
#define ENABLE_DEVICE_SWITCHING true

/**
 * @brief HID usage of the signal key for slot 1 (F16); slots 2 and 3 use F17
 * and F18. monctl listens for the same keys, so change both together. F14/F15
 * are unusable because macOS treats them as brightness keys.
 */
#define SWITCH_SIGNAL_FIRST_KEY 0x6B

/** @brief How long the signal key is held before it is released */
#define SWITCH_SIGNAL_PRESS_MS 30

/**
 * @brief LED feedback pin (blinks to show current slot)
 * Set to -1 to disable, or use your board's built-in LED pin
 */
#define LED_FEEDBACK_PIN 2

#endif // CONFIG_H

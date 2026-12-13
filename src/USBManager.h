/**
 * @file USBManager.h
 * @brief Manages USB Host and HID Driver functionality.
 */

#ifndef USB_MANAGER_H
#define USB_MANAGER_H

#include "hid_host.h"
#include "usb/usb_host.h"
#include <Arduino.h>
#include <MouseReportFormat.h>

/** @brief Callback type for keyboard reports. */
typedef void (*KeyboardReportCallback)(const uint8_t *data, size_t length);

/**
 * @brief Identifies one open mouse interface: USB address in the high byte,
 * interface number in the low byte.
 */
typedef uint16_t MouseId;

/** @brief Callback type for decoded mouse reports. */
typedef void (*MouseReportCallback)(MouseId mouse, const MouseInput &input);

/** @brief Callback type for a mouse interface that went away. */
typedef void (*MouseGoneCallback)(MouseId mouse);

class USBManager {
public:
  /**
   * @brief Initializes the USB Host library and HID driver.
   * Spawns background tasks for USB event handling.
   */
  static void begin();

  /** @brief Reports the number of successfully enumerated USB devices. */
  static void logStatus();

  /** @brief Sets the callback for incoming keyboard reports. */
  static void setKeyboardCallback(KeyboardReportCallback cb) {
    _keyboardCb = cb;
  }

  /** @brief Sets the callbacks for mouse reports and mouse disconnects. */
  static void setMouseCallbacks(MouseReportCallback report,
                                MouseGoneCallback gone) {
    _mouseCb = report;
    _mouseGoneCb = gone;
  }

private:
  static KeyboardReportCallback _keyboardCb;
  static MouseReportCallback _mouseCb;
  static MouseGoneCallback _mouseGoneCb;

  /** @brief Opens and starts one interface the bridge uses. */
  static void openInterface(hid_host_device_handle_t hid_device_handle,
                            const hid_host_dev_params_t &dev_params,
                            bool isKeyboard);

  /** @brief Decodes one mouse report; on the first, decides the protocol. */
  static void onMouseReport(hid_host_device_handle_t hid_device_handle,
                            MouseId mouse, const uint8_t *data, size_t length);

  /** @brief Sends SET_PROTOCOL(REPORT); runs in hid_host_task only. */
  static void switchToReportProtocol(hid_host_device_handle_t hid_device_handle,
                                     MouseId mouse);

  static void usb_lib_task(void *arg);
  static void hid_host_task(void *pvParameters);

  static void
  hid_host_device_callback(hid_host_device_handle_t hid_device_handle,
                           const hid_host_driver_event_t event, void *arg);
  static void hid_host_device_event(hid_host_device_handle_t hid_device_handle,
                                    const hid_host_driver_event_t event,
                                    void *arg);
  static void
  hid_host_interface_callback(hid_host_device_handle_t hid_device_handle,
                              const hid_host_interface_event_t event,
                              void *arg);
};

#endif // USB_MANAGER_H

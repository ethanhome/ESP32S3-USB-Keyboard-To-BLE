#include "USBManager.h"
#include "Config.h"
#include <HidInterfaces.h>
#include <esp_idf_version.h>
#include <hid_usage_keyboard.h>
#if CONFIG_IDF_TARGET_ESP32S3 && ESP_IDF_VERSION_MAJOR >= 5
#include <hal/usb_dwc_ll.h>
#endif

KeyboardReportCallback USBManager::_keyboardCb = nullptr;
MouseReportCallback USBManager::_mouseCb = nullptr;
MouseGoneCallback USBManager::_mouseGoneCb = nullptr;

static QueueHandle_t hid_host_event_queue;

typedef struct {
  hid_host_device_handle_t hid_device_handle;
  hid_host_driver_event_t event;
  void *arg;
} hid_host_event_queue_t;

static const char *hid_proto_name_str[] = {"NONE", "KEYBOARD", "MOUSE"};

static MouseId mouseIdOf(const hid_host_dev_params_t &dev_params) {
  return static_cast<MouseId>(dev_params.addr << 8 | dev_params.iface_num);
}

static bool isBootInterface(const hid_host_dev_params_t &dev_params,
                            uint8_t protocol) {
  return dev_params.sub_class == HID_SUBCLASS_BOOT_INTERFACE &&
         dev_params.proto == protocol;
}

#if ESP_IDF_VERSION_MAJOR >= 5 && CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
// With the SDK's enumeration filter enabled, a null callback rejects devices.
// Keep this callback non-blocking; HID interface selection happens later.
static bool acceptUsbDevice(const usb_device_desc_t *, uint8_t *configuration) {
  *configuration = 1;
  return true;
}
#endif

void USBManager::logStatus() {
  uint8_t addresses[8];
  int count = 0;
  if (usb_host_device_addr_list_fill(sizeof(addresses), addresses, &count) ==
      ESP_OK) {
    Serial.printf("[USB] Enumerated devices: %d\n", count);
  }
#if CONFIG_IDF_TARGET_ESP32S3 && ESP_IDF_VERSION_MAJOR >= 5
  // Read-only root-port diagnostics; do not clear status/interrupt bits.
  auto *hw = USB_DWC_LL_GET_HW(0);
  Serial.printf("[USB] Root port: connected=%d enabled=%d overcurrent=%d\n",
                usb_dwc_ll_hprt_get_conn_status(hw),
                usb_dwc_ll_hprt_get_port_en(hw),
                usb_dwc_ll_hprt_get_port_overcur(hw));
#endif
}

void USBManager::begin() {
  Serial.printf("[USB] ESP-IDF %s | external Hub support: %s\n",
                esp_get_idf_version(),
#if CONFIG_USB_HOST_HUBS_SUPPORTED
                "enabled"
#else
                "disabled"
#endif
  );
  // The driver may report an already attached keyboard during installation.
  hid_host_event_queue = xQueueCreate(10, sizeof(hid_host_event_queue_t));
  assert(hid_host_event_queue != nullptr);
  Serial.println("[USB] Installing USB Host library...");
  BaseType_t task_created =
      xTaskCreatePinnedToCore(usb_lib_task, "usb_events", 4096,
                              xTaskGetCurrentTaskHandle(), 2, NULL, 0);
  assert(task_created == pdTRUE);

  ulTaskNotifyTake(false, 1000);
  Serial.println("[USB] USB Host library ready");

  Serial.println("[USB] Installing HID driver...");
  const hid_host_driver_config_t hid_host_driver_config = {
      .create_background_task = true,
      .task_priority = 5,
      .stack_size = 4096,
      .core_id = 0,
      .callback = hid_host_device_callback,
      .callback_arg = NULL};
  ESP_ERROR_CHECK(hid_host_install(&hid_host_driver_config));

  task_created = xTaskCreate(&hid_host_task, "hid_task", 4096, NULL, 2, NULL);
  assert(task_created == pdTRUE);
  Serial.println("[USB] HID driver ready");
}

void USBManager::usb_lib_task(void *arg) {
  const usb_host_config_t host_config = {
      .skip_phy_setup = false,
      .intr_flags = ESP_INTR_FLAG_LEVEL1,
#if ESP_IDF_VERSION_MAJOR >= 5 && CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
      .enum_filter_cb = acceptUsbDevice,
#endif
  };

  ESP_ERROR_CHECK(usb_host_install(&host_config));
  xTaskNotifyGive((TaskHandle_t)arg);

  while (true) {
    uint32_t event_flags;
    usb_host_lib_handle_events(portMAX_DELAY, &event_flags);

    if (event_flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
      usb_host_device_free_all();
    }
  }
}

void USBManager::hid_host_task(void *pvParameters) {
  hid_host_event_queue_t evt_queue;

  while (true) {
    if (xQueueReceive(hid_host_event_queue, &evt_queue, pdMS_TO_TICKS(50))) {
      hid_host_device_event(evt_queue.hid_device_handle, evt_queue.event,
                            evt_queue.arg);
    }
  }
}

void USBManager::hid_host_device_callback(
    hid_host_device_handle_t hid_device_handle,
    const hid_host_driver_event_t event, void *arg) {
  const hid_host_event_queue_t evt_queue = {
      .hid_device_handle = hid_device_handle, .event = event, .arg = arg};
  if (xQueueSend(hid_host_event_queue, &evt_queue, 0) != pdTRUE)
    Serial.println("[USB] HID event queue full");
}

void USBManager::hid_host_device_event(
    hid_host_device_handle_t hid_device_handle,
    const hid_host_driver_event_t event, void *arg) {
  hid_host_dev_params_t dev_params;

  if (hid_host_device_get_params(hid_device_handle, &dev_params) != ESP_OK) {
    return;
  }

  switch (event) {
  case HID_HOST_DRIVER_EVENT_CONNECTED: {
    // One line per interface, so a mouse logs a single line when it starts.
    // Decide from the whole configuration descriptor, so the result does not
    // depend on which of the device's interfaces is reported first.
    const usb_config_desc_t *config = nullptr;
    if (hid_host_device_get_config_descriptor(hid_device_handle, &config) !=
        ESP_OK) {
      Serial.printf("[USB] Skipping address=%u interface=%u: no "
                    "configuration descriptor\n",
                    dev_params.addr, dev_params.iface_num);
      break;
    }
    const HidInterfaceUse use = chooseHidInterface(
        reinterpret_cast<const uint8_t *>(config), config->wTotalLength,
        dev_params.iface_num, ENABLE_MOUSE);

    switch (use) {
    case HidInterfaceUse::Keyboard:
    case HidInterfaceUse::Mouse:
      openInterface(hid_device_handle, dev_params,
                    use == HidInterfaceUse::Keyboard);
      break;
    case HidInterfaceUse::Skip:
      // Not opening NONE protocol interfaces also saves hardware channels
      // (max 8 on ESP32-S3).
      Serial.printf("[USB] Skipping address=%u interface=%u subclass=%u "
                    "protocol=%u: no boot keyboard or mouse support\n",
                    dev_params.addr, dev_params.iface_num,
                    dev_params.sub_class, dev_params.proto);
      break;
    case HidInterfaceUse::SkipMouseOff:
      Serial.printf("[USB] Skipping mouse interface (address=%u interface=%u):"
                    " ENABLE_MOUSE is off\n",
                    dev_params.addr, dev_params.iface_num);
      break;
    case HidInterfaceUse::SkipMouseOnKeyboard:
      Serial.printf("[USB] Skipping mouse interface (address=%u interface=%u):"
                    " its device also has a boot keyboard\n",
                    dev_params.addr, dev_params.iface_num);
      break;
    }
    break;
  }

  default:
    break;
  }
}

void USBManager::openInterface(hid_host_device_handle_t hid_device_handle,
                               const hid_host_dev_params_t &dev_params,
                               bool isKeyboard) {
  const hid_host_device_config_t dev_config = {
      .callback = hid_host_interface_callback, .callback_arg = NULL};

  if (hid_host_device_open(hid_device_handle, &dev_config) != ESP_OK) {
    Serial.println("[USB] Failed to open HID device");
    return;
  }

  esp_err_t err = hid_class_request_set_protocol(hid_device_handle,
                                                 HID_REPORT_PROTOCOL_BOOT);
  if (err != ESP_OK) {
    Serial.printf("[USB] Failed to set boot protocol: %s\n",
                  esp_err_to_name(err));
    hid_host_device_close(hid_device_handle);
    return;
  }
  if (isKeyboard)
    hid_class_request_set_idle(hid_device_handle, 0, 0);

  if (hid_host_device_start(hid_device_handle) != ESP_OK) {
    Serial.println("[USB] Failed to start HID device");
  } else if (isKeyboard) {
    Serial.printf("[USB] Keyboard input started (address=%u interface=%u)\n",
                  dev_params.addr, dev_params.iface_num);
  } else {
    // One line per mouse; reports themselves are never logged.
    Serial.printf("[USB] Mouse input started (address=%u interface=%u)\n",
                  dev_params.addr, dev_params.iface_num);
  }
}

void USBManager::hid_host_interface_callback(
    hid_host_device_handle_t hid_device_handle,
    const hid_host_interface_event_t event, void *arg) {
  uint8_t data[64] = {0};
  size_t data_length = 0;
  hid_host_dev_params_t dev_params;

  if (hid_host_device_get_params(hid_device_handle, &dev_params) != ESP_OK) {
    return;
  }

  switch (event) {
  case HID_HOST_INTERFACE_EVENT_INPUT_REPORT:
    if (hid_host_device_get_raw_input_report_data(hid_device_handle, data, 64,
                                                  &data_length) == ESP_OK) {

      if (isBootInterface(dev_params, HID_PROTOCOL_KEYBOARD)) {
        if (_keyboardCb)
          _keyboardCb(data, data_length);
      } else if (isBootInterface(dev_params, HID_PROTOCOL_MOUSE)) {
        // Boot protocol: buttons, X, Y, and the wheel if the mouse sends it.
        if (_mouseCb && data_length >= 3) {
          const MouseInput input = {
              data[0], static_cast<int8_t>(data[1]),
              static_cast<int8_t>(data[2]),
              static_cast<int8_t>(data_length >= 4 ? data[3] : 0)};
          _mouseCb(mouseIdOf(dev_params), input);
        }
      }
    }
    break;

  case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
    if (isBootInterface(dev_params, HID_PROTOCOL_MOUSE)) {
      Serial.printf("[USB] Mouse disconnected (address=%u interface=%u)\n",
                    dev_params.addr, dev_params.iface_num);
      if (_mouseGoneCb)
        _mouseGoneCb(mouseIdOf(dev_params));
    } else {
      Serial.printf("[USB] %s disconnected\n",
                    hid_proto_name_str[dev_params.proto]);
    }
    hid_host_device_close(hid_device_handle);
    break;

  case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
    Serial.printf("[USB] %s transfer error\n",
                  hid_proto_name_str[dev_params.proto]);
    break;

  default:
    break;
  }
}

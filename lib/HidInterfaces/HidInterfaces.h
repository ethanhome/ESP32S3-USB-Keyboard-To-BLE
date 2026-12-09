#pragma once
#include <stddef.h>
#include <stdint.h>

/** @brief How the bridge uses one HID interface of a USB device. */
enum class HidInterfaceUse {
  Keyboard,
  Mouse,
  Skip,                 ///< Neither a boot keyboard nor a boot mouse.
  SkipMouseOff,         ///< A boot mouse, but mouse support is off.
  SkipMouseOnKeyboard,  ///< A boot mouse on a device with a boot keyboard.
};

/**
 * @brief Decides whether to open a HID interface, and as what.
 *
 * Only boot keyboard and boot mouse interfaces are opened. A boot mouse
 * interface is skipped when mouse support is off, or when the same device also
 * has a boot keyboard interface: Cherry keyboards expose such a mouse
 * interface that only sends empty reports. The decision reads the device's
 * whole configuration descriptor, so it does not depend on the order in which
 * the interfaces are reported.
 *
 * @param config Raw configuration descriptor (wTotalLength bytes).
 * @param length Number of bytes available at `config`.
 * @param interfaceNumber bInterfaceNumber of the interface to decide on.
 * @param mouseEnabled Whether mouse interfaces may be opened (ENABLE_MOUSE).
 */
HidInterfaceUse chooseHidInterface(const uint8_t *config, size_t length,
                                   uint8_t interfaceNumber, bool mouseEnabled);

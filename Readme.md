# ESP32-S3 USB to BLE Keyboard & Mouse Bridge

Transform a USB keyboard and mouse into one Bluetooth wireless keyboard and mouse using ESP32-S3's native USB-OTG hardware.

## What This Does

```
┌─────────────┐     USB-C OTG     ┌────────────┐     Bluetooth     ┌──────────────┐
│ USB Keyboard│                   │            │
│ + Mouse     │ ◄──────────────►  │ ESP32-S3   │ ◄───────────────► │ PC / Phone   │
└─────────────┘                   └────────────┘                   └──────────────┘
```

Plug a USB keyboard, a USB mouse, or both (through a powered hub) into ESP32-S3's USB-C port and they become one Bluetooth keyboard and mouse that can connect to any BLE-compatible device (Windows, macOS, Linux, iOS, Android).

[![Demo](https://img.youtube.com/vi/dVUMYTfJw0s/maxresdefault.jpg)](https://youtu.be/dVUMYTfJw0s)

## Features

- **Native USB Host** - Uses ESP32-S3's hardware USB-OTG (no software emulation)
- **Keyboard and Mouse** - A wired mouse or 2.4G receiver shares the keyboard's Bluetooth device and slot
- **Multi-Device Support** - Switch keyboard and mouse between 3 paired devices with a key combo
- **Monitor Switching** - Tells the computer being left where the keyboard is going, so [monctl](https://github.com/ethanhome/monctl) can switch a shared monitor too
- **Low Latency** - Direct HID report forwarding
- **Universal Compatibility** - Works with Windows, macOS, Linux, iOS, Android, Smart TVs

## Mouse

Plug a wired USB mouse, or the receiver of a 2.4G wireless mouse, into the
same hub as the keyboard. Each computer then sees one Bluetooth device that is
both a keyboard and a mouse. Moving, left, right and middle buttons, and the
wheel all work.

- **Keyboard and mouse together need an externally powered hub.** The board
  has a single USB port and its VBUS cannot power two devices (see
  [USB Keyboard Power](#usb-keyboard-power)). A mouse on its own, without a
  keyboard, works too.
- **After upgrading from a keyboard-only version, pair every slot again.**
  Computers cache the old
  keyboard-only description of the device, so the mouse does nothing until you
  remove the bridge from each computer's Bluetooth settings and pair it again,
  once per slot.
- The mouse follows the keyboard: `Scroll Lock + 1/2/3` moves both. Mouse
  buttons held at that moment are released on the computer being left before
  the signal key is sent, so it does not stay dragging. The mouse itself can
  never switch slots.
- Only boot-protocol mouse interfaces are used: buttons, X, Y and the wheel.
  The fake mouse interface some keyboards expose (Cherry keyboards send empty
  reports on it) is skipped: a mouse interface is never opened on a USB device
  that also has a boot keyboard interface.
- Fast movement is not lost: reports are merged before going out over
  Bluetooth, and movement past what one report can carry follows in the next
  ones. Every button press and release still goes out on its own, so quick
  clicks and double clicks all arrive.
- Two mice on the hub both work: a button held on either counts as held, and
  their movement adds up. Unplugging a mouse while holding one of its buttons
  releases that button on the computer.
- The serial log prints one line when a mouse starts working
  (`[USB] Mouse input started`) and one when it is unplugged, never per report.
- Input Lock blocks the mouse too (see [Input Lock](#input-lock)).
- Set `ENABLE_MOUSE` to `false` in `src/Config.h` to stop opening mice. The
  Bluetooth description always includes the mouse, so turning this off or on
  again never requires pairing again.

## Multi-Device Switching

You can pair with up to **3 different devices** (e.g., PC, Laptop, Tablet) and switch between them using your keyboard.

| Key Combo | Action | Device Name |
|-----------|--------|-------------|
| **Scroll Lock + 1** | Switch to Device 1 | `USB-BLE Dev 1` |
| **Scroll Lock + 2** | Switch to Device 2 | `USB-BLE Dev 2` |
| **Scroll Lock + 3** | Switch to Device 3 | `USB-BLE Dev 3` |

**How it works:**
1. Press `Scroll Lock + 1`. Pair "USB-BLE Dev 1" with your first computer.
2. Press `Scroll Lock + 2`. The connection drops. Pair "USB-BLE Dev 2" with your second device.
3. Switch back and forth using the key combos. Each switch restarts the ESP32-S3, so allow time for Bluetooth to reconnect.
4. The active slot is **saved** and restored on reboot.
5. The **LED** on GPIO 2 blinks to indicate the current slot (1, 2, or 3 blinks).

**One computer per slot.** A computer can be paired on only one slot at a
time: pairing it on another slot moves it there and empties the slot it left.
A dual-boot computer whose systems share one Bluetooth address is therefore
not supported on two slots. Pairing a new computer on a slot replaces the
slot's previous computer, and leaves the other two slots alone.

All three slots' pairings are kept together, so switching slots never copies
or rewrites them.

**Upgrading from a version that copied pairings per slot:** no pairing again
is needed. On its first boot the new firmware moves every slot's pairing into
the shared store and logs one `[Migrate] Slot N: ...` line per slot. A slot
whose saved pairing was incomplete is logged as `skipped, missing ...`; for
that slot only, forget "USB-BLE Dev N" on its computer and pair it again.

### Switching a Shared Monitor Too

If the computers share one monitor, a single `Scroll Lock + number` can move both
the keyboard and the screen. Install the [monctl](https://github.com/ethanhome/monctl)
desktop app (v0.7.0 or later) on each computer and follow "Switching with the
keyboard" in its README. The firmware needs no configuration, but a board flashed
before this feature was added must be rebuilt and flashed again. Adding this
feature does not require pairing the computers again.

Before leaving the current computer, the firmware sends it a **signal key** that
names the slot it is switching to:

| Target slot | Signal key | HID keyboard usage |
|-------------|------------|--------------------|
| 1 | F16 | `0x6B` |
| 2 | F17 | `0x6C` |
| 3 | F18 | `0x6D` |

- The firmware sends these keys by itself. You only press `Scroll Lock + 1/2/3`;
  your keyboard does not need F16-F18 keys.
- The key is sent without modifiers, held for about 30 ms, then released together
  with every other key. The restart follows at least 500 ms later.
- No signal key is sent when you press the number of the slot you are already on.
- The signal is sent once and is not confirmed. If no computer is connected or
  monctl is not running, the keyboard still switches and the monitor stays as it is.
- The signal names a slot, not a monitor input. Which input belongs to which slot
  is configured in monctl.
- There are **3 slots**, and monctl expects exactly these 3 keys. Changing the
  number of slots or the signal keys requires changing both projects.

### Switching from the Serial Port

For automated testing, the UART port (115200 baud) accepts one command per line:

```
switch 1
```

`switch N` (N = 1-3) behaves exactly like pressing `Scroll Lock + N` on the
keyboard, including the signal key and the restart. The firmware echoes
`[Serial] switch N` before acting and answers anything else with
`[Serial] unknown command`; blank lines are ignored. With
`ENABLE_DEVICE_SWITCHING` off, `switch N` is refused as an unknown command too.
While Input Lock is on, `switch N` is refused with `[Serial] keyboard locked`.

**Serial Inject.** The serial port can only type or move the mouse on the
computer after injection has been turned on explicitly:

```
inject on
key 02 0B 00 00 00 00 00
key 00 00 00 00 00 00 00
mouse 00 0A F6 00
inject off
```

- `inject on` prints a `!!! INJECT ON` warning line. Injection is off after
  every restart, after `inject off`, and after 30 minutes without an `inject on`
  or accepted `key` or `mouse` command. Turning it off releases keys an
  injected report left held, and every injected mouse goes away, which
  releases its buttons.
- `key MM K1 K2 K3 K4 K5 K6` feeds one keyboard boot report: the modifier byte
  and six key codes, each exactly two hex digits separated by single spaces.
  The example above presses Shift+H, then releases everything.
- `mouse BB XX YY WW` feeds one mouse report in the same format: the button
  byte (button 1 in bit 0), then X, Y and wheel as signed bytes in two's
  complement (`F6` is -10). The example moves 10 right and 10 up.
- `mouseN BB XX YY WW` (N = 1-9) does the same as injected mouse N, so two
  mice can be tested at once; plain `mouse` is mouse 1. `mouse gone` or
  `mouseN gone` acts as if that mouse were unplugged.
- Injected reports take the same path as reports from the USB keyboard or
  mouse, so Input Lock, the Lock Combo and the Switch Combo all apply to
  injected keys and mouse reports; while locked none of them reaches the
  computer.
- While injection is off, `key` and `mouse` are refused with
  `[Serial] key refused: inject is off, send "inject on"` (or `mouse refused`).

`tools/hil/run_tests.py` uses this to test the board automatically from a Mac;
see [tools/hil/README.md](tools/hil/README.md).

Opening the port may reset the board, depending on the host's serial driver
(it does on macOS with the TEISEKY board), so keep it open for a whole test run.

Unit tests for the command parser, the Serial Inject switch, Input Lock and
the choice of USB interfaces run on the host:
`pio test -e native`.

## Input Lock

Press **Scroll Lock + L** to turn on Input Lock, for example so a child can bang
on it without typing anything. Press it again to unlock.

- While locked, no key reaches the computer, and neither does any mouse
  movement, click or wheel turn. Scroll Lock + 1/2/3 does not switch slots
  either.
- Locking releases every key and mouse button on the computer, so nothing stays
  held down or dragging.
- Only the Lock Combo on the keyboard locks and unlocks; the mouse never does.
  After unlocking, mouse reports go through as usual, including a button that
  was held all along.
- The combo must be exactly Scroll Lock and L, in either order, with no other
  key or modifier held. Mashing many keys at once does not unlock, and neither
  does letting go of extra keys until only Scroll Lock and L remain.
- After unlocking, keys stay blocked until both Scroll Lock and L are released,
  so neither reaches the computer.
- The LED on GPIO 2 shows the state: on for 1 second when locking, two quick
  flashes when unlocking, and one short flash for every key or mouse button
  pressed while locked. Moving the mouse or turning the wheel does not flash.
- The lock is not saved. A restart or power loss turns Input Lock off.
- When locking, the first key of the combo still reaches the computer before
  the second is pressed: Scroll Lock toggles the computer's Scroll Lock state
  (as with slot switching), and pressing L first types an "l".
- Set `ENABLE_INPUT_LOCK` to `false` in `src/Config.h` to turn the feature off.

## USB Keyboard Power

**The USB-C port on most ESP32-S3 boards does NOT output 5V!**

Even if you power the ESP32-S3 from the 5V pin, that power is NOT routed to the USB-C VBUS line.

### Verified Direct-Keyboard Setup

The TEISEKY ESP32-S3 N16R8 board was tested with a Cherry G80-3810 keyboard:

```text
Computer / power supply -> COM/UART port
USB keyboard -> USB-C OTG adapter -> native USB port
```

In the supplied [board schematic](esp32doc/ESP32-S3-SCH.pdf), the back-side
`USB-OTG` solder jumper bypasses D2 so the board's internal 5V rail can supply
the native USB port. The front-side `IN-OUT` jumper bypasses D3 for the 5V header
pin; it serves a different purpose. Confirm the board revision before making
changes and disconnect all power before soldering. With `USB-OTG` bridged,
avoid connecting both USB ports to computers or combining external VBUS supplies
without checking for backfeeding.

Keyboard input, pairing with two computers, and switching back to the first
computer were verified. A hub was not used in the successful test. USB-C hub
compatibility also depends on upstream VBUS and CC role configuration; an
auxiliary-powered hub does not necessarily power its upstream connection.

### Solutions

#### Option 1: Powered USB Hub (Recommended)

Use a powered USB hub between ESP32-S3 and keyboard:

Hub support requires the Arduino 3 / ESP-IDF 5 build configured in
`platformio.ini` (pioarduino 55.03.312-1). The older PlatformIO
`platform = espressif32` build uses ESP-IDF 4.4 and cannot enumerate keyboards
behind an external hub.

```
ESP32-S3 USB-C ──► [Powered USB Hub] ──► USB Keyboard
                         ▲
                    External 5V
```

#### Option 2: External Power to Keyboard (untested)

Power the keyboard directly, use USB-C only for data:

```
                      ┌──────────────┐
    5V Power ─────────┤ USB Breakout ├──── USB Keyboard
    Supply    GND ────┤    Board     │
                      └──────┬───────┘
                             │ D+/D- only (data)
                      ┌──────┴───────┐
                      │   ESP32-S3   │
                      │   USB-C port │
                      └──────────────┘
```

**Steps:**
1. Cut a USB cable or get a USB breakout board
2. Connect **5V and GND** from your power supply directly to keyboard's USB power
3. Connect only **D+ and D-** (data lines) through the ESP32-S3 USB-C port

#### Option 3: ESP32-S3-USB-OTG Board

The **ESP32-S3-USB-OTG** development board has a dedicated USB-A host port with proper 5V output - no modifications needed.

#### Option 4: Modify DevKit (Advanced)

Some boards have solder pads to enable 5V on USB-C. Check your board's schematic for pads labeled "USB_OTG" or similar.

## Quick Start

### 1. Clone and Build

```bash
git clone https://github.com/ethanhome/ESP32S3-USB-Keyboard-To-BLE
cd ESP32S3-USB-Keyboard-To-BLE

# Build with PlatformIO
pio run

# Upload to ESP32-S3
pio run -t upload
```

The firmware uses NimBLE-Arduino 2.5.1 and exposes one HID service with a
keyboard and a mouse report. After upgrading from a keyboard-only version,
forget the old Bluetooth device on every computer/phone and pair again to
refresh cached services (see [Mouse](#mouse)).

For troubleshooting, use a 115200 baud UART monitor. Startup should report
`external Hub support: enabled`, followed by `Keyboard input started` (or
`Mouse input started`) with the device's address and interface number when a
supported keyboard or mouse is attached; every other HID interface logs one
`Skipping ...` line with the reason. Key presses
produce `[KB]` reports; successful BLE setup logs encrypted authentication and
`Keyboard notifications: enabled`. Only USB boot-protocol keyboard and mouse
interfaces are forwarded; vendor-specific/NKRO interfaces are skipped, and so
is a mouse interface on a device that also has a boot keyboard interface.

When `CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK` is enabled, the host must
provide an enumeration callback that accepts devices. The firmware supplies this
callback; otherwise ESP-IDF 5.5 can cancel enumeration even when the root port
reports `connected=1`. Five-second status logging is disabled to avoid periodic
TX LED flashes while idle. Startup, keyboard, connection, and error logs remain
available; `USBManager::logStatus()` is retained for additional diagnostics.

## Configuration

### Device Name

Edit `src/Config.h`:

```cpp
#define DEVICE_NAME_1 "USB-BLE Dev 1"
#define DEVICE_MANUFACTURER "Custom"
```

### Board Selection

The project is configured for `esp32-s3-devkitc-1`. For other boards, edit `platformio.ini`:

```ini
board = esp32-s3-devkitc-1  ; Change to your board
```

Your board needs to have USB-OTG.

## Hardware Limitations and Known Issues

### USB Host Channel Limits
The ESP32-S3 has a hardware limitation on the number of USB Host channels (pipes).

**Consequence:** If you connect a complex hub with multiple devices (e.g., a "Gaming" keyboard that shows up as 3-4 different HID interfaces + a mouse + a hub), you may run out of hardware channels.
- **Symptoms:** You will see `No more HCD channels available` in the Serial logs, and some devices or interfaces will fail to initialize.
- **Recommendation:** Use a simple USB hub and avoid devices that present too many virtual interfaces if you plan to use them simultaneously.

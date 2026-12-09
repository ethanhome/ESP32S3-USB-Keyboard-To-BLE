// Mac observer for the hardware-in-the-loop test: records what the bridge's
// BLE keyboard actually delivers to this Mac, and nothing from other keyboards.
//
// Build: swiftc -O tools/hil/observer.swift -o .pio/hil/observer
// Usage: observer [--vid 0x05AC] [--pid 0x8210] [--no-seize]
//
// Prints one JSON object per line on stdout:
//   {"event":"device","state":"added","name":"USB-BLE Dev 2","seized":true}
//   {"event":"device","state":"removed","name":"USB-BLE Dev 2"}
//   {"event":"key","t":1765170000.123,"usage":104,"down":true}
//   {"event":"error","message":"..."}
// "usage" is the HID keyboard usage (page 7), modifiers included as 224-231.
//
// Needs Input Monitoring for the app that runs it (System Settings > Privacy &
// Security > Input Monitoring).

import Foundation
import IOKit.hid

setvbuf(stdout, nil, _IOLBF, 0)

func emit(_ object: [String: Any]) {
  guard let data = try? JSONSerialization.data(withJSONObject: object, options: [.sortedKeys]),
    let line = String(data: data, encoding: .utf8)
  else { return }
  print(line)
}

func parseNumber(_ text: String) -> Int? {
  text.lowercased().hasPrefix("0x") ? Int(text.dropFirst(2), radix: 16) : Int(text)
}

var vendorID = 0x05AC
var productID = 0x8210
var seize = true
var args = CommandLine.arguments.dropFirst()
while let arg = args.popFirst() {
  switch arg {
  case "--vid": vendorID = args.popFirst().flatMap(parseNumber) ?? vendorID
  case "--pid": productID = args.popFirst().flatMap(parseNumber) ?? productID
  case "--no-seize": seize = false
  default:
    FileHandle.standardError.write("unknown argument: \(arg)\n".data(using: .utf8)!)
    exit(2)
  }
}

func productName(_ device: IOHIDDevice) -> String {
  IOHIDDeviceGetProperty(device, kIOHIDProductKey as CFString) as? String ?? "?"
}

let valueCallback: IOHIDValueCallback = { _, _, _, value in
  let element = IOHIDValueGetElement(value)
  let page = IOHIDElementGetUsagePage(element)
  let usage = IOHIDElementGetUsage(element)
  // Page 7 also reports rollover/undefined usages (0-3, 0xFFFFFFFF); skip them.
  guard page == UInt32(kHIDPage_KeyboardOrKeypad), usage >= 4, usage <= 0xE7 else { return }
  emit([
    "event": "key", "t": Date().timeIntervalSince1970, "usage": Int(usage),
    "down": IOHIDValueGetIntegerValue(value) != 0,
  ])
}

let matchCallback: IOHIDDeviceCallback = { _, _, _, device in
  var seized = false
  if seize {
    let status = IOHIDDeviceOpen(device, IOOptionBits(kIOHIDOptionsTypeSeizeDevice))
    seized = status == kIOReturnSuccess
    if !seized {
      emit(["event": "error", "message": "seize failed: 0x\(String(UInt32(bitPattern: status), radix: 16))"])
    }
  }
  if !seized {
    let status = IOHIDDeviceOpen(device, IOOptionBits(kIOHIDOptionsTypeNone))
    if status != kIOReturnSuccess {
      emit(["event": "error", "message": "open failed: 0x\(String(UInt32(bitPattern: status), radix: 16)) (Input Monitoring permission?)"])
      return
    }
  }
  IOHIDDeviceRegisterInputValueCallback(device, valueCallback, nil)
  emit(["event": "device", "state": "added", "name": productName(device), "seized": seized])
}

let removeCallback: IOHIDDeviceCallback = { _, _, _, device in
  emit(["event": "device", "state": "removed", "name": productName(device)])
}

let manager = IOHIDManagerCreate(kCFAllocatorDefault, IOOptionBits(kIOHIDOptionsTypeNone))
IOHIDManagerSetDeviceMatching(manager, [
  kIOHIDVendorIDKey: vendorID,
  kIOHIDProductIDKey: productID,
  kIOHIDPrimaryUsagePageKey: kHIDPage_GenericDesktop,
  kIOHIDPrimaryUsageKey: kHIDUsage_GD_Keyboard,
] as CFDictionary)
IOHIDManagerRegisterDeviceMatchingCallback(manager, matchCallback, nil)
IOHIDManagerRegisterDeviceRemovalCallback(manager, removeCallback, nil)
IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetCurrent(), CFRunLoopMode.defaultMode.rawValue)

signal(SIGTERM) { _ in exit(0) }
signal(SIGINT) { _ in exit(0) }
emit(["event": "ready", "vid": vendorID, "pid": productID])
CFRunLoopRun()

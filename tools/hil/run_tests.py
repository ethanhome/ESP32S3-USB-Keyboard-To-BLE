#!/usr/bin/env python3
"""Hardware-in-the-loop test: inject keyboard and mouse reports over the
board's serial port and check what this Mac receives over BLE. See
tools/hil/README.md.

Run with PlatformIO's Python, which already has pyserial:
    ~/.platformio/penv/bin/python tools/hil/run_tests.py [--flash]
"""

import argparse
import glob
import json
import os
import queue
import re
import subprocess
import sys
import threading
import time

import serial

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import nvs_dump  # noqa: E402
import serial_log  # noqa: E402

OBSERVER_SRC = os.path.join(ROOT, "tools", "hil", "observer.swift")
OBSERVER_BIN = os.path.join(ROOT, ".pio", "hil", "observer")
# This Mac's slot, kept from the last run that saw it, so setup can switch the
# board back when it was left on another slot.
HOME_SLOT_FILE = os.path.join(ROOT, ".pio", "hil", "home_slot")

# HID keyboard usages. Test keys do nothing on macOS, in case the bridge cannot
# be seized and they reach the frontmost app. F14/F15 are brightness keys and
# F16-F18 are monctl's signal keys, so neither is used for plain keys.
F13, F19 = 0x68, 0x6E
F16 = 0x6B
SCROLL_LOCK, KEY_L, KEY_1 = 0x47, 0x0F, 0x1E
LEFT_SHIFT = 0xE1
MOD_LEFT_SHIFT = 0x02
# Mouse button 5 ("forward") is the test button: a left or right click would
# land on whatever is under the cursor if the bridge cannot be seized.
BUTTON_5 = 0x10

QUIET_S = 1.0  # how long "nothing arrives" is watched for
EVENT_TIMEOUT_S = 3.0
RECONNECT_TIMEOUT_S = 60.0
RESTART_TIMEOUT_S = 15.0  # from a restart or "switch N" to "Starting on device slot"
# Before injecting, this Mac listens this long for input the test did not
# send: a keyboard or mouse plugged into the bridge, which the observer cannot
# tell from injected reports.
PHYSICAL_INPUT_LISTEN_S = 2.0
PHYSICAL_INPUT_LISTED = 5  # how many of those changes the failure lists

# The switch soak test (docs/adr/0003): each slot's computer, from the owner
# table, must keep these records in NimBLE's store. local_irk is not checked:
# NimBLE writes only one, so slots paired after the migration have none.
OWNER_NAMESPACE, BOND_NAMESPACE = "usb-ble", "nimble_bond"
BOND_RECORDS = ("our_sec", "peer_sec", "cccd_sec")
ADDR_BYTES = 7  # a record starts with its computer's ble_addr_t
SOAK_SWITCHES = 20


class Failure(Exception):
    pass


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/cu.usbserial*")
                   + glob.glob("/dev/cu.wchusbserial*"))
    if len(ports) != 1:
        raise Failure(f"cannot pick the board's serial port from {ports}; pass --port")
    return ports[0]


class Board:
    """The bridge's serial port: sends commands and collects output lines."""

    def __init__(self, port, verbose):
        self.lines = queue.Queue()
        self.history = []  # every line since the port was opened
        self.verbose = verbose
        self.port = serial.Serial()
        self.port.port = port
        self.port.baudrate = 115200
        self.port.timeout = 0.1
        # Keeping DTR/RTS low should stop opening the port from resetting the
        # board; on macOS this board resets anyway, which main() allows for.
        self.port.dtr = False
        self.port.rts = False
        self.reopen()

    def reopen(self):
        """Opens the port, after close(); history starts over."""
        self.history = []
        self.drain()
        self.port.open()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        buffer = b""
        while True:
            try:
                buffer += self.port.read(4096)
            except (serial.SerialException, OSError):
                return  # closed, possibly mid-read
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
                line = raw.decode(errors="replace").rstrip()
                if self.verbose:
                    print(f"    board| {line}")
                self.history.append(line)
                self.lines.put(line)

    def drain(self):
        while not self.lines.empty():
            self.lines.get_nowait()

    def send(self, command):
        print(f"  > {command}")
        try:
            self.port.write((command + "\n").encode())
        except serial.SerialException as error:
            raise Failure(f"sending {command!r} failed: {error}") from None

    def expect(self, pattern, timeout=EVENT_TIMEOUT_S):
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                line = self.lines.get(timeout=deadline - time.time())
            except queue.Empty:
                break
            match = re.search(pattern, line)
            if match:
                return match
        raise Failure(f"board never printed /{pattern}/")

    def seen(self, pattern, timeout=EVENT_TIMEOUT_S):
        """Like expect(), but also matches lines printed before, back to when
        the port was opened. Returns the match."""
        for line in self.history:
            match = re.search(pattern, line)
            if match:
                return match
        return self.expect(pattern, timeout)

    def key(self, modifiers=0, *keys):
        codes = list(keys) + [0] * (6 - len(keys))
        self.send("key " + " ".join(f"{b:02X}" for b in [modifiers] + codes))
        self.expect(r"^\[Serial\] key ")

    def mouse(self, buttons=0, x=0, y=0, wheel=0, mouse=1):
        """Injects one report from injected mouse `mouse`; x, y and wheel are
        signed."""
        self.send(f"mouse{mouse} " + " ".join(f"{b & 0xFF:02X}"
                                              for b in [buttons, x, y, wheel]))
        self.expect(rf"^\[Serial\] mouse{mouse} ")

    def mouse_burst(self, count, x=0, y=0):
        """Injects `count` movement reports back to back, without waiting for
        each echo, so several land between two merged reports."""
        line = "mouse " + " ".join(f"{b & 0xFF:02X}" for b in [0, x, y, 0]) + "\n"
        print(f"  > {line.strip()} (x{count})")
        self.port.write(line.encode() * count)
        for _ in range(count):
            self.expect(r"^\[Serial\] mouse1 ")

    def mouse_gone(self, mouse=1):
        self.send(f"mouse{mouse} gone")
        self.expect(rf"^\[Serial\] mouse{mouse} gone")

    def close(self):
        self.port.close()
        self.reader.join(timeout=1)
        if self.reader.is_alive():
            # A second reader after reopen() would split lines between them.
            raise Failure(f"{self.port.port}: the reader did not stop after closing")


def wait_for_boot(board):
    """After opening the port: on this board that resets it despite DTR/RTS
    staying low, so waits for READY if it restarted. True if it did."""
    try:
        board.expect(r"^rst:", timeout=1.5)
    except Failure:
        return False
    board.expect(r"READY", timeout=RESTART_TIMEOUT_S)
    return True


def read_board_nvs(board):
    """The board's NVS as nvs_dump.items() returns it. esptool cannot read
    flash while this script holds the port, so the port is closed meanwhile
    and reopened after, once the board has booted again."""
    offset, size, _ = nvs_dump.nvs_partition(ROOT, [nvs_dump.FRAMEWORK_PARTITIONS])
    board.close()
    image, failure = None, None
    try:
        image = nvs_dump.read_flash(board.port.port, offset, size)
    except serial_log.Error as error:
        failure = f"reading NVS failed: {error}"
    try:
        board.reopen()
        wait_for_boot(board)
    except (serial.SerialException, Failure) as error:
        failure = (f"{failure}; " if failure else "") + \
            f"reopening {board.port.port} after reading NVS failed: {error}"
    if failure:
        raise Failure(failure)
    return nvs_dump.items(image)


class Observer:
    """The Mac side: what the bridge's BLE keyboard delivers to this Mac."""

    def __init__(self, verbose):
        build_observer()
        self.events = queue.Queue()
        self.verbose = verbose
        self.device = None
        # The observer matched the bridge but could not open it: the bridge is
        # on this Mac's slot, and this app lacks Input Monitoring permission.
        self.open_failed = False
        self.process = subprocess.Popen([OBSERVER_BIN], stdout=subprocess.PIPE, text=True)
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.process.stdout:
            event = json.loads(line)
            if self.verbose:
                print(f"    mac  | {line.rstrip()}")
            kind = event["event"]
            if kind == "error":
                print(f"  ! observer: {event['message']}")
                if event["message"].startswith("open failed"):
                    self.open_failed = True
            else:
                self.events.put(event)

    def drain(self):
        while not self.events.empty():
            self.events.get_nowait()

    def wait_for_device(self, timeout=RECONNECT_TIMEOUT_S):
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                event = self.events.get(timeout=deadline - time.time())
            except queue.Empty:
                break
            if event["event"] == "device" and event["state"] == "added":
                self.device = event
                return event
        if self.open_failed:
            raise Failure("the bridge is connected to this Mac, but the observer "
                          "cannot open it: grant Input Monitoring permission to the "
                          "app running this script")
        raise Failure("the bridge never showed up as a keyboard on this Mac "
                      "(not connected, or no Input Monitoring permission)")

    def changes(self, count, timeout=EVENT_TIMEOUT_S):
        """Collects the next `count` input changes (see down(), up(), button()
        and move()), then watches a moment longer so extra changes are caught
        too."""
        changes = []
        deadline = time.time() + timeout
        while True:
            wait = deadline - time.time() if len(changes) < count else 0.3
            try:
                event = self.events.get(timeout=max(wait, 0))
            except queue.Empty:
                return changes
            change = input_change(event)
            if change:
                changes.append(change)

    def first_changes(self, timeout, most):
        """Watches up to `timeout` seconds for input changes and returns as
        soon as any arrive: the first, and up to `most` in all that follow
        within a moment. Unlike changes(), it ends even if they never stop."""
        changes = []
        deadline = time.time() + timeout
        while len(changes) < most:
            try:
                event = self.events.get(timeout=max(deadline - time.time(), 0))
            except queue.Empty:
                break
            change = input_change(event)
            if change:
                if not changes:
                    deadline = min(deadline, time.time() + 0.3)
                changes.append(change)
        return changes

    def collect(self, quiet=QUIET_S, timeout=10.0):
        """Collects input changes until none arrive for `quiet` seconds."""
        changes = []
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                event = self.events.get(timeout=quiet)
            except queue.Empty:
                break
            change = input_change(event)
            if change:
                changes.append(change)
        return changes

    def close(self):
        self.process.terminate()
        self.process.wait()


def input_change(event):
    """An observer event as an input change (see Observer.changes()), or None
    for events that are not input, such as the bridge connecting."""
    kind = event["event"]
    if kind == "key":
        return ("key", event["usage"], event["down"])
    if kind == "button":
        return ("button", event["button"], event["down"])
    if kind == "move":
        return ("move", event["axis"], event["value"])
    return None


def build_observer():
    if (os.path.exists(OBSERVER_BIN)
            and os.path.getmtime(OBSERVER_BIN) >= os.path.getmtime(OBSERVER_SRC)):
        return
    os.makedirs(os.path.dirname(OBSERVER_BIN), exist_ok=True)
    print("Building observer...")
    subprocess.run(["swiftc", "-O", OBSERVER_SRC, "-o", OBSERVER_BIN], check=True)


def read_home_slot(path=HOME_SLOT_FILE):
    """This Mac's slot as last seen by a run, or None if no run has seen it."""
    try:
        with open(path) as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


def write_home_slot(slot, path=HOME_SLOT_FILE):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(f"{slot}\n")


def bond_owners(nvs):
    """{slot: computer address} from the owner table in `nvs`, as
    nvs_dump.items() returns it."""
    owners = {}
    for key, _, _, value in nvs.get(OWNER_NAMESPACE, []):
        match = re.fullmatch(r"owner_(\d+)", key)
        if match:
            owners[int(match.group(1)) + 1] = value[:ADDR_BYTES]
    return owners


def bond_problems(nvs, owners_at_start):
    """What is wrong with the bonds in `nvs`: one line per slot whose owner
    changed since `owners_at_start`, or whose computer lacks one of
    BOND_RECORDS. Empty when every slot's bond is whole."""
    # (record kind, computer address) for every record in NimBLE's store
    records = {(re.sub(r"_\d+$", "", key), value[:ADDR_BYTES])
               for key, _, _, value in nvs.get(BOND_NAMESPACE, [])}
    owners = bond_owners(nvs)
    problems = []
    for slot in sorted(set(owners) | set(owners_at_start)):
        if owners.get(slot) != owners_at_start.get(slot):
            def owner_name(addr):
                return format_addr(addr) if addr else "nobody"
            problems.append(f"slot {slot}: owned by {owner_name(owners_at_start.get(slot))} "
                            f"at the start, now by {owner_name(owners.get(slot))}")
    for slot, addr in sorted(owners.items()):
        missing = [kind for kind in BOND_RECORDS if (kind, addr) not in records]
        if missing:
            problems.append(f"slot {slot} ({format_addr(addr)}): missing "
                            + ", ".join(missing))
    return problems


def format_addr(addr):
    """aa:bb:cc:dd:ee:ff for a ble_addr_t: type byte, then the address
    little-endian."""
    return addr[6:0:-1].hex(":")


def down(usage):
    return ("key", usage, True)


def up(usage):
    return ("key", usage, False)


def button(number, is_down):
    return ("button", number, is_down)


def move(axis, value):
    return ("move", axis, value)


def check(mac, label, expected, ordered=False):
    """Compares the next input changes with `expected`. Changes caused by one
    report may arrive in any order, so by default a step is compared as a set;
    `ordered` is for steps that span several reports."""
    observed = mac.changes(len(expected),
                           timeout=EVENT_TIMEOUT_S if expected else QUIET_S)
    same = observed == expected if ordered else sorted(observed) == sorted(expected)
    if not same:
        raise Failure(f"{label}: expected {fmt(expected)}, observed {fmt(observed)}")


def fmt(changes):
    if not changes:
        return "nothing"

    def one(change):
        kind, what, value = change
        if kind == "key":
            return f"{what:#04x} {'down' if value else 'up'}"
        if kind == "button":
            return f"button {what} {'down' if value else 'up'}"
        return f"{what} {value:+d}"
    return ", ".join(one(c) for c in changes)


def expect_no_physical_input(mac):
    """Fails if input arrives while nothing is injected: someone is using the
    keyboard or mouse on the bridge, and every injected test would fail."""
    mac.drain()
    observed = mac.first_changes(PHYSICAL_INPUT_LISTEN_S, PHYSICAL_INPUT_LISTED)
    if observed:
        raise Failure(f"检测到来自桥接器的实体输入（例：{fmt(observed)}），"
                      "测试期间不要动接在板子上的键盘鼠标")


# --- Tests -----------------------------------------------------------------


def test_key_refused_while_inject_off(board, mac):
    board.send("key 00 68 00 00 00 00 00")
    board.expect(r"key refused: inject is off")
    check(mac, "refused key", [])


def test_plain_keys_arrive(board, mac):
    board.key(0, F13)
    check(mac, "F13 press", [down(F13)])
    board.key(0)
    check(mac, "F13 release", [up(F13)])
    board.key(MOD_LEFT_SHIFT, F19)
    check(mac, "Shift+F19 press", [down(LEFT_SHIFT), down(F19)])
    board.key(0)
    check(mac, "Shift+F19 release", [up(LEFT_SHIFT), up(F19)])


def lock_input(board):
    board.key(0, SCROLL_LOCK, KEY_L)
    board.expect(r"\[Lock\] Input locked")
    # Locking sends two release reports; NimBLE's debug log for them would
    # otherwise land inside the next echo.
    time.sleep(0.3)
    board.key(0)


def unlock_input(board):
    board.key(0, SCROLL_LOCK, KEY_L)
    board.expect(r"\[Lock\] Input unlocked")
    board.key(0)


def test_input_lock_blocks_injection(board, mac):
    lock_input(board)
    check(mac, "lock combo", [])
    board.key(0, F13)
    board.key(0)
    check(mac, "F13 while locked", [])

    unlock_input(board)
    check(mac, "unlock combo", [])
    board.key(0, F13)
    check(mac, "F13 after unlock", [down(F13)])
    board.key(0)
    check(mac, "F13 release after unlock", [up(F13)])


def test_input_lock_blocks_mouse(board, mac):
    lock_input(board)
    check(mac, "lock combo", [])
    board.mouse(0, 5, -5)
    board.mouse(0, -5, 5)
    board.mouse(0, 0, 0, 1)
    board.mouse(0, 0, 0, -1)
    board.mouse(BUTTON_5)
    board.mouse(0)
    check(mac, "mouse while locked", [])

    unlock_input(board)
    check(mac, "unlock combo", [])
    board.mouse(0, 5, -5)
    check(mac, "move after unlock", [move("x", 5), move("y", -5)])
    board.mouse(0, -5, 5)
    check(mac, "move back after unlock", [move("x", -5), move("y", 5)])
    board.mouse(BUTTON_5)
    check(mac, "button press after unlock", [button(5, True)])
    board.mouse(0)
    check(mac, "button release after unlock", [button(5, False)])


def test_locking_releases_mouse_buttons(board, mac):
    board.mouse(BUTTON_5)
    check(mac, "button press", [button(5, True)])
    lock_input(board)
    check(mac, "lock combo", [button(5, False)])
    board.mouse(0)
    check(mac, "button release while locked", [])
    unlock_input(board)
    check(mac, "unlock combo", [])


def test_mouse_reports_arrive(board, mac):
    board.send("inject off")
    board.expect(r"\[Serial\] inject off")
    board.send("mouse 00 05 00 00")
    board.expect(r"mouse refused: inject is off")
    check(mac, "refused mouse", [])
    board.send("inject on")
    board.expect(r"INJECT ON")

    board.mouse(0, 5, -5)
    check(mac, "move", [move("x", 5), move("y", -5)])
    board.mouse(0, -5, 5)
    check(mac, "move back", [move("x", -5), move("y", 5)])
    board.mouse(0, 0, 0, 1)
    check(mac, "wheel", [move("wheel", 1)])
    board.mouse(0, 0, 0, -1)
    check(mac, "wheel back", [move("wheel", -1)])
    board.mouse(BUTTON_5)
    check(mac, "button press", [button(5, True)])
    board.mouse(0)
    check(mac, "button release", [button(5, False)])


def test_fast_movement_is_not_lost(board, mac):
    # More movement per report than fits once merged, injected faster than
    # the loop sends, so merging has to carry the rest over.
    for step, label in ((100, "out"), (-100, "back")):
        board.mouse_burst(40, x=step, y=-step)
        changes = mac.collect()
        others = [c for c in changes if c[0] != "move" or c[1] not in ("x", "y")]
        total_x = sum(c[2] for c in changes if c[:2] == ("move", "x"))
        total_y = sum(c[2] for c in changes if c[:2] == ("move", "y"))
        if (total_x, total_y) != (40 * step, -40 * step) or others:
            raise Failure(f"burst {label}: expected x {40 * step:+d}, y {-40 * step:+d}, "
                          f"observed x {total_x:+d}, y {total_y:+d}"
                          + (f" and {fmt(others)}" if others else ""))
        print(f"  {label}: x {total_x:+d}, y {total_y:+d} in "
              f"{sum(1 for c in changes if c[:2] == ('move', 'x'))} reports")


def test_gone_mouse_releases_its_buttons(board, mac):
    board.mouse(BUTTON_5, mouse=1)
    check(mac, "mouse 1 press", [button(5, True)])
    board.mouse(BUTTON_5, mouse=2)
    check(mac, "mouse 2 press while mouse 1 holds", [])
    board.mouse_gone(2)
    check(mac, "mouse 2 gone while mouse 1 holds", [])
    board.mouse_gone(1)
    check(mac, "mouse 1 gone", [button(5, False)])


def test_usb_interfaces(board, mac):
    # Logged while the board boots, which opening the port causes on this Mac.
    # Hub devices may enumerate a few seconds after READY.
    board.seen(r"\[USB\] Skipping mouse interface .*: its device also has a boot "
               r"keyboard", timeout=10)
    board.seen(r"\[USB\] Mouse input started", timeout=10)


def test_inject_off_releases_held_keys(board, mac):
    board.key(0, F13)
    check(mac, "F13 press", [down(F13)])
    board.mouse(BUTTON_5)
    check(mac, "button press", [button(5, True)])
    board.send("inject off")
    board.expect(r"\[Serial\] inject off")
    check(mac, "inject off", [up(F13), button(5, False)])
    board.send("inject on")
    board.expect(r"INJECT ON")


def return_home(board, mac, home, left_for):
    """Switches the board back to this Mac's slot after a test sent it to
    `left_for`, trying once more if it does not restart, and waits for this
    Mac to see it again. Returns that device, or None if the board had never
    left this Mac's slot."""
    for attempt in range(2):
        if attempt:
            print(f"  the board did not restart on slot {home}; trying again")
            time.sleep(2)
        board.drain()
        board.send(f"switch {home}")
        try:
            # A board that is on `home` already does not restart.
            match = board.expect(rf"\[Config\] Starting on device slot {home}|"
                                 rf"\[BLE\] Already on slot {home}",
                                 timeout=RESTART_TIMEOUT_S)
            break
        except Failure:
            pass
    else:
        raise Failure(f"could not switch the board back to slot {home}; it may be "
                      f"left on slot {left_for}")
    if match.group(0).startswith("[BLE]"):
        return None
    print(f"  waiting for slot {home} to reconnect to this Mac...")
    return mac.wait_for_device()


def recover_slot(board, mac, home):
    """Called when setup never saw the bridge on this Mac, with the port just
    opened (which restarts the board): reads the board's slot from its boot
    log and switches it back to `home`, this Mac's slot from the last run.
    Returns the device this Mac then sees."""
    try:
        slot = int(board.seen(r"\[Config\] Starting on device slot (\d)",
                              timeout=RESTART_TIMEOUT_S).group(1))
    except Failure:
        raise Failure("the bridge never showed up as a keyboard on this Mac, and "
                      "the board's slot could not be read from its boot log") from None
    if home is None:
        raise Failure(f"the bridge never showed up on this Mac; the board is on slot "
                      f"{slot}; which slot is this Mac paired with? Switch back "
                      f"with `switch M` on the serial port")
    if slot != home:
        print(f"  the board is on slot {slot}, not this Mac's slot {home}; "
              f"switching back")
        # Commands sent while the board is still starting may be lost; the
        # retry in return_home() covers a board that never prints READY.
        try:
            board.seen(r"READY", timeout=RESTART_TIMEOUT_S)
        except Failure:
            pass
        return return_home(board, mac, home, slot)
    print(f"  the board is on this Mac's slot {slot}; waiting for it once more...")
    try:
        return mac.wait_for_device()
    except Failure:
        raise Failure(f"the board is on slot {slot}, this Mac's slot, but never showed "
                      f"up as a keyboard here (not paired with this Mac, or no Input "
                      f"Monitoring permission)") from None


def come_home(board, mac, home, left_for, failure):
    """Ends a test that switched the board away: brings it back to `home`
    whatever happened, for the next test and run, then raises `failure` (with
    any trouble coming back) if the test failed. Returns return_home()'s
    device."""
    # The board may still be starting on `left_for`.
    mac.drain()
    time.sleep(2)
    try:
        device = return_home(board, mac, home, left_for)
    except Failure as stuck:
        if failure:
            raise Failure(f"{failure}; {stuck}") from failure
        raise
    if failure:
        raise failure
    return device


def make_switch_test(home, target):
    def switch_away(board, mac):
        signal = F16 + target - 1
        board.mouse(BUTTON_5)
        check(mac, "button press", [button(5, True)])
        board.send(f"switch {target}")
        board.expect(rf"\[Serial\] switch {target}")
        # The computer being left must not stay dragging: the mouse button is
        # released before the signal key.
        check(mac, f"switch {target}",
              [button(5, False), down(signal), up(signal)], ordered=True)
        board.expect(rf"\[Config\] Starting on device slot {target}",
                     timeout=RESTART_TIMEOUT_S)

    def test_switch_sends_signal_key(board, mac):
        failure = None
        try:
            switch_away(board, mac)
        except Failure as error:
            failure = error
        come_home(board, mac, home, target, failure)
    test_switch_sends_signal_key.__name__ = f"test_switch_{target}_sends_signal_key"
    return test_switch_sends_signal_key


def make_switch_soak_test(home, read_nvs, switches=SOAK_SWITCHES):
    """Switches the board round the three slots `switches` times, starting
    from `home`, and after each switch checks with `read_nvs(board)` that every
    slot keeps its computer and that computer's bond records. Ends back on
    `home`, checking this Mac reconnects encrypted and receives keys."""
    def test_switch_soak(board, mac):
        failure = None
        slot = home
        try:
            nvs = read_nvs(board)
            owners = bond_owners(nvs)
            problems = bond_problems(nvs, owners)
            if home not in owners:
                problems.insert(0, f"slot {home}, this Mac's, has no computer in "
                                   f"the owner table")
            if problems:
                raise Failure("before switching: " + "; ".join(problems))
            print(f"  owners: " + (", ".join(f"slot {s} {format_addr(a)}"
                                             for s, a in sorted(owners.items()))
                                   or "none"))
            for n in range(1, switches + 1):
                target = slot % 3 + 1
                where = f"switch {n} of {switches}, to slot {target}"
                board.drain()
                board.send(f"switch {target}")
                try:
                    board.expect(rf"\[Config\] Starting on device slot {target}",
                                 timeout=RESTART_TIMEOUT_S)
                    slot = target
                    problems = bond_problems(read_nvs(board), owners)
                except Failure as error:
                    raise Failure(f"{where}: {error}") from error
                if problems:
                    raise Failure(f"{where}: " + "; ".join(problems))
        except Failure as error:
            failure = error
        if come_home(board, mac, home, slot, failure):
            board.expect(r"\[BLE\] Authentication: encrypted=1 bonded=1",
                         timeout=RECONNECT_TIMEOUT_S)
        board.send("inject on")
        board.expect(r"INJECT ON")
        board.key(0, F13)
        check(mac, "F13 press after switching", [down(F13)])
        board.key(0)
        check(mac, "F13 release after switching", [up(F13)])
    return test_switch_soak


def with_monctl_paused(test):
    def paused(board, mac):
        running = subprocess.run(["pgrep", "-x", "monctl"],
                                 capture_output=True).returncode == 0
        if running:
            print("  pausing monctl so the signal key does not switch the monitor")
            subprocess.run(["pkill", "-x", "monctl"])
            time.sleep(1)
        try:
            test(board, mac)
        finally:
            if running:
                print("  reopening monctl")
                subprocess.run(["open", "-a", "monctl"])
    paused.__name__ = test.__name__
    return paused


# ---------------------------------------------------------------------------


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--flash", action="store_true", help="build and flash first")
    parser.add_argument("--port", help="board serial port (default: auto-detect)")
    parser.add_argument("--switch-to", type=int, choices=[1, 2, 3],
                        help="slot the switch test leaves for (default: slot 1, or 2 if this Mac is on slot 1); its computer receives a signal key on the way back")
    parser.add_argument("--skip-switch", action="store_true",
                        help="skip the switch test (it restarts the board twice and "
                             "pauses monctl on this Mac)")
    parser.add_argument("--switch-soak", action="store_true",
                        help=f"run only the switch soak test: {SOAK_SWITCHES} slot switches, "
                             "checking every slot's bond records in NVS after each. Not "
                             "part of a normal run: every switch writes flash")
    parser.add_argument("--skip-usb", action="store_true",
                        help="skip the USB interface test (needs the Cherry keyboard "
                             "and a mouse on the hub)")
    parser.add_argument("-v", "--verbose", action="store_true",
                        help="print every board line and observer event")
    args = parser.parse_args()

    port = args.port or find_port()
    if args.flash:
        print("Flashing...")
        subprocess.run(["pio", "run", "-t", "upload", "--upload-port", port],
                       cwd=ROOT, check=True)

    mac = Observer(args.verbose)
    board = None
    failures = []
    try:
        try:
            device = mac.wait_for_device()
        except Failure:
            if mac.open_failed:
                raise
            # Perhaps a run left the board on another slot.
            print("  the bridge is not on this Mac; reading its slot from the board...")
            board = Board(port, args.verbose)
            device = recover_slot(board, mac, read_home_slot())
            time.sleep(1)
        print(f"Observing {device['name']} (seized: {device['seized']})")
        slot = re.search(r"(\d)$", device["name"])
        if not slot:
            raise Failure(f"cannot tell this Mac's slot from {device['name']!r}")
        home = int(slot.group(1))
        write_home_slot(home)

        if board is None:
            board = Board(port, args.verbose)
            # Let a board that opening the port reset reconnect before testing.
            if wait_for_boot(board):
                print("  board restarted on open; waiting for it to reconnect...")
                mac.wait_for_device()
                time.sleep(1)
        board.drain()
        print("- listening for physical input")
        expect_no_physical_input(mac)

        tests = [test_key_refused_while_inject_off]
        if not args.skip_usb:
            tests.insert(0, test_usb_interfaces)
        injected = [test_plain_keys_arrive, test_mouse_reports_arrive,
                    test_fast_movement_is_not_lost,
                    test_gone_mouse_releases_its_buttons,
                    test_input_lock_blocks_injection,
                    test_input_lock_blocks_mouse,
                    test_locking_releases_mouse_buttons,
                    test_inject_off_releases_held_keys]
        if args.switch_soak:
            tests = []
            soak = make_switch_soak_test(home, read_board_nvs)
            # Every switch away from this Mac sends it a signal key.
            injected = [soak if device["seized"] else with_monctl_paused(soak)]
        elif not args.skip_switch:
            target = args.switch_to or (1 if home != 1 else 2)
            if target == home:
                raise Failure("--switch-to must differ from this Mac's slot")
            switch_test = make_switch_test(home, target)
            if not device["seized"]:
                # The signal key reaches macOS, and monctl would switch the
                # monitor on it.
                switch_test = with_monctl_paused(switch_test)
            injected.append(switch_test)

        for test in tests:
            failures += run(test, board, mac)
        board.send("inject on")
        board.expect(r"INJECT ON")
        try:
            for test in injected:
                failures += run(test, board, mac)
        finally:
            # A restart already turned injection off; this is harmless then.
            board.send("inject off")
            board.expect(r"\[Serial\] inject off")
    except Failure as error:
        failures.append(("setup", str(error)))
    finally:
        if board:
            board.close()
        time.sleep(0.3)
        mac.close()

    print()
    if failures:
        for name, message in failures:
            print(f"FAIL {name}: {message}")
        return 1
    print("PASS")
    return 0


def run(test, board, mac):
    print(f"- {test.__name__}")
    mac.drain()
    try:
        test(board, mac)
    except Failure as error:
        # Leave no key or button held for the next test.
        try:
            board.key(0)
            board.mouse(0)
        except Failure:
            pass
        return [(test.__name__, str(error))]
    return []


if __name__ == "__main__":
    sys.exit(main())

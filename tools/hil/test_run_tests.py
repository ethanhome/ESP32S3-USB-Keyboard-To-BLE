"""Tests for the slot recovery and the switch soak test in
tools/hil/run_tests.py. Run with:
    ~/.platformio/penv/bin/python -m unittest tools/hil/test_run_tests.py
"""

import os
import queue
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run_tests  # noqa: E402

DEVICE = {"event": "device", "state": "added", "name": "USB-BLE Dev 2",
          "seized": False}


class ScriptedBoard(run_tests.Board):
    """The board's serial port, without a port: `boot` is what it prints when
    opened, and each command sent answers with the next of its scripted
    replies (none once they run out)."""

    def __init__(self, boot=(), replies=None):
        self.lines = queue.Queue()
        self.history = []
        self.verbose = False
        self.replies = {command: list(answers)
                        for command, answers in (replies or {}).items()}
        self.sent = []
        self._print(*boot)

    def _print(self, *lines):
        for line in lines:
            self.history.append(line)
            self.lines.put(line)

    def send(self, command):
        self.sent.append(command)
        answers = self.replies.get(command)
        if answers:
            self._print(*answers.pop(0))


class ScriptedMac:
    """This Mac: each wait for the bridge gets the next scripted outcome, a
    device or a Failure."""

    def __init__(self, *outcomes):
        self.outcomes = list(outcomes)

    def drain(self):
        pass

    def wait_for_device(self):
        outcome = self.outcomes.pop(0)
        if isinstance(outcome, Exception):
            raise outcome
        return outcome


def starting(slot):
    return [f"[Serial] switch {slot}", "[System] Restarting to apply new slot settings...",
            "rst:0xc (RTC_SW_CPU_RST)", f"[Config] Starting on device slot {slot}"]


class FastTest(unittest.TestCase):
    """Switches answer within a moment, so a missing answer fails fast."""

    def setUp(self):
        patches = [mock.patch.object(run_tests, "RESTART_TIMEOUT_S", 0.05),
                   mock.patch.object(run_tests.time, "sleep")]
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)


class ReturnHomeTest(FastTest):
    def test_switches_back_and_waits_for_this_mac(self):
        board = ScriptedBoard(replies={"switch 2": [starting(2)]})
        mac = ScriptedMac(DEVICE)
        run_tests.return_home(board, mac, home=2, left_for=1)
        self.assertEqual(board.sent, ["switch 2"])
        self.assertEqual(mac.outcomes, [])

    def test_retries_once_when_the_board_does_not_restart(self):
        board = ScriptedBoard(replies={"switch 2": [[], starting(2)]})
        mac = ScriptedMac(DEVICE)
        run_tests.return_home(board, mac, home=2, left_for=1)
        self.assertEqual(board.sent, ["switch 2", "switch 2"])
        self.assertEqual(mac.outcomes, [])

    def test_accepts_a_board_that_never_left(self):
        # The test failed before the switch happened; the board stays put and
        # this Mac never loses it.
        board = ScriptedBoard(replies={"switch 2": [["[Serial] switch 2",
                                                     "[BLE] Already on slot 2"]]})
        mac = ScriptedMac()
        run_tests.return_home(board, mac, home=2, left_for=1)
        self.assertEqual(board.sent, ["switch 2"])

    def test_names_the_slot_the_board_may_be_left_on(self):
        board = ScriptedBoard(replies={"switch 2": [[], []]})
        with self.assertRaisesRegex(run_tests.Failure, "may be left on slot 1"):
            run_tests.return_home(board, ScriptedMac(DEVICE), home=2, left_for=1)
        self.assertEqual(board.sent, ["switch 2", "switch 2"])


class RecoverSlotTest(FastTest):
    """Setup could not see the bridge on this Mac and opened the port, which
    restarted the board."""

    NOT_SEEN = run_tests.Failure("the bridge never showed up")

    def test_switches_a_board_on_another_slot_back_to_this_mac(self):
        board = ScriptedBoard(boot=starting(1)[2:] + ["READY"],
                              replies={"switch 2": [starting(2)]})
        mac = ScriptedMac(DEVICE)
        self.assertEqual(run_tests.recover_slot(board, mac, home=2), DEVICE)
        self.assertEqual(board.sent, ["switch 2"])

    def test_waits_again_when_the_board_is_already_on_this_macs_slot(self):
        board = ScriptedBoard(boot=starting(2)[2:])
        mac = ScriptedMac(DEVICE)
        self.assertEqual(run_tests.recover_slot(board, mac, home=2), DEVICE)
        self.assertEqual(board.sent, [])

    def test_blames_this_mac_when_the_board_is_on_its_slot(self):
        board = ScriptedBoard(boot=starting(2)[2:])
        with self.assertRaisesRegex(run_tests.Failure,
                                    "on slot 2, this Mac's slot.*Input Monitoring"):
            run_tests.recover_slot(board, ScriptedMac(self.NOT_SEEN), home=2)

    def test_asks_for_this_macs_slot_when_none_is_cached(self):
        board = ScriptedBoard(boot=starting(3)[2:])
        with self.assertRaisesRegex(run_tests.Failure,
                                    r"on slot 3; .*switch M"):
            run_tests.recover_slot(board, ScriptedMac(), home=None)
        self.assertEqual(board.sent, [])

    def test_says_so_when_the_boot_log_shows_no_slot(self):
        board = ScriptedBoard()
        with self.assertRaisesRegex(run_tests.Failure,
                                    "never showed up.*boot log"):
            run_tests.recover_slot(board, ScriptedMac(), home=2)


class ArrivingMac(run_tests.Observer):
    """This Mac without the observer process: `arriving` are the events that
    reach it right after it is drained."""

    def __init__(self, *arriving):
        self.events = queue.Queue()
        self.verbose = False
        self.arriving = arriving

    def drain(self):
        super().drain()
        for event in self.arriving:
            self.events.put(event)


def move(axis, value):
    return {"event": "move", "axis": axis, "value": value}


class PhysicalInputTest(unittest.TestCase):
    def setUp(self):
        patch = mock.patch.object(run_tests, "PHYSICAL_INPUT_LISTEN_S", 0.05)
        patch.start()
        self.addCleanup(patch.stop)

    def test_passes_when_nothing_arrives(self):
        run_tests.expect_no_physical_input(ArrivingMac())

    def test_ignores_input_from_before_the_check(self):
        mac = ArrivingMac()
        mac.events.put(move("x", 5))
        run_tests.expect_no_physical_input(mac)

    def test_ignores_the_bridge_reconnecting(self):
        run_tests.expect_no_physical_input(ArrivingMac(DEVICE))

    def test_fails_naming_the_input_seen(self):
        mac = ArrivingMac(move("x", 12), move("y", -3))
        with self.assertRaises(run_tests.Failure) as raised:
            run_tests.expect_no_physical_input(mac)
        message = str(raised.exception)
        self.assertIn("x +12, y -3", message)
        self.assertIn("不要动接在板子上的键盘鼠标", message)

    def test_lists_only_the_first_few_changes(self):
        mac = ArrivingMac(*[move("x", n) for n in range(1, 20)])
        with self.assertRaises(run_tests.Failure) as raised:
            run_tests.expect_no_physical_input(mac)
        message = str(raised.exception)
        self.assertIn("x +5", message)
        self.assertNotIn("x +6", message)

    def test_fails_while_the_mouse_keeps_moving(self):
        class Endless(queue.Queue):
            def get(self, block=True, timeout=None):
                return move("x", 1)

        mac = ArrivingMac()
        mac.events = Endless()
        with self.assertRaises(run_tests.Failure):
            run_tests.expect_no_physical_input(mac)


class HomeSlotCacheTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.dir.name, "hil", "home_slot")

    def tearDown(self):
        self.dir.cleanup()

    def test_written_slot_reads_back(self):
        run_tests.write_home_slot(3, self.path)
        self.assertEqual(run_tests.read_home_slot(self.path), 3)

    def test_missing_cache_reads_as_none(self):
        self.assertIsNone(run_tests.read_home_slot(self.path))

    def test_garbled_cache_reads_as_none(self):
        os.makedirs(os.path.dirname(self.path))
        with open(self.path, "w") as f:
            f.write("slot two\n")
        self.assertIsNone(run_tests.read_home_slot(self.path))


# Bond records as nvs_dump.items() returns them: the record's first 7 bytes are
# the computer's address, type first, then 6 bytes little-endian.
WIN10 = bytes([0, 0x6f, 0xf8, 0xe6, 0xc1, 0x6d, 0x2c])
MAC_MINI = bytes([0, 0xbd, 0x6f, 0x50, 0x4c, 0xf6, 0x1c])


def owner(slot, addr):
    return (f"owner_{slot - 1}", "blob", 7, addr)


def record(kind, n, addr):
    return (f"{kind}_{n}", "blob", 80, addr + bytes(73))


def bonded(*computers):
    """NVS with each (slot, address) owning its slot and fully bonded."""
    records = []
    for n, (_, addr) in enumerate(computers, 1):
        records += [record("our_sec", n, addr), record("peer_sec", n, addr),
                    record("cccd_sec", n, addr)]
    return {"usb-ble": [("slot", "u8", 1, 0)]
            + [owner(slot, addr) for slot, addr in computers],
            "nimble_bond": records}


class BondProblemsTest(unittest.TestCase):
    def test_complete_bonds_have_no_problems(self):
        nvs = bonded((1, WIN10), (2, MAC_MINI))
        self.assertEqual(run_tests.bond_problems(nvs, run_tests.bond_owners(nvs)), [])

    def test_names_the_slot_computer_and_missing_records(self):
        nvs = bonded((1, WIN10), (2, MAC_MINI))
        owners = run_tests.bond_owners(nvs)
        nvs["nimble_bond"] = [r for r in nvs["nimble_bond"]
                              if r[0] not in ("our_sec_2", "cccd_sec_2")]
        self.assertEqual(run_tests.bond_problems(nvs, owners),
                         ["slot 2 (1c:f6:4c:50:6f:bd): missing our_sec, cccd_sec"])

    def test_another_computers_records_do_not_count(self):
        nvs = bonded((1, WIN10), (2, MAC_MINI))
        owners = run_tests.bond_owners(nvs)
        nvs["nimble_bond"] = [r for r in nvs["nimble_bond"] if r[0] != "peer_sec_1"]
        nvs["nimble_bond"].append(record("peer_sec", 3, MAC_MINI))
        self.assertEqual(run_tests.bond_problems(nvs, owners),
                         ["slot 1 (2c:6d:c1:e6:f8:6f): missing peer_sec"])

    def test_a_slot_that_lost_its_owner_is_a_problem(self):
        owners = run_tests.bond_owners(bonded((1, WIN10), (2, MAC_MINI)))
        self.assertEqual(run_tests.bond_problems(bonded((1, WIN10)), owners),
                         ["slot 2: owned by 1c:f6:4c:50:6f:bd at the start, now by nobody"])

    def test_a_slot_that_changed_owner_is_a_problem(self):
        owners = run_tests.bond_owners(bonded((1, WIN10)))
        self.assertEqual(run_tests.bond_problems(bonded((1, MAC_MINI)), owners),
                         ["slot 1: owned by 2c:6d:c1:e6:f8:6f at the start, "
                          "now by 1c:f6:4c:50:6f:bd"])


ENCRYPTED = "[BLE] Authentication: encrypted=1 bonded=1"


class KeyedMac(ScriptedMac):
    """ScriptedMac that also receives `keys`, the input changes each check
    sees in turn."""

    def __init__(self, *outcomes, keys=()):
        super().__init__(*outcomes)
        self.keys = list(keys)

    def changes(self, count, timeout=None):
        return self.keys.pop(0)


class SwitchSoakTest(FastTest):
    """This Mac is on slot 2; the test switches four times: 3, 1, 2, 3."""

    def setUp(self):
        super().setUp()
        self.nvs = bonded((1, WIN10), (2, MAC_MINI))
        self.reads = []

    def read_nvs(self, board):
        self.reads.append(board)
        return self.nvs

    def soak(self):
        return run_tests.make_switch_soak_test(home=2, read_nvs=self.read_nvs,
                                               switches=4)

    def test_checks_after_every_switch_and_ends_home_with_keys_arriving(self):
        board = ScriptedBoard(replies={
            "switch 3": [starting(3), starting(3)],
            "switch 1": [starting(1)],
            "switch 2": [starting(2), starting(2) + [ENCRYPTED]],
            "inject on": [["[Serial] INJECT ON"]],
            "key 00 68 00 00 00 00 00": [["[Serial] key 00 68"]],
            "key 00 00 00 00 00 00 00": [["[Serial] key 00 00"]],
        })
        mac = KeyedMac(DEVICE, keys=[[run_tests.down(run_tests.F13)],
                                     [run_tests.up(run_tests.F13)]])
        self.soak()(board, mac)
        self.assertEqual(board.sent[:5], ["switch 3", "switch 1", "switch 2",
                                          "switch 3", "switch 2"])
        self.assertEqual(len(self.reads), 5)  # before switching, then after each
        self.assertEqual(mac.outcomes, [])

    def test_fails_when_this_macs_slot_has_no_computer_at_the_start(self):
        # Reading the wrong flash, or a lost owner table, must not pass with
        # nothing to check.
        self.nvs = bonded((1, WIN10))
        board = ScriptedBoard(replies={"switch 2": [["[BLE] Already on slot 2"]]})
        with self.assertRaisesRegex(run_tests.Failure,
                                    "before switching: slot 2, this Mac's, has no computer"):
            self.soak()(board, KeyedMac())
        self.assertEqual(board.sent, ["switch 2"])

    def test_names_the_switch_slot_and_records_and_returns_home(self):
        damaged = bonded((1, WIN10), (2, MAC_MINI))
        damaged["nimble_bond"] = [r for r in damaged["nimble_bond"]
                                  if r[0] != "cccd_sec_1"]
        reads = [self.nvs, self.nvs, damaged]
        board = ScriptedBoard(replies={"switch 3": [starting(3)],
                                       "switch 1": [starting(1)],
                                       "switch 2": [starting(2)]})
        mac = KeyedMac(DEVICE)
        soak = run_tests.make_switch_soak_test(home=2, read_nvs=lambda b: reads.pop(0),
                                               switches=4)
        with self.assertRaises(run_tests.Failure) as raised:
            soak(board, mac)
        self.assertEqual(str(raised.exception),
                         "switch 2 of 4, to slot 1: slot 1 (2c:6d:c1:e6:f8:6f): "
                         "missing cccd_sec")
        self.assertEqual(board.sent, ["switch 3", "switch 1", "switch 2"])
        self.assertEqual(mac.outcomes, [])

    def test_says_where_the_board_may_be_left_when_it_cannot_return(self):
        board = ScriptedBoard(replies={"switch 3": [starting(3)]})
        soak = run_tests.make_switch_soak_test(
            home=2, read_nvs=self.read_nvs, switches=4)
        with self.assertRaisesRegex(run_tests.Failure,
                                    "switch 2 of 4, to slot 1: board never printed.*"
                                    "may be left on slot 3"):
            soak(board, KeyedMac())


if __name__ == "__main__":
    unittest.main()

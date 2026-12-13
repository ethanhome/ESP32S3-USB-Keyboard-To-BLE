"""Tests for the slot recovery in tools/hil/run_tests.py. Run with:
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


if __name__ == "__main__":
    unittest.main()

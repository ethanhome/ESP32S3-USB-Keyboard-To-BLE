"""Tests for tools/serial_log.py. Run with:
    ~/.platformio/penv/bin/python -m unittest tools/test_serial_log.py
"""

import datetime
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import serial_log  # noqa: E402

NOON = datetime.datetime(2026, 12, 12, 12, 0, 0)


class FakeBoard:
    """Stands in for the serial port and the clock. Each read returns the next
    scripted chunk; a scripted float is that many seconds of silence. Once the
    script runs out, every read is 0.1 s of silence. Writes are recorded."""

    def __init__(self, *script):
        self.script = list(script)
        self.t = 0.0
        self.written = []

    def read(self, _size):
        if self.script and isinstance(self.script[0], bytes):
            return self.script.pop(0)
        wait = self.script.pop(0) if self.script else 0.1
        self.t += wait
        return b""

    def write(self, data):
        self.written.append(data)

    def clock(self):
        return self.t

    def now(self):
        return NOON + datetime.timedelta(seconds=self.t)


def record(board, **options):
    out, log = io.StringIO(), io.StringIO()
    options.setdefault("seconds", 1)
    code = serial_log.run(board, out=out, log=log, clock=board.clock, now=board.now, **options)
    return code, out.getvalue(), log.getvalue()


class RunTest(unittest.TestCase):
    def test_lines_are_timestamped_and_logged(self):
        board = FakeBoard(b"[USB] ready\r\n[BLE] adv", 2.0, b"ertising\r\n")
        code, out, log = record(board, seconds=5)
        self.assertEqual(code, 0)
        self.assertEqual(out, "12:00:00 [USB] ready\n12:00:02 [BLE] advertising\n")
        self.assertEqual(log, out)

    def test_grep_filters_output_but_not_the_log(self):
        board = FakeBoard(b"[USB] ready\n[Config] slot 2\nnoise\n")
        _, out, log = record(board, grep=r"\[(USB|Config)\]")
        self.assertEqual(out, "12:00:00 [USB] ready\n12:00:00 [Config] slot 2\n")
        self.assertIn("noise", log)

    def test_no_banner_drops_the_boot_info_tables(self):
        boot = (
            "rst:0x1 (POWERON),boot:0x8 (SPI_FAST_FLASH_BOOT)\r\n"
            "=========== Before Setup Start ===========\r\n"
            "Chip Info:\r\n"
            "------------------------------------------\r\n"
            "  Total Size        :   344004 B ( 335.9 KB)\r\n"
            "============ Before Setup End ============\r\n"
            "\r\n"
            "╔═══╗\r\n"
            "║  READY - Connect USB devices via hub  ║\r\n"
            "╚═══╝\r\n"
            "[Config] Starting on device slot 2\n"
            "=========== After Setup Start ============\r\n"
            "  GPIO : BUS_TYPE[bus/unit][chan]\r\n"
            "============ After Setup End =============\r\n"
            "[BLE] Connected: 1c:f6:4c:50:6f:bd\n"
        )
        _, out, log = record(FakeBoard(boot.encode()), no_banner=True)
        self.assertEqual(out, "12:00:00 rst:0x1 (POWERON),boot:0x8 (SPI_FAST_FLASH_BOOT)\n"
                              "12:00:00 [Config] Starting on device slot 2\n"
                              "12:00:00 [BLE] Connected: 1c:f6:4c:50:6f:bd\n")
        self.assertIn("Chip Info", log)

    def test_until_exits_0_at_the_first_matching_line(self):
        board = FakeBoard(b"[BLE] Advertising\n", 1.0, b"[BLE] Connected: aa\n[USB] later\n")
        code, out, _ = record(board, until=[r"Connected"], seconds=5)
        self.assertEqual(code, 0)
        self.assertEqual(out, "12:00:00 [BLE] Advertising\n12:00:01 [BLE] Connected: aa\n")

    def test_until_exits_1_on_timeout(self):
        board = FakeBoard(b"[BLE] Advertising\n")
        code, _, _ = record(board, until=[r"Connected"], seconds=3)
        self.assertEqual(code, 1)
        self.assertGreaterEqual(board.t, 3)

    def test_sends_go_out_in_order_if_the_board_does_not_reboot(self):
        board = FakeBoard(1.2, b"Inject: off\n")
        code, out, log = record(board, sends=["switch 2", "inject off"], until=["Inject: off"], seconds=5)
        self.assertEqual(code, 0)
        self.assertEqual(board.written, [b"switch 2\n", b"inject off\n"])
        self.assertEqual(out, "12:00:01 > switch 2\n12:00:01 > inject off\n12:00:01 Inject: off\n")
        self.assertEqual(log, out)

    def test_until_ignores_lines_before_the_sends_go_out(self):
        # Opening the port resets the board, which reconnects on its old slot
        # before the switch is sent; only the new slot's line counts.
        board = FakeBoard(b"ESP-ROM:esp32s3-20210327\r\n", b"Authentication: slot 2\n",
                          b"============ After Setup End =============\r\n",
                          1.0, b"[Config] Starting on device slot 3\n", b"Authentication: slot 3\n")
        code, out, _ = record(board, sends=["switch 3"], until=["Authentication"], seconds=5)
        self.assertEqual(code, 0)
        self.assertEqual(out.splitlines()[-1], "12:00:01 Authentication: slot 3")

    def test_until_patterns_match_in_order(self):
        # The old slot can reconnect just after the switch is sent, before the
        # board reboots; waiting for the new slot's boot first skips that line.
        board = FakeBoard(1.2, b"Authentication: slot 2\n", 1.0,
                          b"[Config] Starting on device slot 3\n", b"Authentication: slot 3\n")
        code, out, _ = record(board, sends=["switch 3"], until=["slot 3", "Authentication"], seconds=5)
        self.assertEqual(code, 0)
        self.assertEqual(out.splitlines()[-1], "12:00:02 Authentication: slot 3")

    def test_until_exits_1_if_a_later_pattern_never_matches(self):
        board = FakeBoard(b"[Config] Starting on device slot 3\n")
        code, _, _ = record(board, until=["slot 3", "Authentication"], seconds=3)
        self.assertEqual(code, 1)

    def test_sends_wait_for_a_reboot_to_finish(self):
        board = FakeBoard(b"\x00ESP-ROM:esp32s3-20210327\r\n", 2.0, b"[BLE] Advertising\n",
                          b"============ After Setup End =============\r\n")
        _, out, _ = record(board, sends=["inject off"], seconds=5)
        self.assertEqual(board.written, [b"inject off\n"])
        self.assertEqual(out.splitlines()[-2:], [
            "12:00:02 ============ After Setup End =============",
            "12:00:02 > inject off"])

    def test_sends_go_out_anyway_if_the_reboot_never_finishes(self):
        board = FakeBoard(b"ESP-ROM:esp32s3-20210327\r\n")
        _, out, _ = record(board, sends=["inject off"], seconds=8)
        self.assertEqual(board.written, [b"inject off\n"])
        self.assertEqual(out.splitlines()[-1], "12:00:05 > inject off")

    def test_the_boot_wait_counts_from_the_reboot(self):
        board = FakeBoard(0.9, b"ESP-ROM:esp32s3-20210327\r\n")
        record(board, sends=["inject off"], seconds=5.5)
        self.assertEqual(board.written, [])

    def test_commands_not_sent_in_time_are_reported(self):
        code, out, log = record(FakeBoard(b"ESP-ROM:esp32s3-20210327\r\n"), sends=["inject off"], seconds=2)
        self.assertEqual(code, 1)
        self.assertEqual(out.splitlines()[-1], "12:00:02 ! not sent, time ran out before the board was up: inject off")
        self.assertIn("! not sent", log)

    def test_a_last_line_without_newline_is_kept(self):
        _, out, log = record(FakeBoard(b"[USB] ready\n[BLE] half"))
        self.assertEqual(out, "12:00:00 [USB] ready\n12:00:01 [BLE] half\n")
        self.assertEqual(log, out)


class PickPortTest(unittest.TestCase):
    def test_the_only_port_is_picked(self):
        self.assertEqual(serial_log.pick_port(["/dev/cu.usbmodem5C93"]), "/dev/cu.usbmodem5C93")

    def test_no_port_is_an_error(self):
        with self.assertRaisesRegex(serial_log.Error, r"no /dev/cu\.usbmodem\* port"):
            serial_log.pick_port([])

    def test_several_ports_are_listed_in_the_error(self):
        with self.assertRaisesRegex(serial_log.Error, r"usbmodem1.*usbmodem2.*--port"):
            serial_log.pick_port(["/dev/cu.usbmodem1", "/dev/cu.usbmodem2"])


if __name__ == "__main__":
    unittest.main()

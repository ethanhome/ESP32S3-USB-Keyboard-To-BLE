#!/usr/bin/env python3
"""Watch the board's serial port: reset it, record timestamped lines, filter
them, send commands. Run with PlatformIO's Python, which has pyserial:
    ~/.platformio/penv/bin/python tools/serial_log.py --help
"""

import argparse
import datetime
import glob
import os
import re
import signal
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOG_DIR = os.path.join(ROOT, ".pio", "logs")
PID_FILE = os.path.join(LOG_DIR, "serial_log.pid")
PORT_GLOB = "/dev/cu.usbmodem*"

# Arduino-ESP32 prints chip, memory and GPIO tables between these markers at
# boot, and the firmware prints its name and READY in a box.
TABLE_START = re.compile(r"^=+ .* Setup Start =+$")
TABLE_END = re.compile(r"^=+ .* Setup End =+$")
BOX_CHARS = "╔║╚"
# Opening the port often reboots the board, and commands sent while it boots
# are lost. So commands wait BOOT_START_S for the ROM's first line; if it
# comes, they wait for the last boot line, or BOOT_WAIT_S after the ROM line.
BOOT_START = "ESP-ROM:"
BOOT_DONE = "After Setup End"
BOOT_START_S = 1
BOOT_WAIT_S = 5


class Error(Exception):
    pass


def pick_port(candidates):
    if len(candidates) == 1:
        return candidates[0]
    if not candidates:
        raise Error(f"no {PORT_GLOB} port found; is the board plugged in? Or pass --port")
    raise Error(f"several ports found ({', '.join(candidates)}); pass --port")


class BannerFilter:
    """Tells boot banner lines apart from log lines, one line at a time."""

    def __init__(self):
        self.in_table = False

    def is_banner(self, line):
        if TABLE_START.match(line):
            self.in_table = True
            return True
        if self.in_table:
            self.in_table = not TABLE_END.match(line)
            return True
        return not line.strip() or line.lstrip().startswith(tuple(BOX_CHARS))


def run(ser, *, out, log, seconds=None, grep=None, no_banner=False, until=(),
        sends=(), clock=time.monotonic, now=datetime.datetime.now):
    """Read lines from `ser` until `seconds` pass, sending `sends` once the
    board is up. Every line goes to `log`; lines that pass the filters go to
    `out`. Returns the exit code: with `until` patterns, 0 once lines after
    the sends have matched each pattern in turn and 1 if time runs out first;
    else 1 if a command was never sent, or 0."""
    start = clock()
    pending = b""
    banner = BannerFilter() if no_banner else None
    sends = list(sends)
    waiting_for = list(until)
    reboot_at = None

    def stamp_and_log(text):
        stamped = f"{now():%H:%M:%S} {text}\n"
        log.write(stamped)
        return stamped

    def send_all():
        for cmd in sends:
            ser.write(cmd.encode() + b"\n")
            out.write(stamp_and_log(f"> {cmd}"))
        sends.clear()

    def take(raw):
        """Handles one line; True once it matches the last `until` pattern."""
        nonlocal reboot_at
        line = raw.decode("utf-8", "replace").rstrip("\r")
        stamped = stamp_and_log(line)
        if not (banner and banner.is_banner(line)) and (grep is None or re.search(grep, line)):
            out.write(stamped)
        if sends and BOOT_START in line:
            reboot_at = clock()
        elif sends and reboot_at is not None and BOOT_DONE in line:
            send_all()
        if waiting_for and not sends and re.search(waiting_for[0], line):
            waiting_for.pop(0)
            return not waiting_for
        return False

    while seconds is None or clock() - start < seconds:
        if sends and (clock() - start >= BOOT_START_S if reboot_at is None
                      else clock() - reboot_at >= BOOT_WAIT_S):
            send_all()
        pending += ser.read(4096)
        while b"\n" in pending:
            raw, pending = pending.split(b"\n", 1)
            if take(raw):
                return 0
    if pending and take(pending):
        return 0
    for cmd in sends:
        out.write(stamp_and_log(f"! not sent, time ran out before the board was up: {cmd}"))
    return 0 if not until and not sends else 1


def process_command(pid):
    """The command line of process `pid`, or None if it is not running."""
    result = subprocess.run(["ps", "-o", "command=", "-p", str(pid)], capture_output=True, text=True)
    return result.stdout.strip() or None


def port_holders(port):
    """'pid command' for each process that has `port` open."""
    result = subprocess.run(["lsof", "-t", port], capture_output=True, text=True)
    pids = sorted({int(p) for p in result.stdout.split()} - {os.getpid()})
    return [f"{pid} {process_command(pid) or '?'}" for pid in pids]


def take_pid_file(kill):
    """Write our pid to PID_FILE. If another serial_log is running, stop it
    when `kill` is set, else fail with its pid."""
    try:
        with open(PID_FILE) as f:
            old = int(f.read().strip())
    except (OSError, ValueError):
        old = None
    if old and old != os.getpid() and "serial_log" in (process_command(old) or ""):
        if not kill:
            raise Error(f"serial_log is already running (pid {old}); stop it, or pass --kill")
        os.kill(old, signal.SIGTERM)
        deadline = time.monotonic() + 3
        while process_command(old) and time.monotonic() < deadline:
            time.sleep(0.1)
        if process_command(old):
            os.kill(old, signal.SIGKILL)
            time.sleep(0.2)
    with open(PID_FILE, "w") as f:
        f.write(f"{os.getpid()}\n")


def drop_pid_file():
    try:
        with open(PID_FILE) as f:
            mine = int(f.read().strip()) == os.getpid()
        if mine:
            os.remove(PID_FILE)
    except (OSError, ValueError):
        pass


def open_port(port, reset):
    import serial  # only here, so the tests run without pyserial

    holders = port_holders(port)
    if holders:
        raise Error(f"{port} is in use by:\n  " + "\n  ".join(holders))
    ser = serial.Serial()
    ser.port, ser.baudrate, ser.timeout = port, 115200, 0.1
    ser.dtr = ser.rts = False  # so opening the port does not hold the board in reset
    try:
        ser.open()
    except serial.SerialException as e:
        raise Error(f"cannot open {port}: {e}") from None
    if reset:
        ser.dtr, ser.rts = False, True
        time.sleep(0.2)
        ser.rts = False
    return ser


def regex(text):
    try:
        return re.compile(text)
    except re.error as e:
        raise argparse.ArgumentTypeError(f"bad regex {text!r}: {e}") from None


def main():
    parser = argparse.ArgumentParser(
        description="Record the board's serial log with timestamps; reset it, filter lines, "
                    f"send commands. The full log is appended to {os.path.relpath(LOG_DIR, ROOT)}/serial-<date>.log.")
    parser.add_argument("--port", help=f"serial port (default: the only {PORT_GLOB})")
    parser.add_argument("--reset", action="store_true", help="reset the board after opening the port")
    parser.add_argument("--seconds", type=float, help="stop after N seconds (default: run until Ctrl-C)")
    parser.add_argument("--send", action="append", default=[], metavar="CMD",
                        help="send CMD plus newline once the board is up; repeatable")
    parser.add_argument("--grep", metavar="REGEX", type=regex, help="only print lines matching REGEX")
    parser.add_argument("--no-banner", action="store_true", help="hide the boot chip/memory tables and boxes")
    parser.add_argument("--until", action="append", default=[], metavar="REGEX", type=regex,
                        help="exit 0 once lines after any --send have matched each --until "
                             "REGEX in turn, or 1 if --seconds runs out first; repeatable")
    parser.add_argument("--kill", action="store_true", help="stop an already running serial_log first")
    args = parser.parse_args()

    os.makedirs(LOG_DIR, exist_ok=True)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    sys.stdout.reconfigure(line_buffering=True)
    ser = None
    try:
        take_pid_file(args.kill)
        port = args.port or pick_port(sorted(glob.glob(PORT_GLOB)))
        ser = open_port(port, args.reset)
        log_path = os.path.join(LOG_DIR, f"serial-{datetime.date.today():%Y-%m-%d}.log")
        with open(log_path, "a", buffering=1) as log:
            log.write(f"--- {datetime.datetime.now():%H:%M:%S} serial_log {port}"
                      f"{' --reset' if args.reset else ''} ---\n")
            try:
                return run(ser, out=sys.stdout, log=log, seconds=args.seconds, grep=args.grep,
                           no_banner=args.no_banner, until=args.until, sends=args.send)
            except KeyboardInterrupt:
                return 0 if not args.until else 1
    except Error as e:
        print(f"serial_log: {e}", file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        return 130
    except BrokenPipeError:  # piped into `head`, which has quit
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        return 0
    finally:
        if ser is not None:
            ser.close()
        drop_pid_file()


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Read the board's NVS partition and list its keys and values by namespace.
Run with PlatformIO's Python, which has esptool:
    ~/.platformio/penv/bin/python tools/nvs_dump.py --help
"""

import argparse
import glob
import os
import re
import struct
import subprocess
import sys
import tempfile

import serial_log

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRAMEWORK_PARTITIONS = os.path.expanduser(
    "~/.platformio/packages/framework-arduinoespressif32/tools/partitions")
DEFAULT_OFFSET, DEFAULT_SIZE = 0x9000, 0x5000

PAGE_SIZE = 4096
ENTRY_SIZE = 32
ENTRIES_PER_PAGE = 126
WRITTEN, EMPTY = 0b10, 0b11
PAGE_STATES = {0xFFFFFFFF: "empty", 0xFFFFFFFE: "active", 0xFFFFFFFC: "full", 0xFFFFFFF8: "freeing"}

INT_TYPES = {
    0x01: ("u8", "<B"), 0x11: ("i8", "<b"), 0x02: ("u16", "<H"), 0x12: ("i16", "<h"),
    0x04: ("u32", "<I"), 0x14: ("i32", "<i"), 0x08: ("u64", "<Q"), 0x18: ("i64", "<q"),
}
STR, BLOB_DATA, BLOB_INDEX, BLOB_OLD = 0x21, 0x42, 0x48, 0x41
PREVIEW_BYTES = 16
PREVIEW_CHARS = 64
# NimBLE store records begin with the peer's ble_addr_t: type, then 6 bytes
# little-endian.
NIMBLE_PREFIXES = ("peer_sec_", "our_sec_", "cccd_sec_", "csfc_sec_", "local_irk_")
# The firmware's owner table (docs/adr/0003): "owner_N" in usb-ble is slot
# N+1's computer, 7 bytes like the start of a NimBLE record.
OWNER_NAMESPACE, OWNER_KEY = "usb-ble", re.compile(r"owner_(\d+)$")
# Namespaces whose values may be secrets (Wi-Fi passwords): keys only.
HIDDEN_NAMESPACES = ("nvs.net80211",)


def page_entries(page):
    """(entry state, 32-byte entry) for each of a page's entry slots."""
    bitmap = int.from_bytes(page[32:64], "little")
    for i in range(ENTRIES_PER_PAGE):
        start = 64 + i * ENTRY_SIZE
        yield (bitmap >> (2 * i)) & 0b11, page[start:start + ENTRY_SIZE]


def written_items(image):
    """(ns index, type, chunk index, key, data) for each written item, where
    data is the 8-byte data field, or the payload for strings and blob chunks."""
    for p in range(len(image) // PAGE_SIZE):
        slots = list(page_entries(image[p * PAGE_SIZE:(p + 1) * PAGE_SIZE]))
        i = 0
        while i < len(slots):
            state, entry = slots[i]
            ns, type_, span, chunk = entry[:4]
            span = span if state == WRITTEN and 1 <= span <= len(slots) - i else 1
            if state == WRITTEN:
                key = entry[8:24].split(b"\0", 1)[0].decode("ascii", "replace")
                data = entry[24:32]
                if type_ in (STR, BLOB_DATA, BLOB_OLD):
                    size = struct.unpack_from("<H", data)[0]
                    data = b"".join(e for _, e in slots[i + 1:i + span])[:size]
                yield ns, type_, chunk, key, data
            i += span


def items(image):
    """{namespace: [(key, type, length, value)]}, value an int or bytes."""
    names, rows, chunks, indexes = {}, [], {}, []
    for ns, type_, chunk, key, data in written_items(image):
        if ns == 0:
            names[data[0]] = key
        elif type_ in INT_TYPES:
            name, fmt = INT_TYPES[type_]
            rows.append((ns, key, name, struct.calcsize(fmt), struct.unpack_from(fmt, data)[0]))
        elif type_ == STR:
            rows.append((ns, key, "str", len(data), data))
        elif type_ == BLOB_OLD:
            rows.append((ns, key, "blob", len(data), data))
        elif type_ == BLOB_DATA:
            chunks[(ns, key, chunk)] = data
        elif type_ == BLOB_INDEX:
            indexes.append((ns, key, data))
    # Pages are reused in a ring, so an index can come before its chunks.
    for ns, key, data in indexes:
        size, count, first = struct.unpack_from("<IBB", data)
        payload = b"".join(chunks.get((ns, key, first + c), b"") for c in range(count))
        rows.append((ns, key, "blob", size, payload[:size]))
    grouped = {}
    for ns, *row in rows:
        grouped.setdefault(names.get(ns, f"#{ns}"), []).append(tuple(row))
    return grouped


def preview(ns, key, type_, value):
    if ns in HIDDEN_NAMESPACES:
        return "(hidden)"
    if isinstance(value, int):
        return str(value)
    if type_ == "str":
        text = value.split(b"\0", 1)[0].decode("utf-8", "replace")
        more = " ..." if len(text) > PREVIEW_CHARS else ""
        return f'"{text[:PREVIEW_CHARS]}"{more}'
    owner = OWNER_KEY.match(key) if ns == OWNER_NAMESPACE else None
    if owner and len(value) == 7:
        return f"slot {int(owner.group(1)) + 1}: {value[6:0:-1].hex(':')} type {value[0]}"
    more = " ..." if len(value) > PREVIEW_BYTES else ""
    hex_ = value[:PREVIEW_BYTES].hex(" ") + more
    if key.startswith(NIMBLE_PREFIXES) and len(value) >= 7:
        return f"{value[6:0:-1].hex(':')} type {value[0]} | {hex_}"
    return hex_


def dump(image, ns_filter=None):
    """One line per key, grouped by namespace; `ns_filter` is a regex that
    picks namespaces."""
    lines = []
    for name, rows in sorted(items(image).items()):
        if ns_filter is not None and not ns_filter.search(name):
            continue
        rows.sort(key=lambda r: r[0])
        lines.append(f"[{name}]")
        kw = max(len(r[0]) for r in rows)
        tw = max(len(r[1]) for r in rows)
        lw = max(len(str(r[2])) for r in rows)
        for key, type_, length, value in rows:
            lines.append(f"  {key:<{kw}}  {type_:<{tw}}  {length:>{lw}}  {preview(name, key, type_, value)}")
    return "".join(line + "\n" for line in lines)


def page_summary(image):
    """One line per page: its state and how many entries are written, erased
    and empty."""
    lines = []
    for p in range(len(image) // PAGE_SIZE):
        page = image[p * PAGE_SIZE:(p + 1) * PAGE_SIZE]
        state = struct.unpack_from("<I", page)[0]
        states = [s for s, _ in page_entries(page)]
        written, empty = states.count(WRITTEN), states.count(EMPTY)
        erased = len(states) - written - empty
        lines.append(f"page {p}  {PAGE_STATES.get(state, f'0x{state:08x}'):<10}  written {written:3}"
                     f"  erased {erased:3}  empty {empty:3}")
    return "".join(line + "\n" for line in lines)


def nvs_partition(root, framework_dirs):
    """(offset, size, csv path) of the nvs partition, from the csv that
    platformio.ini names, looked up in `root` and then `framework_dirs`.
    Falls back to (DEFAULT_OFFSET, DEFAULT_SIZE, None)."""
    try:
        with open(os.path.join(root, "platformio.ini")) as f:
            m = re.search(r"^\s*board_build\.partitions\s*=\s*(\S+)", f.read(), re.M)
    except OSError:
        m = None
    for d in [root, *framework_dirs] if m else []:
        path = os.path.join(d, m.group(1))
        try:
            with open(path) as f:
                for line in f:
                    cols = [c.strip() for c in line.split("#", 1)[0].split(",")]
                    if len(cols) >= 5 and cols[1] == "data" and cols[2] == "nvs":
                        return int(cols[3], 0), int(cols[4], 0), path
        except (OSError, ValueError):  # missing, or sizes like "20K" we don't parse
            continue
    return DEFAULT_OFFSET, DEFAULT_SIZE, None


def read_flash(port, offset, size):
    """The flash bytes at offset..offset+size, read with esptool."""
    holders = serial_log.port_holders(port)
    if holders:
        raise serial_log.Error(f"{port} is in use by:\n  " + "\n  ".join(holders))
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "nvs.bin")
        cmd = [sys.executable, "-m", "esptool", "--port", port,
               "read_flash", hex(offset), hex(size), path]
        result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode != 0:
            raise serial_log.Error(f"esptool failed:\n{result.stdout}")
        with open(path, "rb") as f:
            return f.read()


def main():
    parser = argparse.ArgumentParser(
        description="List the keys and values in the board's NVS partition, by namespace. "
                    "Reads the partition with esptool, at the offset and size of the nvs row in "
                    "the partition csv that platformio.ini names (looked up in the project, then "
                    f"in {FRAMEWORK_PARTITIONS}); if none is found, at "
                    f"0x{DEFAULT_OFFSET:x} size 0x{DEFAULT_SIZE:x}. "
                    "Values in nvs.net80211 are hidden.")
    parser.add_argument("--port", help=f"serial port (default: the only {serial_log.PORT_GLOB})")
    parser.add_argument("--file", help="parse this already read partition image instead of the board")
    parser.add_argument("--save", metavar="FILE", help="also write the image read from the board to FILE")
    parser.add_argument("--ns", metavar="REGEX", type=serial_log.regex, help="only namespaces matching REGEX")
    parser.add_argument("--pages", action="store_true",
                        help="print each page's state and its written, erased and empty entry counts")
    args = parser.parse_args()

    try:
        if args.file:
            with open(args.file, "rb") as f:
                image = f.read()
        else:
            offset, size, source = nvs_partition(ROOT, [FRAMEWORK_PARTITIONS])
            port = args.port or serial_log.pick_port(sorted(glob.glob(serial_log.PORT_GLOB)))
            print(f"# {port} nvs at 0x{offset:x} size 0x{size:x} ({source or 'default'})")
            image = read_flash(port, offset, size)
            if args.save:
                with open(args.save, "wb") as f:
                    f.write(image)
        sys.stdout.write(page_summary(image) if args.pages else dump(image, ns_filter=args.ns))
        return 0
    except (serial_log.Error, OSError) as e:
        if isinstance(e, BrokenPipeError):  # piped into `head`, which has quit
            os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
            return 0
        print(f"nvs_dump: {e}", file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())

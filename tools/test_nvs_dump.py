"""Tests for tools/nvs_dump.py. Run with:
    ~/.platformio/penv/bin/python -m unittest tools/test_nvs_dump.py
"""

import os
import re
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nvs_dump  # noqa: E402

ACTIVE, FULL, EMPTY = 0xFFFFFFFE, 0xFFFFFFFC, 0xFFFFFFFF
WRITTEN, ERASED = 0b10, 0b00


class Page:
    """Builds one 4096-byte NVS page by the layout in the ticket: 32-byte
    header, 32-byte entry state bitmap, 126 entries of 32 bytes."""

    def __init__(self, state=ACTIVE):
        self.state = state
        self.entries = []  # (entry state, 32 bytes)

    def raw(self, ns, type_, key, data, span=1, chunk=0xFF, state=WRITTEN):
        entry = struct.pack("<BBBBI16s8s", ns, type_, span, chunk, 0, key.encode(), data)
        self.entries.append((state, entry))
        return self

    def namespace(self, name, index):
        return self.raw(0, 0x01, name, bytes([index]) + b"\xff" * 7)

    def u8(self, ns, key, value, state=WRITTEN):
        return self.raw(ns, 0x01, key, bytes([value]) + b"\xff" * 7, state=state)

    def int(self, ns, type_, key, fmt, value):
        packed = struct.pack(fmt, value)
        return self.raw(ns, type_, key, packed + b"\xff" * (8 - len(packed)))

    def _sized(self, ns, type_, key, payload, chunk=0xFF):
        body = payload + b"\xff" * (-len(payload) % 32)
        span = 1 + len(body) // 32
        head = struct.pack("<HHI", len(payload), 0xFFFF, 0)
        self.raw(ns, type_, key, head, span=span, chunk=chunk)
        for i in range(0, len(body), 32):
            self.entries.append((WRITTEN, body[i:i + 32]))
        return self

    def string(self, ns, key, text):
        return self._sized(ns, 0x21, key, text.encode() + b"\0")

    def blob(self, ns, key, payload):
        """A blob as IDF writes it: one data chunk (index 0) plus the index."""
        self._sized(ns, 0x42, key, payload, chunk=0)
        index = struct.pack("<IBBH", len(payload), 1, 0, 0xFFFF)
        return self.raw(ns, 0x48, key, index)

    def bytes(self):
        bitmap = 0
        for i, (state, _) in enumerate(self.entries):
            bitmap |= 0b11 << (2 * i)
            bitmap &= ~((0b11 & ~state) << (2 * i))
        bitmap |= ((1 << 256) - 1) & ~((1 << (2 * len(self.entries))) - 1)
        out = struct.pack("<I", self.state) + b"\xff" * 28
        out += bitmap.to_bytes(32, "little")
        for _, entry in self.entries:
            out += entry
        return out + b"\xff" * (4096 - len(out))


def image(*pages):
    return b"".join(p.bytes() for p in pages)


class DumpTest(unittest.TestCase):
    def test_u8_value_under_its_namespace(self):
        img = image(Page().namespace("ble_cfg", 1).u8(1, "slot", 2))
        self.assertEqual(nvs_dump.dump(img), "[ble_cfg]\n  slot  u8  1  2\n")

    def test_erased_entries_are_skipped(self):
        img = image(Page().namespace("ble_cfg", 1).u8(1, "slot", 0, state=ERASED).u8(1, "slot", 2))
        self.assertEqual(nvs_dump.dump(img), "[ble_cfg]\n  slot  u8  1  2\n")

    def test_signed_and_wide_integers(self):
        img = image(Page().namespace("n", 1)
                    .int(1, 0x12, "a", "<h", -300)
                    .int(1, 0x08, "b", "<Q", 2**40))
        self.assertEqual(nvs_dump.dump(img), "[n]\n  a  i16  2  -300\n  b  u64  8  1099511627776\n")

    def test_string_spanning_entries_then_a_value_after_it(self):
        text = "a string longer than one 32-byte entry"
        img = image(Page().namespace("n", 1).string(1, "name", text).u8(1, "z", 7))
        self.assertEqual(nvs_dump.dump(img),
                         f'[n]\n  name  str  39  "{text}"\n  z     u8    1  7\n')

    def test_blob_shows_hex_preview(self):
        img = image(Page().namespace("n", 1).blob(1, "k", bytes(range(40))))
        self.assertEqual(nvs_dump.dump(img),
                         "[n]\n  k  blob  40  00 01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f ...\n")

    def test_nimble_records_show_the_peer_address(self):
        record = bytes([1, 0xff, 0xee, 0xdd, 0xcc, 0xbb, 0xaa]) + bytes(5)
        img = image(Page().namespace("ble_bond_0", 1)
                    .blob(1, "peer_sec_1", record)
                    .blob(1, "other", record))
        self.assertEqual(nvs_dump.dump(img),
                         "[ble_bond_0]\n"
                         "  other       blob  12  01 ff ee dd cc bb aa 00 00 00 00 00\n"
                         "  peer_sec_1  blob  12  aa:bb:cc:dd:ee:ff type 1 | 01 ff ee dd cc bb aa 00 00 00 00 00\n")

    def test_owner_table_shows_slot_and_address(self):
        img = image(Page().namespace("usb-ble", 1)
                    .blob(1, "owner_0", bytes([0, 0x6f, 0xf8, 0xe6, 0xc1, 0x6d, 0x2c]))
                    .blob(1, "owner_2", bytes([1, 0x8e, 0xf2, 0x80, 0xcd, 0xb5, 0x14]))
                    .u8(1, "slot", 0))
        self.assertEqual(nvs_dump.dump(img),
                         "[usb-ble]\n"
                         "  owner_0  blob  7  slot 1: 2c:6d:c1:e6:f8:6f type 0\n"
                         "  owner_2  blob  7  slot 3: 14:b5:cd:80:f2:8e type 1\n"
                         "  slot     u8    1  0\n")

    def test_wifi_values_are_hidden(self):
        img = image(Page().namespace("nvs.net80211", 1).string(1, "sta.pswd", "secret"))
        self.assertEqual(nvs_dump.dump(img), "[nvs.net80211]\n  sta.pswd  str  7  (hidden)\n")

    def test_namespaces_sorted_and_filtered(self):
        img = image(Page().namespace("ble_cfg", 1).namespace("ble_bond_0", 2).namespace("misc", 3)
                    .u8(1, "slot", 1).u8(2, "b", 2).u8(3, "m", 3))
        self.assertEqual(nvs_dump.dump(img),
                         "[ble_bond_0]\n  b  u8  1  2\n[ble_cfg]\n  slot  u8  1  1\n[misc]\n  m  u8  1  3\n")
        self.assertEqual(nvs_dump.dump(img, ns_filter=re.compile("^ble_")),
                         "[ble_bond_0]\n  b  u8  1  2\n[ble_cfg]\n  slot  u8  1  1\n")

    def test_blob_index_on_a_page_before_its_chunks(self):
        chunks = Page(FULL).namespace("n", 1).blob(1, "k", b"\x01\x02\x03")
        index = chunks.entries.pop()
        first = Page()
        first.entries.append(index)
        self.assertEqual(nvs_dump.dump(image(first, chunks)), "[n]\n  k  blob  3  01 02 03\n")

    def test_namespace_defined_on_another_page(self):
        img = image(Page(FULL).namespace("n", 1), Page().u8(1, "k", 5))
        self.assertEqual(nvs_dump.dump(img), "[n]\n  k  u8  1  5\n")


class PagesTest(unittest.TestCase):
    def test_state_and_entry_counts_per_page(self):
        full = Page(FULL).namespace("n", 1).u8(1, "a", 1, state=ERASED).string(1, "s", "x" * 40)
        img = image(full, Page().u8(1, "a", 2), Page(EMPTY), Page(0xFFFFFFF8), Page(0x12345678))
        self.assertEqual(nvs_dump.page_summary(img),
                         "page 0  full        written   4  erased   1  empty 121\n"
                         "page 1  active      written   1  erased   0  empty 125\n"
                         "page 2  empty       written   0  erased   0  empty 126\n"
                         "page 3  freeing     written   0  erased   0  empty 126\n"
                         "page 4  0x12345678  written   0  erased   0  empty 126\n")


class PartitionTest(unittest.TestCase):
    CSV = ("# Name, Type, SubType, Offset, Size, Flags\n"
           "nvs,      data, nvs,     0x9000,  0x6000,\n"
           "app0,     app,  ota_0,   0x10000, 0x300000,\n")

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self.tmp.name, "proj")
        self.framework = os.path.join(self.tmp.name, "framework")
        os.makedirs(self.root)
        os.makedirs(self.framework)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, path, text):
        with open(path, "w") as f:
            f.write(text)

    def find(self):
        return nvs_dump.nvs_partition(self.root, [self.framework])

    def test_csv_named_in_platformio_ini_from_the_framework(self):
        self.write(os.path.join(self.root, "platformio.ini"),
                   "[env:x]\nboard_build.partitions = huge_app.csv\n")
        self.write(os.path.join(self.framework, "huge_app.csv"), self.CSV)
        self.assertEqual(self.find(), (0x9000, 0x6000, os.path.join(self.framework, "huge_app.csv")))

    def test_csv_in_the_project_wins(self):
        self.write(os.path.join(self.root, "platformio.ini"), "board_build.partitions = p.csv\n")
        self.write(os.path.join(self.root, "p.csv"), self.CSV.replace("0x9000", "0xa000"))
        self.write(os.path.join(self.framework, "p.csv"), self.CSV)
        self.assertEqual(self.find()[:2], (0xA000, 0x6000))

    def test_defaults_when_the_csv_size_is_not_a_plain_number(self):
        self.write(os.path.join(self.root, "platformio.ini"), "board_build.partitions = p.csv\n")
        self.write(os.path.join(self.root, "p.csv"), "nvs, data, nvs, , 20K,\n")
        self.assertEqual(self.find(), (0x9000, 0x5000, None))

    def test_defaults_when_nothing_is_found(self):
        self.assertEqual(self.find(), (0x9000, 0x5000, None))
        self.write(os.path.join(self.root, "platformio.ini"), "board_build.partitions = gone.csv\n")
        self.assertEqual(self.find(), (0x9000, 0x5000, None))


if __name__ == "__main__":
    unittest.main()

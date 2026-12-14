"""Tests for tools/check_links.py. Run with:
    python3 -m unittest tools/test_check_links.py
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_links  # noqa: E402

FILES = {"src/Bridge.cpp", "docs/adr/0003.md", "Readme.md", "docs/research/board-led.md"}


def broken(text, path="docs/research/board-led.md"):
    return check_links.broken_links(path, text, lambda p: p in FILES or p in {"docs", "src"})


class BrokenLinksTest(unittest.TestCase):
    def test_relative_links_resolve_from_the_file_dir(self):
        self.assertEqual(broken("[ok](../../src/Bridge.cpp) and [gone](../../src/NVSUtils.cpp)\n"),
                         [(1, "../../src/NVSUtils.cpp")])

    def test_reports_the_line_of_each_broken_link(self):
        self.assertEqual(broken("intro\n\nsee [a](missing.md)\n"), [(3, "missing.md")])

    def test_fragments_and_titles_are_ignored(self):
        self.assertEqual(broken('[a](../adr/0003.md#context) [b](../adr/0003.md "ADR")\n'), [])

    def test_external_and_anchor_only_links_are_skipped(self):
        self.assertEqual(broken("[w](https://x.y/z) [m](mailto:a@b) [s](#section)\n"), [])

    def test_directory_links_count_as_existing(self):
        self.assertEqual(broken("[src](../../src)\n"), [])

    def test_images_are_checked(self):
        self.assertEqual(broken("![pic](img/board.png)\n"), [(1, "img/board.png")])

    def test_links_in_code_are_skipped(self):
        text = "`[x](nope.md)`\n```\n[y](nope.md)\n```\n[z](nope.md)\n"
        self.assertEqual(broken(text), [(5, "nope.md")])

    def test_absolute_paths_are_skipped(self):
        self.assertEqual(broken("[sdk](/tmp/esp32-platformio/sdkconfig)\n"), [])

    def test_ignored_targets_are_skipped(self):
        text = "[lib](../../.pio/libdeps/hid_host.c) [gone](../../src/gone.cpp)\n"
        found = check_links.broken_links("docs/research/x.md", text, lambda p: False,
                                         ignored=lambda p: p.startswith(".pio/"))
        self.assertEqual(found, [(1, "../../src/gone.cpp")])

    def test_angle_bracket_targets(self):
        self.assertEqual(broken("[a](<../adr/0003.md>) [b](<no such.md>)\n"), [(1, "no such.md")])


if __name__ == "__main__":
    unittest.main()

"""Host tests for the partition and image rules in tools/pack.py."""
import csv
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pack  # noqa: E402

KINDS = {"app": 0, "data": 1}
SUBS = {"ota": 0, "nvs": 2, "coredump": 3, "test": 0x20, "ota_0": 0x10, "ota_1": 0x11}


def table():
    rows = []
    for r in csv.reader(line for line in (ROOT / "partitions.csv").read_text().splitlines() if line[:1] != "#"):
        name, kind, sub, offset, size = (c.strip() for c in r)
        rows.append((name, KINDS[kind], SUBS[sub] if sub in SUBS else int(sub, 0), int(offset, 0), int(size, 0)))
    return rows


def change(rows, target, **kw):
    fields = ("name", "kind", "sub", "offset", "size")
    return [tuple(kw.get(f, v) for f, v in zip(fields, r)) if r[0] == target else r for r in rows]


class Table(unittest.TestCase):
    def test_project_table_passes(self):
        self.assertEqual(pack.check_table(table()), [])

    def test_each_rule_catches_its_break(self):
        t = table()
        for broken, text in (
            (change(t, "tiles", sub=0x82), "0x82"),
            (change(t, "wadafs", sub=0x83), "0x82"),
            (change(t, "tiles", name="spiffs"), "named spiffs"),
            (change(t, "chooser", sub=0), "exactly Meshtastic"),
            (change(t, "chooser", sub=0x10), "exactly Meshtastic"),
            (change(change(change(t, "Meshtastic", name="x"), "WadaMesh", name="Meshtastic"), "x", name="WadaMesh"),
             "exactly Meshtastic"),
            (t + [("factory", 0, 0, 0xC30000, 0x10000)], "exactly Meshtastic"),
            (change(t, "WadaMesh", size=0x480000), "larger"),
            (change(t, "nvs", offset=0xC10000), "overlaps"),
            (change(t, "wadanvs", name="nvs2"), "settings"),
            (change(change(change(t, "nvs", name="x"), "wadanvs", name="nvs"), "x", name="wadanvs"), "settings"),
            ([r for r in t if r[0] != "wadanvs"], "settings"),
            (sorted(t, key=lambda r: r[0] != "wadanvs"), "settings"),   # same offsets, listed first
            (change(t, "coredump", size=0x20000), "16 MB"),
        ):
            self.assertTrue(any(text in e for e in pack.check_table(broken)), text)


class Image(unittest.TestCase):
    GOOD = bytes([0xE9, 6, 2, 0x4F]) + bytes(8) + struct.pack("<H", 9) + bytes(10)

    def test_rules(self):
        self.assertEqual(pack.check_image("x", self.GOOD, 100), [])
        self.assertTrue(pack.check_image("x", self.GOOD, 10))
        self.assertTrue(pack.check_image("x", self.GOOD + str(Path.home()).encode() + b"/a.c", 200))
        for at, value in ((0, 0), (2, 0), (3, 0x2F), (12, 5)):
            bad = bytearray(self.GOOD)
            bad[at] = value
            self.assertTrue(pack.check_image("x", bytes(bad), 100), at)


if __name__ == "__main__":
    unittest.main()

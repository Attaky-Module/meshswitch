"""Host tests for components/boot_state. zlib is the independent CRC reference."""
import ctypes
import itertools
import struct
import unittest
import zlib

from clib import load

UNDEFINED = 0xFFFFFFFF


LIB = load("boot_state")
LIB.boot_state_marker_valid.restype = ctypes.c_bool
LIB.boot_state_wants_chooser.restype = ctypes.c_bool
LIB.boot_state_wants_chooser.argtypes = [ctypes.c_bool, ctypes.c_uint32]


def record(seq, state=UNDEFINED, crc=None):
    crc = zlib.crc32(struct.pack("<I", seq), 0xFFFFFFFF) if crc is None else crc
    return struct.pack("<I20sII", seq, b"\xff" * 20, state, crc)


def slot(a, b):
    return LIB.boot_state_selected_slot(a + b)


ERASED = b"\xff" * 32


class Marker(unittest.TestCase):
    def setUp(self):
        buf = ctypes.create_string_buffer(16)
        LIB.boot_state_marker_build(buf)
        self.raw = buf.raw

    def test_layout_is_frozen(self):
        body = b"MESHSWCH\x01\x00\x00\x00"
        self.assertEqual(self.raw, body + struct.pack("<I", zlib.crc32(body)))
        self.assertTrue(LIB.boot_state_marker_valid(self.raw))

    def test_any_damage_is_rejected(self):
        for bit in range(128):
            bad = bytearray(self.raw)
            bad[bit // 8] ^= 1 << (bit % 8)
            self.assertFalse(LIB.boot_state_marker_valid(bytes(bad)), bit)
        for n in range(16):   # power lost part way through the write
            self.assertFalse(LIB.boot_state_marker_valid(self.raw[:n] + b"\xff" * (16 - n)), n)
        self.assertFalse(LIB.boot_state_marker_valid(b"\x00" * 16))


class Chooser(unittest.TestCase):
    def test_every_reset_reason(self):
        for reason in range(0x20):
            self.assertTrue(LIB.boot_state_wants_chooser(False, reason))
            self.assertEqual(LIB.boot_state_wants_chooser(True, reason), reason == 1, reason)


class Otadata(unittest.TestCase):
    def test_known_record(self):
        # The first record of the boot_app0.bin shipped with both firmwares.
        self.assertEqual(record(1)[-4:], bytes.fromhex("9a984347"))
        self.assertEqual(slot(record(1), ERASED), 0)

    def test_newest_valid_record_wins(self):
        for a, b in itertools.product(range(1, 9), repeat=2):
            self.assertEqual(slot(record(a), record(b)), (max(a, b) - 1) % 2, (a, b))

    def test_nothing_valid(self):
        self.assertEqual(slot(ERASED, ERASED), -1)
        self.assertEqual(slot(b"\x00" * 32, b"\x00" * 32), -1)
        self.assertEqual(slot(record(5, crc=0), record(6, crc=0)), -1)

    def test_falls_back_to_the_other_record(self):
        for bad in (record(6, crc=0), record(6, state=3), record(6, state=4), ERASED):
            self.assertEqual(slot(record(5), bad), 0)
            self.assertEqual(slot(bad, record(5)), 0)

    def test_bootable_states(self):
        for state in (0, 1, 2, UNDEFINED):
            self.assertEqual(slot(record(2, state=state), ERASED), 1)


if __name__ == "__main__":
    unittest.main()

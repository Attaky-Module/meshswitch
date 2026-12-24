"""Cuts the power at every flash operation of the chooser and checks what the next boot finds."""
import ctypes as C
import struct
import unittest
import zlib

from clib import load

BOOT, CORE = load("boot_state"), load("chooser_core")
BOOT.boot_state_marker_valid.restype = C.c_bool
BOOT.boot_state_wants_chooser.restype = C.c_bool
BOOT.boot_state_wants_chooser.argtypes = [C.c_bool, C.c_uint32]
CORE.flow_commit.restype = C.c_bool
POWER_ON, SOFTWARE = 0x01, 0x0C
OLD, ERASED = b"old firmware data", b"\xff"

BOOL_FN, INT_FN, VOID_FN = C.CFUNCTYPE(C.c_bool), C.CFUNCTYPE(C.c_int), C.CFUNCTYPE(None)
SLOT_BOOL_FN, SLOT_FN = C.CFUNCTYPE(C.c_bool, C.c_int), C.CFUNCTYPE(None, C.c_int)


class Ops(C.Structure):
    _fields_ = [("marker_present", BOOL_FN), ("last_slot", INT_FN), ("wipe", VOID_FN),
                ("image_ok", SLOT_BOOL_FN), ("select", SLOT_FN), ("write_marker", VOID_FN)]


class Flow(C.Structure):
    _fields_ = [("installed", C.c_bool), ("last", C.c_int)]


def record(seq):
    return struct.pack("<I20sII", seq, ERASED * 20, 0xFFFFFFFF, zlib.crc32(struct.pack("<I", seq), 0xFFFFFFFF))


class Flash:
    """Flash contents plus a fuse: writes after "budget" operations are lost, as in a power cut."""

    def __init__(self, marker=ERASED * 16, ota=(record(1), ERASED * 32)):
        self.marker, self.ota = marker, list(ota)
        self.data = {"nvs": OLD, "spiffs": OLD, "wadafs": OLD}
        self.good = [True, True]
        self.budget = None
        self.count = 0
        self.wiped = 0

    def step(self, action):
        self.count += 1
        if self.budget is None or self.count <= self.budget:
            action()

    def wipe(self):
        self.wiped += 1
        for name in self.data:
            self.step(lambda n=name: self.data.__setitem__(n, ERASED))

    def slot(self):
        return BOOT.boot_state_selected_slot(b"".join(self.ota))

    def select(self, slot):
        # esp_ota_set_boot_partition: erase, then write, the record that is not in use.
        seqs = [struct.unpack("<I", r[:4])[0] if BOOT.boot_state_selected_slot(r + ERASED * 32) >= 0 else 0
                for r in self.ota]
        seq = max(seqs) + 1
        while (seq - 1) % 2 != slot:
            seq += 1
        target = 1 - seqs.index(max(seqs)) if any(seqs) else 0
        new = record(seq)
        self.step(lambda: self.ota.__setitem__(target, ERASED * 32))
        self.step(lambda: self.ota.__setitem__(target, new[:20] + ERASED * 12))
        self.step(lambda: self.ota.__setitem__(target, new))

    def write_marker(self):
        buf = C.create_string_buffer(16)
        BOOT.boot_state_marker_build(buf)
        self.step(lambda: setattr(self, "marker", ERASED * 16))
        self.step(lambda: setattr(self, "marker", buf.raw[:9] + ERASED * 7))
        self.step(lambda: setattr(self, "marker", buf.raw))

    def installed(self):
        return BOOT.boot_state_marker_valid(self.marker)

    def bootloader_starts(self, reason):
        return "chooser" if BOOT.boot_state_wants_chooser(self.installed(), reason) else self.slot()

    def chooser(self, want, budget=None):
        """One run of the chooser. "want" None accepts the last firmware."""
        self.budget, self.count = budget, 0
        ops = Ops(BOOL_FN(self.installed), INT_FN(self.slot), VOID_FN(self.wipe),
                  SLOT_BOOL_FN(lambda s: self.good[s]), SLOT_FN(self.select), VOID_FN(self.write_marker))
        flow = Flow()
        CORE.flow_begin(C.byref(flow), C.byref(ops))
        ok = CORE.flow_commit(C.byref(flow), C.byref(ops), flow.last if want is None else want)
        self.budget = None
        return ok


class Install(unittest.TestCase):
    def test_power_cut_at_every_step(self):
        clean = Flash()
        clean.chooser(1)
        self.assertGreaterEqual(clean.count, 9)
        for cut in range(clean.count):
            for reason in (POWER_ON, SOFTWARE):
                f = Flash()
                f.chooser(1, budget=cut)
                self.assertEqual(f.bootloader_starts(reason), "chooser", (cut, reason))
                self.assertTrue(f.chooser(0))
                self.assertEqual(f.bootloader_starts(SOFTWARE), 0)
                self.assertNotIn(OLD, f.data.values())

    def test_old_otadata_is_not_a_last_choice(self):
        for old in ((record(1), ERASED * 32), (record(1), record(2)), (ERASED * 32, ERASED * 32)):
            for want in (0, 1):
                f = Flash(ota=old)
                self.assertTrue(f.chooser(want))
                self.assertEqual(f.bootloader_starts(SOFTWARE), want)

    def test_damaged_choice_installs_nothing(self):
        f = Flash()
        f.good = [False, False]
        self.assertFalse(f.chooser(0))
        self.assertFalse(f.chooser(1))
        self.assertEqual(f.bootloader_starts(SOFTWARE), "chooser")


class Installed(unittest.TestCase):
    def setUp(self):
        self.f = Flash()
        self.f.chooser(0)
        self.f.data = {"nvs": b"n", "spiffs": b"mesh", "wadafs": b"wada"}
        self.kept = dict(self.f.data)
        self.f.wiped = 0

    def test_switching_never_touches_data(self):
        for want in (1, 0, 0, 1, 1, 0):
            self.assertTrue(self.f.chooser(want))
            self.assertEqual(self.f.bootloader_starts(SOFTWARE), want)
        self.assertEqual((self.f.data, self.f.wiped), (self.kept, 0))

    def test_same_choice_writes_nothing_but_still_checks_the_image(self):
        self.assertTrue(self.f.chooser(0))
        self.assertEqual(self.f.count, 0)
        self.f.good[0] = False
        self.assertFalse(self.f.chooser(None))

    def test_power_cut_while_switching_keeps_the_old_choice(self):
        for cut in range(3):
            self.f.chooser(1, budget=cut)
            self.assertEqual((self.f.slot(), self.f.data, self.f.wiped), (0, self.kept, 0), cut)
        self.f.chooser(1)
        self.assertEqual(self.f.slot(), 1)

    def test_lost_otadata_asks_again_without_wiping(self):
        self.f.ota = [ERASED * 32, b"\0" * 32]
        self.assertEqual(self.f.slot(), -1)
        self.assertTrue(self.f.chooser(1))
        self.assertEqual((self.f.slot(), self.f.data, self.f.wiped), (1, self.kept, 0))


if __name__ == "__main__":
    unittest.main()

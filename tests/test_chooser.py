"""Host tests for the chooser behaviour and its screens."""
import ctypes as C
import unittest
from pathlib import Path

from PIL import Image

from clib import load

LIB = load("chooser_core")
WAIT, COUNTDOWN, STOPPED, STARTING = range(4)
UP, DOWN, SELECT = range(3)
GOLDEN = Path(__file__).parent / "golden"
CARD_CENTRE = ((160, 76), (160, 152))


class Chooser(C.Structure):
    _fields_ = [("phase", C.c_int), ("cursor", C.c_int), ("last", C.c_int), ("bad", C.c_bool * 2),
                ("touched", C.c_int), ("left_ms", C.c_uint32), ("idle_ms", C.c_uint32)]


class View(C.Structure):
    _fields_ = [("title", C.c_uint8), ("footer", C.c_uint8 * 2), ("cursor", C.c_int8), ("last", C.c_int8),
                ("only", C.c_int8), ("bad", C.c_bool * 2), ("bar", C.c_int16)]


LIB.chooser_dimmed.restype = C.c_bool


class Device:
    def __init__(self, last):
        self.c = Chooser()
        LIB.chooser_init(C.byref(self.c), last)

    def __getattr__(self, name):
        return getattr(self.c, name)

    def key(self, *keys):
        for k in keys:
            LIB.chooser_key(C.byref(self.c), k)
        return self

    def down(self, x, y):
        LIB.chooser_touch_down(C.byref(self.c), x, y)
        return self

    def up(self, x, y):
        LIB.chooser_touch_up(C.byref(self.c), x, y)
        return self

    def wait(self, ms, step=20):
        for _ in range(ms // step):
            LIB.chooser_tick(C.byref(self.c), step)
        return self

    def fail(self):
        LIB.chooser_start_failed(C.byref(self.c))
        return self

    def dimmed(self):
        return LIB.chooser_dimmed(C.byref(self.c))

    def screen(self):
        view, fb = View(), (C.c_uint16 * (320 * 240))()
        LIB.chooser_view(C.byref(self.c), C.byref(view))
        LIB.ui_draw(fb, C.byref(view))
        return fb


class Behaviour(unittest.TestCase):
    def test_countdown_starts_the_last_firmware(self):
        for last in (0, 1):
            d = Device(last).wait(4980)
            self.assertEqual((d.phase, d.cursor), (COUNTDOWN, last))
            self.assertEqual((d.wait(20).phase, d.cursor), (STARTING, last))

    def test_first_boot_waits_forever_and_dims(self):
        d = Device(-1).wait(59980)
        self.assertEqual((d.phase, d.cursor, d.dimmed()), (WAIT, 0, False))
        self.assertTrue(d.wait(20).dimmed())
        self.assertEqual(d.wait(24 * 3600 * 1000, 1000).phase, WAIT)
        self.assertFalse(d.key(DOWN).dimmed())
        self.assertEqual((d.phase, d.cursor), (WAIT, 1))
        self.assertEqual(d.key(SELECT).phase, STARTING)

    def test_up_and_down_stop_the_timer(self):
        for last in (0, 1):
            for key, cursor in ((UP, 0), (DOWN, 1)):
                d = Device(last).wait(4000).key(key)
                self.assertEqual((d.phase, d.cursor), (STOPPED, cursor))
                self.assertEqual(d.wait(59980).phase, STOPPED)
                self.assertFalse(d.dimmed())
                self.assertEqual((d.wait(20).phase, d.cursor), (STARTING, cursor))

    def test_input_restarts_the_idle_minute(self):
        d = Device(0).key(DOWN).wait(50000).key(UP).wait(59980)
        self.assertEqual((d.phase, d.cursor), (STOPPED, 0))

    def test_select_starts_at_once(self):
        self.assertEqual(Device(1).key(SELECT).cursor, 1)
        self.assertEqual(Device(1).key(SELECT).phase, STARTING)
        d = Device(1).key(UP, SELECT)
        self.assertEqual((d.phase, d.cursor), (STARTING, 0))

    def test_tap(self):
        for last in (-1, 0, 1):
            for card, at in enumerate(CARD_CENTRE):
                d = Device(last).down(*at)
                self.assertNotEqual(d.phase, STARTING)
                self.assertEqual((d.up(*at).phase, d.cursor), (STARTING, card))

    def test_finger_on_a_card_stops_the_timer(self):
        d = Device(0).wait(4900).down(*CARD_CENTRE[1]).wait(1000)
        self.assertEqual((d.phase, d.cursor), (STOPPED, 1))
        self.assertEqual(d.up(*CARD_CENTRE[0]).phase, STOPPED)   # slid off: not a tap
        self.assertEqual(d.up(*CARD_CENTRE[1]).phase, STOPPED)   # and nothing is left pending

    def test_touch_outside_the_cards_does_nothing(self):
        for at in ((160, 20), (160, 115), (160, 220), (2, 76), (315, 76)):
            d = Device(0).down(*at).up(*at)
            self.assertEqual((d.phase, d.cursor), (COUNTDOWN, 0), at)

    def test_input_is_ignored_once_starting(self):
        d = Device(0).key(SELECT, DOWN, SELECT).down(*CARD_CENTRE[1]).up(*CARD_CENTRE[1]).wait(100000)
        self.assertEqual((d.phase, d.cursor), (STARTING, 0))

    def test_damaged_firmware(self):
        for bad in (0, 1):
            d = Device(bad).wait(5000).fail()
            self.assertEqual((d.phase, d.cursor), (WAIT, 1 - bad))
            self.assertEqual(d.wait(3600 * 1000, 1000).phase, WAIT)   # never picks the other network itself
            d.key(UP, DOWN)
            self.assertEqual(d.cursor, 1 - bad)
            d.down(*CARD_CENTRE[bad]).up(*CARD_CENTRE[bad])
            self.assertEqual((d.phase, d.cursor), (WAIT, 1 - bad))
            self.assertEqual(d.key(SELECT).phase, STARTING)

    def test_both_damaged(self):
        d = Device(0).wait(5000).fail().key(SELECT).fail().key(UP, DOWN, SELECT)
        d.down(*CARD_CENTRE[0]).up(*CARD_CENTRE[0]).wait(3600 * 1000, 1000)
        self.assertEqual((d.phase, list(d.bad)), (WAIT, [True, True]))


def rgb(fb):
    return [((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31) for v in fb]


class Screens(unittest.TestCase):
    """The approved mockups are the reference. RGB565 alone accounts for 8 levels per channel."""

    def check(self, name, device):
        want = Image.open(GOLDEN / f"{name}.png").convert("RGB")
        self.assertEqual(want.size, (320, 240))
        got = Image.new("RGB", want.size)
        got.putdata(rgb(device.screen()))
        for y in range(240):
            for x in range(320):
                a, b = got.getpixel((x, y)), want.getpixel((x, y))
                limit = 90 if 230 <= y <= 236 else 18   # the bar's rounded ends are simplified
                if max(abs(p - q) for p, q in zip(a, b)) > limit:
                    self.fail(f"{name}: pixel {x},{y} is {a}, approved {b}")

    def test_first_boot(self):
        self.check("1-first-boot", Device(-1))

    def test_countdown(self):
        self.check("2-countdown", Device(1).wait(2000))

    def test_timer_stopped(self):
        self.check("3-timer-stopped", Device(1).key(UP))

    def test_damaged(self):
        self.check("4-damaged", Device(1).wait(5000).fail())

    def test_starting(self):
        self.check("5-starting", Device(1).wait(5000))

    def test_every_state_draws_inside_the_buffer(self):
        guard = 4096
        for last in (-1, 0, 1):
            for ms in range(0, 5001, 100):
                view, fb = View(), (C.c_uint16 * (320 * 240 + 2 * guard))(*[0xBEEF] * (320 * 240 + 2 * guard))
                d = Device(last).wait(ms)
                LIB.chooser_view(C.byref(d.c), C.byref(view))
                LIB.ui_draw(C.byref(fb, 2 * guard), C.byref(view))
                self.assertEqual(set(fb[:guard]) | set(fb[-guard:]), {0xBEEF})
                self.assertNotIn(0xBEEF, fb[guard:-guard])


if __name__ == "__main__":
    unittest.main()

"""Host tests for key and touch sampling."""
import ctypes as C
import unittest

from clib import load

LIB = load("chooser_core")
UNKNOWN, UP, DOWN = range(3)
NONE, PRESSED, RELEASED = range(3)


class State(C.Structure):
    _fields_ = [("key_previous", C.c_uint8), ("key_stable", C.c_uint8), ("key_stuck", C.c_uint8),
                ("key_errors", C.c_int), ("touch_known", C.c_bool), ("touch_down", C.c_bool),
                ("touch_stuck", C.c_bool), ("touch_errors", C.c_int), ("x", C.c_int), ("y", C.c_int)]


LIB.input_keys.restype = C.c_uint8
LIB.input_released.restype = C.c_bool


class Input:
    def __init__(self, settled=True):
        self.s = State()
        LIB.input_init(C.byref(self.s))
        if settled:
            self.keys(0, 0)
            self.touch(UP)

    def keys(self, *raw):
        return [LIB.input_keys(C.byref(self.s), r) for r in raw]

    def touch(self, sample, x=-1, y=-1):
        return LIB.input_touch(C.byref(self.s), sample, x, y)

    def released(self):
        return LIB.input_released(C.byref(self.s))


class Keys(unittest.TestCase):
    def test_one_press_per_push(self):
        self.assertEqual(Input().keys(4, 4, 4, 4, 0, 0, 4, 4), [0, 4, 0, 0, 0, 0, 0, 4])

    def test_a_single_sample_is_noise(self):
        self.assertEqual(set(Input().keys(4, 0, 4, 0, 0)), {0})
        i = Input()
        i.keys(4, 4)
        self.assertEqual(set(i.keys(0, 4, 0, 4, 4)), {0})   # no second press while held

    def test_failed_reads_change_nothing(self):
        i = Input()
        i.keys(4, 4)
        self.assertEqual(set(i.keys(*[-1] * 9, 4, 4)), {0})
        self.assertFalse(i.released())

    def test_held_key_blocks_the_restart_for_as_long_as_it_takes(self):
        i = Input()
        i.keys(*[4] * 1000)
        self.assertFalse(i.released())
        i.keys(0)
        self.assertFalse(i.released())
        i.keys(0)
        self.assertTrue(i.released())

    def test_key_down_since_power_on(self):
        i = Input(settled=False)
        self.assertEqual(set(i.keys(*[4] * 50)), {0})
        self.assertTrue(i.released())                     # a jammed key cannot lock the device
        self.assertEqual(i.keys(4 | 16, 4 | 16), [0, 16])  # the others still work
        self.assertFalse(i.released())
        i.keys(4, 4)
        self.assertTrue(i.released())
        i.keys(0, 0)
        self.assertEqual(i.keys(4, 4), [0, 4])            # normal again once it was let go
        self.assertFalse(i.released())

    def test_dead_expander_does_not_block(self):
        i = Input(settled=False)
        i.keys(*[-1] * 20)
        self.assertTrue(i.released())
        i = Input()
        i.keys(4, 4, *[-1] * 11)
        self.assertTrue(i.released())


class Touch(unittest.TestCase):
    def test_tap(self):
        i = Input()
        self.assertEqual(i.touch(DOWN, 50, 60), PRESSED)
        self.assertFalse(i.released())
        self.assertEqual(i.touch(DOWN, 51, 61), NONE)
        self.assertEqual(i.touch(UP), RELEASED)
        self.assertEqual((i.s.x, i.s.y, i.released()), (51, 61, True))

    def test_failed_read_is_not_a_release(self):
        i = Input()
        i.touch(DOWN, 50, 60)
        for _ in range(5):
            self.assertEqual([i.touch(UNKNOWN) for _ in range(9)], [NONE] * 9)
            self.assertEqual(i.touch(DOWN, 50, 60), NONE)
        self.assertFalse(i.released())

    def test_lost_finger_is_released_nowhere(self):
        i = Input()
        i.touch(DOWN, 50, 60)
        self.assertEqual([i.touch(UNKNOWN) for _ in range(11)], [NONE] * 9 + [RELEASED, NONE])
        self.assertEqual((i.s.x, i.s.y), (-1, -1))
        self.assertEqual(LIB.ui_card_at(-1, -1), -1)

    def test_release_position_is_used(self):
        i = Input()
        i.touch(DOWN, 160, 76)
        self.assertEqual(i.touch(UP, 160, 220), RELEASED)
        self.assertEqual((i.s.x, i.s.y), (160, 220))

    def test_finger_down_since_power_on_is_ignored(self):
        i = Input(settled=False)
        i.keys(0, 0)
        for _ in range(30):
            i.touch(UNKNOWN)   # the controller is still starting
        self.assertEqual([i.touch(DOWN, 50, 60) for _ in range(20)], [NONE] * 20)
        self.assertTrue(i.released())
        self.assertEqual(i.touch(UP), NONE)
        self.assertEqual(i.touch(DOWN, 50, 60), PRESSED)


if __name__ == "__main__":
    unittest.main()

// SPDX-License-Identifier: Apache-2.0
#include "input.h"

#include <string.h>

void input_init(input_t *in)
{
    memset(in, 0, sizeof *in);
    in->key_previous = in->key_stable = in->key_stuck = INPUT_KEYS_ALL;
}

uint8_t input_keys(input_t *in, int raw)
{
    if (raw < 0) {
        if (++in->key_errors < INPUT_LOST_AFTER) {
            return 0;
        }
        raw = 0;
    } else {
        in->key_errors = 0;
    }
    // A change counts when two samples in a row agree.
    const uint8_t now = (uint8_t)raw & INPUT_KEYS_ALL;
    const uint8_t stable = (uint8_t)((now & in->key_previous) | (in->key_stable & (now | in->key_previous)));
    const uint8_t pressed = (uint8_t)(stable & ~in->key_stable);
    in->key_previous = now;
    in->key_stable = stable;
    in->key_stuck &= stable;
    return pressed;
}

touch_event_t input_touch(input_t *in, touch_sample_t sample, int x, int y)
{
    if (sample == TOUCH_UNKNOWN) {
        // One failed read must not look like a lifted finger.
        if (!in->touch_down || ++in->touch_errors < INPUT_LOST_AFTER) {
            return TOUCH_NONE;
        }
        sample = TOUCH_UP;
        in->x = in->y = -1;
        x = -1;
    } else if (!in->touch_known) {
        in->touch_known = true;
        in->touch_stuck = sample == TOUCH_DOWN;
    }
    in->touch_errors = 0;
    if (x >= 0) {
        in->x = x;
        in->y = y;
    }
    const bool down = sample == TOUCH_DOWN, changed = down != in->touch_down;
    in->touch_down = down;
    if (in->touch_stuck) {
        in->touch_stuck = down;
        return TOUCH_NONE;
    }
    return !changed ? TOUCH_NONE : down ? TOUCH_PRESSED : TOUCH_RELEASED;
}

bool input_released(const input_t *in)
{
    return ((in->key_previous | in->key_stable) & ~in->key_stuck) == 0 && (!in->touch_down || in->touch_stuck);
}

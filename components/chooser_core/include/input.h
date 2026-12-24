// SPDX-License-Identifier: Apache-2.0
// Turns raw key and touch samples into presses. No hardware access.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define INPUT_KEYS_ALL   0x7Fu
#define INPUT_LOST_AFTER 10   // failed reads in a row before a held key or finger counts as gone

typedef enum { TOUCH_UNKNOWN, TOUCH_UP, TOUCH_DOWN } touch_sample_t;
typedef enum { TOUCH_NONE, TOUCH_PRESSED, TOUCH_RELEASED } touch_event_t;

typedef struct {
    uint8_t key_previous, key_stable;
    uint8_t key_stuck;      // down since power-on: ignored, and never waited for
    int     key_errors;
    bool    touch_known, touch_down, touch_stuck;
    int     touch_errors;
    int     x, y;           // last position; -1, -1 after a lost finger
} input_t;

void input_init(input_t *in);

// "raw" holds the pressed keys, or is negative when the read failed. Returns the new presses.
uint8_t input_keys(input_t *in, int raw);

// "x" and "y" are read for TOUCH_DOWN, and for TOUCH_UP when they are not negative.
touch_event_t input_touch(input_t *in, touch_sample_t sample, int x, int y);

// True once every key and finger that went down since power-on is up again.
bool input_released(const input_t *in);

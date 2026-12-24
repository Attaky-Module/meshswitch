// SPDX-License-Identifier: Apache-2.0
// Chooser behaviour: cursor, countdown, damaged firmware. No hardware access.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ui.h"

#define CHOOSER_COUNTDOWN_MS 5000
#define CHOOSER_IDLE_MS      60000

typedef enum { CHOOSER_KEY_UP, CHOOSER_KEY_DOWN, CHOOSER_KEY_SELECT } chooser_key_t;

typedef enum {
    CHOOSER_WAIT,       // no usable last choice: waits for the user, however long it takes
    CHOOSER_COUNTDOWN,
    CHOOSER_STOPPED,    // timer cancelled: starts the cursor's firmware after a minute without input
    CHOOSER_STARTING,
} chooser_phase_t;

typedef struct {
    chooser_phase_t phase;
    int      cursor;
    int      last;       // -1 when unknown
    bool     bad[2];
    int      touched;    // card under the finger, -1 when none
    uint32_t left_ms;
    uint32_t idle_ms;
} chooser_t;

void chooser_init(chooser_t *c, int last);
void chooser_key(chooser_t *c, chooser_key_t key);
void chooser_touch_down(chooser_t *c, int x, int y);
void chooser_touch_up(chooser_t *c, int x, int y);
void chooser_tick(chooser_t *c, uint32_t ms);

// Call when the firmware under the cursor turned out to be damaged.
void chooser_start_failed(chooser_t *c);

// The screen is dimmed while nobody has touched the device for a minute.
bool chooser_dimmed(const chooser_t *c);
void chooser_view(const chooser_t *c, ui_view_t *v);

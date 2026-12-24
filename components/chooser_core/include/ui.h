// SPDX-License-Identifier: Apache-2.0
// Draws the chooser into a 320 x 240 RGB565 buffer. No hardware access.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ui_assets.h"

#define UI_W 320
#define UI_H 240
#define UI_BAR_WIDTH 303

// Zero every byte before filling one in, so that two views can be compared with memcmp.
typedef struct {
    uint8_t title;       // UI_TEXT_*
    uint8_t footer[2];
    int8_t  cursor;      // selected card
    int8_t  last;        // card tagged "Last used", -1 for none
    int8_t  only;        // every other card is faded, -1 for none
    bool    bad[2];
    int16_t bar;         // remaining width of the progress bar, -1 for none
} ui_view_t;

int  ui_card_at(int x, int y);   // 0, 1 or -1
void ui_draw(uint16_t *fb, const ui_view_t *v);

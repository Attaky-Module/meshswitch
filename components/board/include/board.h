// SPDX-License-Identifier: Apache-2.0
// Screen, keys and touch of the LoRa Pager. A part that does not answer is left out; the rest works.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "input.h"

#define BOARD_KEY_DOWN   (1u << 0)
#define BOARD_KEY_SELECT (1u << 2)
#define BOARD_KEY_UP     (1u << 4)

// Keeps the motor, the LoRa radio and the SD card off. Call first.
void board_init(void);

// Needs about 130 ms. The backlight stays off until board_backlight().
bool board_display_init(void);
void board_display_write(const uint16_t *fb, int y0, int y1);   // rows y0 .. y1 - 1
void board_backlight(int percent);

// Samples for input_keys() and input_touch().
int            board_keys(void);
touch_sample_t board_touch(int *x, int *y);

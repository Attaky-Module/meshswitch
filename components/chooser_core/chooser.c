// SPDX-License-Identifier: Apache-2.0
#include "chooser.h"

#include <string.h>

void chooser_init(chooser_t *c, int last)
{
    memset(c, 0, sizeof *c);
    c->last = last;
    c->touched = -1;
    c->phase = CHOOSER_WAIT;
    if (last >= 0) {
        c->cursor = last;
        c->phase = CHOOSER_COUNTDOWN;
        c->left_ms = CHOOSER_COUNTDOWN_MS;
    }
}

static void stop_timer(chooser_t *c)
{
    c->idle_ms = 0;
    if (c->phase == CHOOSER_COUNTDOWN) {
        c->phase = CHOOSER_STOPPED;
    }
}

static void start(chooser_t *c)
{
    if (!c->bad[c->cursor]) {
        c->phase = CHOOSER_STARTING;
    }
}

void chooser_key(chooser_t *c, chooser_key_t key)
{
    if (c->phase == CHOOSER_STARTING) {
        return;
    }
    stop_timer(c);
    if (key == CHOOSER_KEY_SELECT) {
        start(c);
        return;
    }
    const int to = key == CHOOSER_KEY_UP ? 0 : 1;
    if (!c->bad[to]) {
        c->cursor = to;
    }
}

void chooser_touch_down(chooser_t *c, int x, int y)
{
    const int card = ui_card_at(x, y);
    if (c->phase == CHOOSER_STARTING) {
        return;
    }
    c->idle_ms = 0;
    c->touched = -1;
    if (card >= 0 && !c->bad[card]) {
        stop_timer(c);
        c->touched = card;
        c->cursor = card;
    }
}

void chooser_touch_up(chooser_t *c, int x, int y)
{
    const int card = c->touched;
    c->touched = -1;
    // Sliding off the card before letting go cancels the tap.
    if (c->phase != CHOOSER_STARTING && card >= 0 && ui_card_at(x, y) == card) {
        c->cursor = card;
        start(c);
    }
}

void chooser_tick(chooser_t *c, uint32_t ms)
{
    if (c->phase == CHOOSER_STARTING) {
        return;
    }
    if (c->phase == CHOOSER_COUNTDOWN) {
        c->left_ms = ms < c->left_ms ? c->left_ms - ms : 0;
        if (c->left_ms == 0) {
            start(c);
        }
        return;
    }
    if (c->idle_ms < CHOOSER_IDLE_MS) {
        c->idle_ms += ms;
    }
    if (c->phase == CHOOSER_STOPPED && c->idle_ms >= CHOOSER_IDLE_MS) {
        start(c);
    }
}

void chooser_start_failed(chooser_t *c)
{
    c->bad[c->cursor] = true;
    // Never falls through to the other network by itself.
    c->phase = CHOOSER_WAIT;
    c->idle_ms = 0;
    c->touched = -1;
    if (!c->bad[!c->cursor]) {
        c->cursor = !c->cursor;
    }
}

bool chooser_dimmed(const chooser_t *c)
{
    return c->phase == CHOOSER_WAIT && c->idle_ms >= CHOOSER_IDLE_MS;
}

void chooser_view(const chooser_t *c, ui_view_t *v)
{
    memset(v, 0, sizeof *v);
    v->title = UI_TEXT_CHOOSE;
    v->cursor = (int8_t)c->cursor;
    v->last = (int8_t)c->last;
    v->only = -1;
    v->bar = -1;
    v->bad[0] = c->bad[0];
    v->bad[1] = c->bad[1];

    if (c->phase == CHOOSER_STARTING) {
        v->title = c->cursor == 0 ? UI_TEXT_STARTING_0 : UI_TEXT_STARTING_1;
        v->only = (int8_t)c->cursor;
        v->last = -1;
        v->footer[0] = v->footer[1] = UI_TEXT_NONE;
    } else if (c->bad[0] || c->bad[1]) {
        v->footer[0] = c->bad[0] && c->bad[1] ? UI_TEXT_BOTH_BAD : c->bad[0] ? UI_TEXT_BAD_0 : UI_TEXT_BAD_1;
        v->footer[1] = UI_TEXT_REFLASH;
    } else if (c->phase == CHOOSER_COUNTDOWN) {
        const int seconds = (int)((c->left_ms + 999) / 1000);
        v->footer[0] = (uint8_t)((c->cursor == 0 ? UI_TEXT_COUNT_0_1 : UI_TEXT_COUNT_1_1) + seconds - 1);
        v->footer[1] = UI_TEXT_STOP_TIMER;
        v->bar = (int16_t)((c->left_ms * UI_BAR_WIDTH + CHOOSER_COUNTDOWN_MS / 2) / CHOOSER_COUNTDOWN_MS);
    } else {
        v->footer[0] = UI_TEXT_KEYS;
        v->footer[1] = c->phase == CHOOSER_STOPPED ? UI_TEXT_OR_TAP : UI_TEXT_EVERY_POWER_ON;
    }
}

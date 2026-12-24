// SPDX-License-Identifier: Apache-2.0
#include "ui.h"

#define CARD_X    8
#define CARD_Y    42
#define CARD_W    304
#define CARD_H    70
#define CARD_STEP 76
#define BAR_X     8
#define BAR_Y     231

typedef struct {
    uint8_t r, g, b;
} rgb_t;

static const rgb_t BG = {0x11, 0x11, 0x11}, CARD = {0x1B, 0x1B, 0x1D}, CARD_ON = {0x2A, 0x2A, 0x2D};
static const rgb_t TEXT = {0xF2, 0xF2, 0xF2}, DIM = {0xA0, 0xA0, 0xA0}, LINE = {0x3A, 0x3A, 0x3D};
static const rgb_t RED = {0xFF, 0x6B, 0x6F};

static uint8_t mix(uint8_t from, uint8_t to, int part, int whole)
{
    return (uint8_t)((from * (whole - part) + to * part + whole / 2) / whole);
}

static uint16_t blend(rgb_t from, rgb_t to, int part, int whole)
{
    const unsigned r = mix(from.r, to.r, part, whole);
    const unsigned g = mix(from.g, to.g, part, whole);
    const unsigned b = mix(from.b, to.b, part, whole);
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}

static void text(uint16_t *fb, int id, int dy, rgb_t bg, rgb_t color)
{
    const ui_text_t *t = &UI_TEXTS[id];
    const uint8_t *a = UI_TEXT_DATA + t->data;
    for (int i = 0; i < t->w * t->h; i++) {
        const int alpha = i & 1 ? a[i / 2] >> 4 : a[i / 2] & 15;
        if (alpha != 0) {
            fb[(t->y + dy + i / t->w) * UI_W + t->x + i % t->w] = blend(bg, color, alpha, 15);
        }
    }
}

// The card is stored as its four corners plus one row and one column that get repeated.
static void card(uint16_t *fb, int y0, bool on)
{
    const int c = UI_CARD_CORNER, w = CARD_W + 2 * UI_CARD_MARGIN, h = CARD_H + 2 * UI_CARD_MARGIN;
    for (int y = 0; y < h; y++) {
        const int sy = y < c ? y : y >= h - c ? y - h + 2 * c + 1 : c;
        for (int x = 0; x < w; x++) {
            const int sx = x < c ? x : x >= w - c ? x - w + 2 * c + 1 : c;
            fb[(y0 - UI_CARD_MARGIN + y) * UI_W + CARD_X - UI_CARD_MARGIN + x] =
                UI_CARD[on][sy * UI_CARD_SLICE + sx];
        }
    }
}

static void icon(uint16_t *fb, int slot, int dy, bool faded, bool on)
{
    const uint16_t *p = UI_ICONS[slot][faded][on];
    for (int y = 0; y < UI_ICON_SIZE; y++) {
        for (int x = 0; x < UI_ICON_SIZE; x++) {
            fb[(UI_ICON_Y + dy + y) * UI_W + UI_ICON_X + x] = *p++;
        }
    }
}

static void bar(uint16_t *fb, int width, rgb_t color)
{
    for (int y = 0; y < 5; y++) {
        const int inset = y == 0 || y >= 3;
        for (int x = inset; x < width - inset; x++) {
            fb[(BAR_Y + y) * UI_W + BAR_X + x] = blend(BG, color, y == 4 ? 1 : 4, 4);
        }
    }
}

int ui_card_at(int x, int y)
{
    if (x < CARD_X || x >= CARD_X + CARD_W) {
        return -1;
    }
    for (int i = 0; i < 2; i++) {
        const int top = CARD_Y + i * CARD_STEP;
        if (y >= top && y < top + CARD_H) {
            return i;
        }
    }
    return -1;
}

void ui_draw(uint16_t *fb, const ui_view_t *v)
{
    for (int i = 0; i < UI_W * UI_H; i++) {
        fb[i] = blend(BG, BG, 0, 1);
    }
    text(fb, v->title, 0, BG, TEXT);
    text(fb, UI_TEXT_BRAND, 0, BG, DIM);

    for (int i = 0; i < 2; i++) {
        const bool on = i == v->cursor, faded = v->bad[i] || (v->only >= 0 && v->only != i);
        const int dy = i * CARD_STEP;
        const rgb_t bg = on ? CARD_ON : CARD;
        card(fb, CARD_Y + dy, on);
        icon(fb, i, dy, faded, on);
        text(fb, UI_TEXT_NAME_0 + i, 0, bg, faded ? DIM : TEXT);
        if (v->bad[i]) {
            text(fb, UI_TEXT_DAMAGED, dy, bg, RED);
        } else {
            text(fb, UI_TEXT_NETWORK_0 + i, 0, bg, DIM);
        }
        if (i == v->last) {
            text(fb, UI_TEXT_LAST_USED, dy, bg, DIM);
        }
    }
    if (v->footer[0] != UI_TEXT_NONE) {
        text(fb, v->footer[0], 0, BG, TEXT);
        text(fb, v->footer[1], 0, BG, DIM);
    }
    if (v->bar >= 0) {
        bar(fb, UI_BAR_WIDTH, LINE);
        bar(fb, v->bar, TEXT);
    }
}

// SPDX-License-Identifier: Apache-2.0
#include "boot_state.h"

#define STATE_INVALID 3u
#define STATE_ABORTED 4u

static const uint8_t MAGIC[12] = {'M', 'E', 'S', 'H', 'S', 'W', 'C', 'H', 1, 0, 0, 0};

static uint32_t crc_step(uint32_t reg, const uint8_t *p, uint32_t len)
{
    while (len--) {
        reg ^= *p++;
        for (int i = 0; i < 8; i++) {
            reg = (reg >> 1) ^ (0xEDB88320u & (0u - (reg & 1u)));
        }
    }
    return reg;
}

static void put_le32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

void boot_state_marker_build(uint8_t out[BOOT_STATE_MARKER_SIZE])
{
    for (unsigned i = 0; i < sizeof MAGIC; i++) {
        out[i] = MAGIC[i];
    }
    put_le32(out + 12, ~crc_step(0xFFFFFFFFu, MAGIC, sizeof MAGIC));
}

bool boot_state_marker_valid(const uint8_t raw[BOOT_STATE_MARKER_SIZE])
{
    uint8_t want[BOOT_STATE_MARKER_SIZE];
    boot_state_marker_build(want);
    uint8_t diff = 0;
    for (int i = 0; i < BOOT_STATE_MARKER_SIZE; i++) {
        diff |= (uint8_t)(raw[i] ^ want[i]);
    }
    return diff == 0;
}

bool boot_state_wants_chooser(bool marker_valid, uint32_t reset_reason)
{
    return !marker_valid || reset_reason == BOOT_STATE_RESET_POWER_ON;
}

static bool record_valid(const boot_state_ota_t *r)
{
    if (r->seq == 0xFFFFFFFFu || r->state == STATE_INVALID || r->state == STATE_ABORTED) {
        return false;
    }
    uint8_t seq[4];
    put_le32(seq, r->seq);
    // ESP-IDF calls esp_rom_crc32_le(UINT32_MAX, ...), which starts the register at 0.
    return r->crc == ~crc_step(0, seq, sizeof seq);
}

int boot_state_selected_slot(const boot_state_ota_t rec[2])
{
    const bool a = record_valid(&rec[0]);
    const bool b = record_valid(&rec[1]);
    if (!a && !b) {
        return -1;
    }
    const uint32_t seq = (a && b) ? (rec[0].seq >= rec[1].seq ? rec[0].seq : rec[1].seq)
                                  : (a ? rec[0].seq : rec[1].seq);
    return (int)((seq - 1u) % 2u);
}

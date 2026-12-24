// SPDX-License-Identifier: Apache-2.0
// Boot decisions shared by the bootloader, the chooser and the host tests. No ESP-IDF types.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BOOT_STATE_MARKER_OFFSET 0x9000   // partition "chsel"
#define BOOT_STATE_MARKER_SIZE   16
#define BOOT_STATE_RESET_POWER_ON 0x01    // ROM reset reason of a real power-on

// One 32-byte otadata record, as ESP-IDF stores it at the start of each sector.
typedef struct {
    uint32_t seq;
    uint8_t  label[20];
    uint32_t state;
    uint32_t crc;
} boot_state_ota_t;

void boot_state_marker_build(uint8_t out[BOOT_STATE_MARKER_SIZE]);
bool boot_state_marker_valid(const uint8_t raw[BOOT_STATE_MARKER_SIZE]);

// True when the bootloader must start the chooser instead of the selected firmware.
bool boot_state_wants_chooser(bool marker_valid, uint32_t reset_reason);

// Slot (0 or 1) named by otadata, or -1 when neither record is valid.
int boot_state_selected_slot(const boot_state_ota_t rec[2]);

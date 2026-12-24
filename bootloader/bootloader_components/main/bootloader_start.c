// SPDX-FileCopyrightText: 2015-2019 Espressif Systems (Shanghai) PTE LTD
// SPDX-License-Identifier: Apache-2.0
// ESP-IDF v4.4.7 bootloader_start.c with one added decision: when to start the chooser.
#include "sdkconfig.h"
#include "boot_state.h"
#include "bootloader_common.h"
#include "bootloader_config.h"
#include "bootloader_flash_priv.h"
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

static const char *TAG = "boot";

static bool marker_valid(void)
{
    uint32_t raw[BOOT_STATE_MARKER_SIZE / 4];
    if (bootloader_flash_read(BOOT_STATE_MARKER_OFFSET, raw, sizeof raw, false) != ESP_OK) {
        ESP_LOGE(TAG, "marker read failed");
        bootloader_reset();
    }
    return boot_state_marker_valid((const uint8_t *)raw);
}

void __attribute__((noreturn)) call_start_cpu0(void)
{
    if (bootloader_init() != ESP_OK) {
        bootloader_reset();
    }

    // Decided before the deep sleep shortcut: no firmware may run until the chooser has finished
    // the first install.
    const bool chooser = boot_state_wants_chooser(marker_valid(), (uint32_t)esp_rom_get_reset_reason(0));

#ifdef CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP
    if (!chooser) {
        bootloader_utility_load_boot_image_from_deep_sleep();
    }
#endif

    bootloader_state_t bs = {0};
    if (!bootloader_utility_load_partition_table(&bs)) {
        ESP_LOGE(TAG, "load partition table error!");
        bootloader_reset();
    }

    // A chooser that fails to load resets the chip. That reset is not a power-on, so an
    // initialized device then starts its selected firmware.
    const int index = chooser ? TEST_APP_INDEX : bootloader_utility_get_selected_boot_partition(&bs);
    if (index == INVALID_INDEX) {
        bootloader_reset();
    }
    bootloader_utility_load_boot_image(&bs, index);
}

struct _reent *__getreent(void)
{
    return _GLOBAL_REENT;
}

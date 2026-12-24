// SPDX-License-Identifier: Apache-2.0
// Resets itself in every way a firmware can and records which boots went through the chooser.
#include <stdio.h>
#include <stdlib.h>

#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

// Reset reason expected at the start of each stage; stage 0 is the restart done by the chooser.
static const uint8_t EXPECTED[] = {ESP_RST_SW,      ESP_RST_SW,       ESP_RST_PANIC,
                                   ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_DEEPSLEEP};
#define STAGES (sizeof EXPECTED)

static void next_reset(uint32_t stage)
{
    switch (stage) {
    case 0:
        esp_restart();
    case 1:
        abort();
    case 2:
        portDISABLE_INTERRUPTS();
        while (true) {
        }
    case 3:
        while (true) {   // starves the idle task
        }
    default:
        esp_deep_sleep(3 * 1000 * 1000);
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    const esp_partition_t *self = esp_ota_get_running_partition();
    const uint8_t reason = esp_reset_reason();

    nvs_handle_t h;
    uint32_t chooser = 0, install = 0, wrong = 0;
    if (nvs_open("boot_test", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, "chooser", &chooser);
        nvs_get_u32(h, "install", &install);
        nvs_get_u32(h, "wrong", &wrong);
        nvs_close(h);
    }

    // Keyed by slot so that each one keeps its own record.
    ESP_ERROR_CHECK(nvs_open(self->label, NVS_READWRITE, &h));
    uint32_t stage = 0, first_chooser = chooser, boots = 0;
    uint8_t seen[STAGES] = {0};
    size_t len = sizeof seen;
    nvs_get_u32(h, "stage", &stage);
    nvs_get_u32(h, "first", &first_chooser);
    nvs_get_u32(h, "boots", &boots);
    nvs_get_blob(h, "seen", seen, &len);
    boots++;
    ESP_ERROR_CHECK(nvs_set_u32(h, "boots", boots));

    if (stage < STAGES) {
        seen[stage] = reason;
        ESP_ERROR_CHECK(nvs_set_blob(h, "seen", seen, sizeof seen));
        ESP_ERROR_CHECK(nvs_set_u32(h, "first", first_chooser));
        ESP_ERROR_CHECK(nvs_set_u32(h, "stage", stage + 1));
        if (stage + 1 == STAGES) {
            ESP_ERROR_CHECK(nvs_set_u32(h, "after", chooser));
        }
        ESP_ERROR_CHECK(nvs_commit(h));
        printf("PROBE %s stage=%u reason=%u chooser=%u\n", self->label, (unsigned)stage, reason, (unsigned)chooser);
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(300));
        if (stage + 1 < STAGES) {
            nvs_close(h);
            next_reset(stage);
        }
    }
    uint32_t after = 0;
    nvs_get_u32(h, "after", &after);
    ESP_ERROR_CHECK(nvs_commit(h));
    nvs_close(h);

    // "wrong" counts chooser runs after a reset that was not a power-on. A power-on seen here
    // means the chooser was skipped.
    bool pass = after == first_chooser && install == 3 && wrong == 0 && reason != ESP_RST_POWERON;
    for (size_t i = 0; i < STAGES; i++) {
        pass = pass && seen[i] == EXPECTED[i];
    }
    while (true) {
        printf("RESULT %s %s seen=%u,%u,%u,%u,%u,%u chooser=%u..%u now=%u install=%u wrong=%u boots=%u reset=%u\n",
               pass ? "PASS" : "FAIL", self->label, seen[0], seen[1], seen[2], seen[3], seen[4], seen[5],
               (unsigned)first_chooser, (unsigned)after, (unsigned)chooser, (unsigned)install, (unsigned)wrong, (unsigned)boots, reason);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

// SPDX-License-Identifier: Apache-2.0
// Asks which firmware to start, makes it the selected one and restarts into it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "boot_state.h"
#include "chooser.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "flow.h"
#include "input.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#define POLL_MS    20
#define HEAD_BYTES 0x2000   // enough to make an old filesystem unreadable

static const char *const NAMES[2] = {"Meshtastic", "WadaMesh"};

static const esp_partition_t *data_part(const char *label)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
    if (p == NULL) {
        printf("CHOOSER fatal: no partition %s\n", label);
        abort();
    }
    return p;
}

static const esp_partition_t *slot_part(int slot)
{
    const esp_partition_t *p = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_MIN + slot, NULL);
    if (p == NULL) {
        printf("CHOOSER fatal: no app slot %d\n", slot);
        abort();
    }
    return p;
}

static bool marker_present(void)
{
    uint8_t raw[BOOT_STATE_MARKER_SIZE];
    ESP_ERROR_CHECK(esp_partition_read(data_part("chsel"), 0, raw, sizeof raw));
    return boot_state_marker_valid(raw);
}

static void marker_write(void)
{
    const esp_partition_t *p = data_part("chsel");
    uint8_t raw[BOOT_STATE_MARKER_SIZE];
    boot_state_marker_build(raw);
    ESP_ERROR_CHECK(esp_partition_erase_range(p, 0, p->size));
    ESP_ERROR_CHECK(esp_partition_write(p, 0, raw, sizeof raw));
}

static int last_slot(void)
{
    const esp_partition_t *p = data_part("otadata");
    boot_state_ota_t rec[2];
    ESP_ERROR_CHECK(esp_partition_read(p, 0, &rec[0], sizeof rec[0]));
    ESP_ERROR_CHECK(esp_partition_read(p, 0x1000, &rec[1], sizeof rec[1]));
    return boot_state_selected_slot(rec);
}

static bool image_ok(int slot)
{
    const esp_partition_t *p = slot_part(slot);
    const esp_partition_pos_t pos = {.offset = p->address, .size = p->size};
    esp_image_metadata_t meta;
    return esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &meta) == ESP_OK;
}

static void select_slot(int slot)
{
    ESP_ERROR_CHECK(esp_ota_set_boot_partition(slot_part(slot)));
}

// Internal flash only. The SD card is not touched.
static void wipe_old_data(void)
{
    static const char *const SETTINGS[] = {"nvs", "wadanvs"};   // Meshtastic, WadaMesh
    for (int i = 0; i < 2; i++) {
        const esp_partition_t *p = data_part(SETTINGS[i]);
        ESP_ERROR_CHECK(esp_partition_erase_range(p, 0, p->size));
    }
    ESP_ERROR_CHECK(esp_partition_erase_range(data_part("spiffs"), 0, HEAD_BYTES));
    ESP_ERROR_CHECK(esp_partition_erase_range(data_part("wadafs"), 0, HEAD_BYTES));
}

#if CONFIG_CHOOSER_BOOT_TEST
#define RUNS_MAGIC 0x4D535254u

RTC_NOINIT_ATTR static uint32_t s_runs_magic;
RTC_NOINIT_ATTR static uint32_t s_runs;
static uint32_t s_install_run;   // 0 once installed

// Run 1 restarts after the wipe, run 2 crashes between the otadata and marker writes.
static void count_install_run(void)
{
    if (s_runs_magic != RUNS_MAGIC || esp_rom_get_reset_reason(0) == BOOT_STATE_RESET_POWER_ON) {
        s_runs_magic = RUNS_MAGIC;
        s_runs = 0;
    }
    s_install_run = ++s_runs;
}

static void record_run(void)
{
    const bool wrong = s_install_run == 0 && esp_rom_get_reset_reason(0) != BOOT_STATE_RESET_POWER_ON;
    ESP_ERROR_CHECK(nvs_flash_init());
    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open("boot_test", NVS_READWRITE, &h));
    uint32_t total = 0, wrong_total = 0;
    nvs_get_u32(h, "chooser", &total);
    ESP_ERROR_CHECK(nvs_set_u32(h, "chooser", total + 1));
    if (wrong) {
        nvs_get_u32(h, "wrong", &wrong_total);
        ESP_ERROR_CHECK(nvs_set_u32(h, "wrong", wrong_total + 1));
    }
    if (s_install_run != 0) {
        ESP_ERROR_CHECK(nvs_set_u32(h, "install", s_install_run));
    }
    ESP_ERROR_CHECK(nvs_commit(h));
    nvs_close(h);
    ESP_ERROR_CHECK(nvs_flash_deinit());
}

static void test_wipe(void)
{
    count_install_run();
    wipe_old_data();
    if (s_install_run == 1) {
        esp_restart();
    }
}

static void test_write_marker(void)
{
    if (s_install_run == 2) {
        abort();
    }
    record_run();
    marker_write();
}
#endif

static const flow_ops_t OPS = {
    .marker_present = marker_present,
    .last_slot = last_slot,
    .image_ok = image_ok,
    .select = select_slot,
#if CONFIG_CHOOSER_BOOT_TEST
    .wipe = test_wipe,
    .write_marker = test_write_marker,
#else
    .wipe = wipe_old_data,
    .write_marker = marker_write,
#endif
};

static uint16_t s_fb[UI_W * UI_H];

// Draws the current state and sends only the rows that changed.
static void show(const chooser_t *c)
{
    static ui_view_t shown;
    static uint32_t row_crc[UI_H];
    static int brightness;

    ui_view_t view;
    chooser_view(c, &view);
    if (memcmp(&view, &shown, sizeof view) != 0) {
        shown = view;
        ui_draw(s_fb, &view);
        for (int y = 0; y < UI_H;) {
            int end = y;
            while (end < UI_H) {
                const uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)&s_fb[end * UI_W], UI_W * 2);
                if (crc == row_crc[end]) {
                    break;
                }
                row_crc[end++] = crc;
            }
            board_display_write(s_fb, y, end);
            y = end + 1;
        }
    }
    const int want = chooser_dimmed(c) ? 10 : 100;
    if (want != brightness) {
        brightness = want;
        board_backlight(want);
    }
}

static input_t s_input;

static void read_input(chooser_t *c)
{
    const uint8_t pressed = input_keys(&s_input, board_keys());
    if (pressed & BOARD_KEY_UP) {
        chooser_key(c, CHOOSER_KEY_UP);
    }
    if (pressed & BOARD_KEY_DOWN) {
        chooser_key(c, CHOOSER_KEY_DOWN);
    }
    if (pressed & BOARD_KEY_SELECT) {
        chooser_key(c, CHOOSER_KEY_SELECT);
    }

    int x, y;
    const touch_sample_t sample = board_touch(&x, &y);
    const touch_event_t event = input_touch(&s_input, sample, x, y);
    if (event == TOUCH_PRESSED) {
        chooser_touch_down(c, s_input.x, s_input.y);
    } else if (event == TOUCH_RELEASED) {
        chooser_touch_up(c, s_input.x, s_input.y);
    }
}

#if CONFIG_CHOOSER_SERIAL_KEYS
static void read_serial(chooser_t *c)
{
    const int ch = getchar();
    if (ch == 'u' || ch == 'd' || ch == 's') {
        chooser_key(c, ch == 'u' ? CHOOSER_KEY_UP : ch == 'd' ? CHOOSER_KEY_DOWN : CHOOSER_KEY_SELECT);
    } else if (ch == '0' || ch == '1') {
        const int y = ch == '0' ? 76 : 152;
        chooser_touch_down(c, 160, y);
        chooser_touch_up(c, 160, y);
    }
}
#endif

static void log_phase(const chooser_t *c)
{
    static const char *const PHASES[] = {"waiting", "countdown", "stopped", "starting"};
    static int phase = -1, cursor = -1;
    if ((int)c->phase != phase || c->cursor != cursor) {
        phase = (int)c->phase;
        cursor = c->cursor;
        printf("CHOOSER %s cursor=%s last=%d\n", PHASES[phase], NAMES[cursor], c->last);
    }
}

void app_main(void)
{
    board_init();   // first: the motor may be running until this returns
    const bool display = board_display_init();
    printf("CHOOSER start reset=0x%02x display=%d\n", (unsigned)esp_rom_get_reset_reason(0), display);

    flow_t flow;
    flow_begin(&flow, &OPS);
    printf("CHOOSER installed=%d\n", flow.installed);

    chooser_t c;
    chooser_init(&c, flow.last);
#if CONFIG_CHOOSER_BOOT_TEST
    if (!flow.installed) {
        chooser_key(&c, CHOOSER_KEY_SELECT);   // unattended: the first install takes slot 0
    }
#endif

    input_init(&s_input);
    show(&c);
    int64_t before = esp_timer_get_time();
    while (true) {
        read_input(&c);
#if CONFIG_CHOOSER_SERIAL_KEYS
        read_serial(&c);
#endif
        const int64_t now = esp_timer_get_time();
        chooser_tick(&c, (uint32_t)((now - before) / 1000));
        before += (now - before) / 1000 * 1000;
        log_phase(&c);
        show(&c);

        if (c.phase == CHOOSER_STARTING) {
            if (flow_commit(&flow, &OPS, c.cursor)) {
                break;
            }
            printf("CHOOSER %s is damaged\n", NAMES[c.cursor]);
            chooser_start_failed(&c);
            before = esp_timer_get_time();
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
#if CONFIG_CHOOSER_BOOT_TEST
    if (s_install_run == 0) {   // an install run was counted before its marker was written
        record_run();
    }
#endif
    printf("CHOOSER restarting\n");
    fflush(stdout);
    // A key that is still down would act in the firmware that starts next. The chooser ignores input
    // by now, so this only follows the keys and the finger until they are up.
    do {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        read_input(&c);
    } while (!input_released(&s_input));
    board_backlight(0);
    esp_restart();
}

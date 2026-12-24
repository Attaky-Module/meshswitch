// SPDX-License-Identifier: Apache-2.0
// Register values follow the Attaky Core drivers that are already proven on hardware.
#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define PIN_SCL       1
#define PIN_SDA       2
#define PIN_LORA_CS   8
#define PIN_LCD_RESET 10
#define PIN_LCD_SCLK  11
#define PIN_LCD_DC    12
#define PIN_LCD_MOSI  13
#define PIN_BACKLIGHT 14
#define PIN_SD_CS     39
#define PIN_LCD_CS    45

#define W 320
#define H 240
#define STRIP_ROWS 24
#define I2C_TIMEOUT_MS 20

#define EXPANDER_ADDR 0x59
#define TOUCH_ADDR    0x38
#define TOUCH_BOOT_US (300 * 1000)

static const char *TAG = "board";
static i2c_master_dev_handle_t s_expander, s_touch;
static bool s_expander_ok;
static int64_t s_touch_ready_us;
static esp_lcd_panel_handle_t s_panel;
static SemaphoreHandle_t s_strip_done;
DMA_ATTR static uint16_t s_strip[W * STRIP_ROWS];

static esp_err_t expander_write(uint8_t reg, uint8_t value)
{
    const uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(s_expander, buf, sizeof buf, I2C_TIMEOUT_MS);
}

static esp_err_t expander_init(void)
{
    // Port 1: RGB LED (P10-P12, active low), touch reset (P13), motor (P14). The levels are written
    // before the directions, and the chip is not reset, so that the motor never gets a pulse.
    static const uint8_t SETUP[][2] = {
        {0x03, 0x07},   // LED off, touch held in reset, motor off
        {0x12, 0xFF},   // port 0 as GPIO
        {0x13, 0xFF},   // port 1 as GPIO
        {0x05, 0xE0},   // P10-P14 outputs
        {0x04, 0xFF},   // keys are inputs
        {0x06, 0xFF},   // no interrupts
        {0x07, 0xFF},
    };
    for (unsigned i = 0; i < sizeof SETUP / sizeof SETUP[0]; i++) {
        ESP_RETURN_ON_ERROR(expander_write(SETUP[i][0], SETUP[i][1]), TAG, "expander");
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(expander_write(0x03, 0x0F), TAG, "touch reset");
    s_touch_ready_us = esp_timer_get_time() + TOUCH_BOOT_US;
    return ESP_OK;
}

void board_init(void)
{
    gpio_set_level(PIN_LORA_CS, 1);
    gpio_set_level(PIN_SD_CS, 1);
    const gpio_config_t cs = {
        .pin_bit_mask = 1ULL << PIN_LORA_CS | 1ULL << PIN_SD_CS,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&cs));

    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .scl_io_num = PIN_SCL,
        .sda_io_num = PIN_SDA,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));
    // A reset in the middle of a transfer can leave a chip holding the data line.
    i2c_master_bus_reset(bus);
    i2c_device_config_t dev = {.device_address = EXPANDER_ADDR, .scl_speed_hz = 400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev, &s_expander));
    dev.device_address = TOUCH_ADDR;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev, &s_touch));

    s_expander_ok = expander_init() == ESP_OK || expander_init() == ESP_OK;
}

static bool IRAM_ATTR strip_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *data, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_strip_done, &woken);
    return woken == pdTRUE;
}

static esp_err_t display_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    const ledc_channel_config_t channel = {
        .gpio_num = PIN_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "backlight");

    s_strip_done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_strip_done, ESP_ERR_NO_MEM, TAG, "semaphore");
    const spi_bus_config_t bus = {
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_LCD_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof s_strip,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi");
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS,
        .dc_gpio_num = PIN_LCD_DC,
        .pclk_hz = 40 * 1000 * 1000,
        .trans_queue_depth = 4,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .on_color_trans_done = strip_done,
    };
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io), TAG, "lcd io");
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = PIN_LCD_RESET,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = 16,
    };
    esp_lcd_panel_handle_t panel;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &panel_cfg, &panel), TAG, "lcd");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "lcd reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "lcd init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, true), TAG, "lcd invert");
    // Landscape, the way the panel is mounted in the Core.
    ESP_RETURN_ON_ERROR(esp_lcd_panel_swap_xy(panel, true), TAG, "lcd rotate");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, false, true), TAG, "lcd mirror");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "lcd on");
    s_panel = panel;
    return ESP_OK;
}

bool board_display_init(void)
{
    return display_init() == ESP_OK;
}

void board_display_write(const uint16_t *fb, int y0, int y1)
{
    if (s_panel == NULL) {
        return;
    }
    while (y0 < y1) {
        const int rows = y1 - y0 < STRIP_ROWS ? y1 - y0 : STRIP_ROWS;
        for (int i = 0; i < rows * W; i++) {
            s_strip[i] = __builtin_bswap16(fb[y0 * W + i]);
        }
        if (esp_lcd_panel_draw_bitmap(s_panel, 0, y0, W, y0 + rows, s_strip) != ESP_OK ||
            xSemaphoreTake(s_strip_done, pdMS_TO_TICKS(200)) != pdTRUE) {
            ESP_LOGE(TAG, "lcd write failed");
            s_panel = NULL;
            return;
        }
        y0 += rows;
    }
}

void board_backlight(int percent)
{
    if (s_panel == NULL) {
        percent = 0;
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1024 * percent / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

int board_keys(void)
{
    const uint8_t reg = 0x00;
    uint8_t raw;
    if (!s_expander_ok || i2c_master_transmit_receive(s_expander, &reg, 1, &raw, 1, I2C_TIMEOUT_MS) != ESP_OK) {
        return -1;
    }
    return ~raw & INPUT_KEYS_ALL;   // P00-P04 D-pad and SELECT, P05 and P06 L1 and R1, active low
}

touch_sample_t board_touch(int *x, int *y)
{
    *x = *y = -1;
    if (!s_expander_ok || esp_timer_get_time() < s_touch_ready_us) {
        return TOUCH_UNKNOWN;
    }
    const uint8_t reg = 0x02;
    uint8_t raw[5];
    if (i2c_master_transmit_receive(s_touch, &reg, 1, raw, sizeof raw, I2C_TIMEOUT_MS) != ESP_OK) {
        return TOUCH_UNKNOWN;
    }
    const int points = raw[0] & 0x0F;
    if (points == 0) {
        return TOUCH_UP;
    }
    if (points > 2) {
        return TOUCH_UNKNOWN;
    }
    const int px = (raw[1] & 0x0F) << 8 | raw[2], py = (raw[3] & 0x0F) << 8 | raw[4];
    *x = py < W ? W - 1 - py : 0;
    *y = px < H ? px : H - 1;
    return raw[1] >> 6 == 1 ? TOUCH_UP : TOUCH_DOWN;   // event 1: finger lifted
}

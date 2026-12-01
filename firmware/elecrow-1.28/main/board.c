#include "board.h"
#include "board_pins.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/pulse_cnt.h"
#include "driver/rmt_tx.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";

/* ========================================================================= */
/* Power rails + indicator LED                                               */
/* ========================================================================= */
static void init_power(void)
{
    /* Elecrow's factory firmware drives GPIO1 and GPIO2 high before anything else:
     * "These two rails must remain enabled while the display is operating." */
    const gpio_config_t out = {
        .pin_bit_mask = (1ULL << BOARD_PIN_PWR_EN_1) | (1ULL << BOARD_PIN_PWR_EN_2) |
                        (1ULL << BOARD_PIN_POWER_LED),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&out);
    gpio_set_level(BOARD_PIN_POWER_LED, 0);
    gpio_set_level(BOARD_PIN_PWR_EN_1, 1);
    gpio_set_level(BOARD_PIN_PWR_EN_2, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

/* ========================================================================= */
/* Ambient LED ring (5x WS2812 on one data pin, driven through RMT)          */
/* ========================================================================= */
static rmt_channel_handle_t s_led_chan;
static rmt_encoder_handle_t s_led_enc;
static uint8_t s_led_buf[BOARD_RGB_LED_COUNT * 3];

static esp_err_t init_leds(void)
{
    const rmt_tx_channel_config_t ch = {
        .gpio_num = BOARD_PIN_RGB_LED,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,      /* 0.1 us per tick */
        .mem_block_symbols = 64,
        .trans_queue_depth = 1,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&ch, &s_led_chan), TAG, "rmt channel");

    const rmt_bytes_encoder_config_t enc = {    /* WS2812 bit timings */
        .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
        .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
        .flags.msb_first = 1,
    };
    ESP_RETURN_ON_ERROR(rmt_new_bytes_encoder(&enc, &s_led_enc), TAG, "rmt encoder");
    return rmt_enable(s_led_chan);
}

void board_leds_fill(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_led_chan || !s_led_enc) return;
    for (int i = 0; i < BOARD_RGB_LED_COUNT; i++) {     /* WS2812 byte order is G, R, B */
        s_led_buf[i * 3 + 0] = g;
        s_led_buf[i * 3 + 1] = r;
        s_led_buf[i * 3 + 2] = b;
    }
    const rmt_transmit_config_t tx = { .loop_count = 0 };
    if (rmt_transmit(s_led_chan, s_led_enc, s_led_buf, sizeof s_led_buf, &tx) == ESP_OK) {
        rmt_tx_wait_all_done(s_led_chan, 100);
    }
}

/* ========================================================================= */
/* Display: GC9A01, 240x240, 4-wire SPI                                      */
/* ========================================================================= */
static esp_err_t init_display(board_handles_t *out)
{
    const spi_bus_config_t bus = {
        .sclk_io_num = BOARD_PIN_LCD_SCLK,
        .mosi_io_num = BOARD_PIN_LCD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = BOARD_LCD_H_RES * 40 * sizeof(uint16_t),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = BOARD_PIN_LCD_CS,
        .dc_gpio_num = BOARD_PIN_LCD_DC,
        .spi_mode = 0,
        .pclk_hz = BOARD_LCD_SPI_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &out->io),
                        TAG, "panel io");

    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = BOARD_PIN_LCD_RST,
        .rgb_ele_order = BOARD_LCD_BGR ? LCD_RGB_ELEMENT_ORDER_BGR : LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_gc9a01(out->io, &panel_cfg, &out->panel), TAG, "gc9a01");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(out->panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(out->panel), TAG, "panel init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(out->panel, BOARD_LCD_INVERT), TAG, "invert");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(out->panel, true), TAG, "display on");
    return ESP_OK;
}

/* ========================================================================= */
/* Touch: CST816D on I2C - optional; failure is non-fatal                    */
/* ========================================================================= */
#define CST_REG_GESTURE     0x01    /* then: finger count, XH, XL, YH, YL */
#define CST_REG_CHIP_ID     0xA7
#define CST_REG_IRQ_CTL     0xFA
#define CST_REG_NO_SLEEP    0xFE    /* non-zero = never auto-sleep */

static i2c_master_bus_handle_t s_i2c;
static i2c_master_dev_handle_t s_tp;
static bool s_tp_ok;
static bool s_tp_awake;             /* auto-sleep is off, so the chip always answers        */
static volatile bool s_tp_irq;      /* INT pin fired since the last read                     */
static bool s_tp_down;
static uint8_t s_tp_fails;

static void IRAM_ATTR touch_isr(void *arg)
{
    s_tp_irq = true;
}

static esp_err_t tp_write(uint8_t reg, uint8_t val)
{
    const uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_tp, buf, sizeof buf, 50);
}

static esp_err_t init_touch(void)
{
    const gpio_config_t rst = {
        .pin_bit_mask = 1ULL << BOARD_PIN_TOUCH_RST,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&rst);
    gpio_set_level(BOARD_PIN_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(BOARD_PIN_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(100));

    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_PIN_TOUCH_SDA,
        .scl_io_num = BOARD_PIN_TOUCH_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_i2c), TAG, "i2c bus");

    esp_err_t err = ESP_ERR_NOT_FOUND;
    for (int i = 0; i < 5 && err != ESP_OK; i++) {
        err = i2c_master_probe(s_i2c, BOARD_TOUCH_ADDR, 50);
        if (err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (err != ESP_OK) return ESP_ERR_NOT_FOUND;

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_TOUCH_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_i2c, &dev_cfg, &s_tp), TAG, "add touch");

    /* The CST816D stops answering on I2C when it auto-sleeps. Turn auto-sleep off (as the
     * factory firmware does) so it can simply be polled. If that can't be confirmed, reads
     * are only attempted after the INT pin fires, which works either way. */
    uint8_t reg = CST_REG_NO_SLEEP, val = 0;
    if (tp_write(CST_REG_NO_SLEEP, 0xFF) == ESP_OK &&
        i2c_master_transmit_receive(s_tp, &reg, 1, &val, 1, 50) == ESP_OK && val != 0) {
        s_tp_awake = true;
    }
    tp_write(CST_REG_IRQ_CTL, 0x60);            /* INT on touch + on change */

    uint8_t id = 0;
    reg = CST_REG_CHIP_ID;
    i2c_master_transmit_receive(s_tp, &reg, 1, &id, 1, 50);

    const gpio_config_t irq = {
        .pin_bit_mask = 1ULL << BOARD_PIN_TOUCH_INT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    gpio_config(&irq);
    err = gpio_install_isr_service(0);
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {     /* already installed is fine */
        gpio_isr_handler_add(BOARD_PIN_TOUCH_INT, touch_isr, NULL);
    }

    s_tp_ok = true;
    ESP_LOGI(TAG, "CST816D ready (chip id 0x%02X, %s)", id,
             s_tp_awake ? "polled" : "read on interrupt");
    return ESP_OK;
}

bool board_touch_present(void)
{
    return s_tp_ok;
}

bool board_touch_read(uint16_t *x, uint16_t *y)
{
    if (!s_tp_ok) return false;
    if (!s_tp_awake && !s_tp_irq && !s_tp_down) return false;
    s_tp_irq = false;

    const uint8_t reg = CST_REG_GESTURE;
    uint8_t d[6];
    if (i2c_master_transmit_receive(s_tp, &reg, 1, d, sizeof d, 20) != ESP_OK) {
        /* Chip went to sleep after all: stop polling it and wait for INT instead. */
        if (s_tp_awake && ++s_tp_fails >= 3) {
            s_tp_awake = false;
            ESP_LOGW(TAG, "touch stopped answering - switching to interrupt-driven reads");
        }
        s_tp_down = false;
        return false;
    }
    s_tp_fails = 0;

    const uint8_t fingers = d[1];
    if (fingers == 0 || fingers > 2) {
        s_tp_down = false;
        return false;
    }

    uint16_t px = ((d[2] & 0x0F) << 8) | d[3];
    uint16_t py = ((d[4] & 0x0F) << 8) | d[5];
    if (px >= BOARD_LCD_H_RES) px = BOARD_LCD_H_RES - 1;
    if (py >= BOARD_LCD_V_RES) py = BOARD_LCD_V_RES - 1;

    bool mx = BOARD_TOUCH_MIRROR_X, my = BOARD_TOUCH_MIRROR_Y;
#if BOARD_ROTATE_180
    mx = !mx;
    my = !my;
#endif
    *x = mx ? (BOARD_LCD_H_RES - 1 - px) : px;
    *y = my ? (BOARD_LCD_V_RES - 1 - py) : py;
    s_tp_down = true;
    return true;
}

/* ========================================================================= */
/* Knob: quadrature encoder on the pulse counter + push switch               */
/* ========================================================================= */
#define KNOB_LIMIT  4000

static pcnt_unit_handle_t s_pcnt;
static int s_knob_reported;         /* counts already handed out as whole clicks */

static esp_err_t init_knob(void)
{
    const pcnt_unit_config_t unit = {
        .high_limit = KNOB_LIMIT,
        .low_limit = -KNOB_LIMIT,
        .flags.accum_count = 1,     /* keep counting across the limits */
    };
    ESP_RETURN_ON_ERROR(pcnt_new_unit(&unit, &s_pcnt), TAG, "pcnt unit");

    const pcnt_glitch_filter_config_t filter = { .max_glitch_ns = 10000 };
    ESP_RETURN_ON_ERROR(pcnt_unit_set_glitch_filter(s_pcnt, &filter), TAG, "pcnt filter");

    pcnt_channel_handle_t ch_a = NULL, ch_b = NULL;
    const pcnt_chan_config_t a = { .edge_gpio_num = BOARD_PIN_KNOB_A, .level_gpio_num = BOARD_PIN_KNOB_B };
    const pcnt_chan_config_t b = { .edge_gpio_num = BOARD_PIN_KNOB_B, .level_gpio_num = BOARD_PIN_KNOB_A };
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_pcnt, &a, &ch_a), TAG, "pcnt ch a");
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_pcnt, &b, &ch_b), TAG, "pcnt ch b");

    /* Full quadrature decode; "A rising while B is low" counts up = clockwise (factory convention). */
    pcnt_channel_set_edge_action(ch_a, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    pcnt_channel_set_level_action(ch_a, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    pcnt_channel_set_edge_action(ch_b, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(ch_b, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);

    ESP_RETURN_ON_ERROR(pcnt_unit_add_watch_point(s_pcnt, KNOB_LIMIT), TAG, "pcnt watch");
    ESP_RETURN_ON_ERROR(pcnt_unit_add_watch_point(s_pcnt, -KNOB_LIMIT), TAG, "pcnt watch");

    gpio_set_pull_mode(BOARD_PIN_KNOB_A, GPIO_PULLUP_ONLY);
    gpio_set_pull_mode(BOARD_PIN_KNOB_B, GPIO_PULLUP_ONLY);

    const gpio_config_t sw = {
        .pin_bit_mask = 1ULL << BOARD_PIN_KNOB_SW,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&sw);

    ESP_RETURN_ON_ERROR(pcnt_unit_enable(s_pcnt), TAG, "pcnt enable");
    ESP_RETURN_ON_ERROR(pcnt_unit_clear_count(s_pcnt), TAG, "pcnt clear");
    return pcnt_unit_start(s_pcnt);
}

int board_knob_take_steps(void)
{
    int total = 0;
    if (!s_pcnt || pcnt_unit_get_count(s_pcnt, &total) != ESP_OK) return 0;

    const int steps = (total - s_knob_reported) / BOARD_KNOB_COUNTS_PER_DETENT;
    s_knob_reported += steps * BOARD_KNOB_COUNTS_PER_DETENT;
    return BOARD_KNOB_REVERSE ? -steps : steps;
}

bool board_knob_pressed(void)
{
    return gpio_get_level(BOARD_PIN_KNOB_SW) == 0;
}

/* ========================================================================= */
/* Backlight (GPIO46, active high, 5 kHz / 10-bit PWM)                       */
/* ========================================================================= */
static void init_backlight(void)
{
    const ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t);
    const ledc_channel_config_t c = {
        .gpio_num = BOARD_PIN_BACKLIGHT, .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0, .hpoint = 0,
    };
    ledc_channel_config(&c);
}

void board_backlight_set(uint8_t percent)
{
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (1023u * percent) / 100u);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

/* ========================================================================= */
esp_err_t board_init(board_handles_t *out)
{
    memset(out, 0, sizeof *out);

    init_power();
    init_backlight();                            /* duty 0: stays dark until the first frame */
    ESP_RETURN_ON_ERROR(init_display(out), TAG, "display");

    /* Everything below is optional: the gauge still shows nav and music without it. */
    if (init_leds() == ESP_OK) {
        board_leds_fill(0, 0, 0);
    } else {
        ESP_LOGW(TAG, "LED ring not initialised");
    }
    if (init_touch() != ESP_OK) {
        ESP_LOGW(TAG, "touch not found - continuing with the knob only");
    }
    if (init_knob() != ESP_OK) {
        ESP_LOGW(TAG, "knob not initialised - continuing with touch only");
        s_pcnt = NULL;
    }
    return ESP_OK;
}

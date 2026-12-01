#include "board.h"
#include "board_pins.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";

/* ========================================================================= */
/* I2C bus + TCA9554 I/O expander (drives ST7701 reset and chip-select)      */
/* ========================================================================= */
#define TCA_REG_OUTPUT  0x01
#define TCA_REG_CONFIG  0x03

static i2c_master_bus_handle_t s_i2c;
static i2c_master_dev_handle_t s_exio;
static uint8_t s_exio_out = 0xFF;   /* shadow of the output register */

static esp_err_t tca_write(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_exio, buf, sizeof buf, 100);
}

static esp_err_t tca_read(uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(s_exio, &reg, 1, val, 1, 100);
}

static esp_err_t exio_set(uint8_t bit, bool level)
{
    if (level) s_exio_out |=  (1u << bit);
    else       s_exio_out &= ~(1u << bit);
    return tca_write(TCA_REG_OUTPUT, s_exio_out);
}

static esp_err_t init_i2c_and_expander(void)
{
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_PIN_I2C_SDA,
        .scl_io_num = BOARD_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_i2c), TAG, "i2c bus");

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_TCA9554_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_i2c, &dev_cfg, &s_exio), TAG, "add expander");

    /* Expander pins power up high, and the buzzer is on one of them (active high), so
     * only drive the pins we use high (LCD reset released, touch reset released, LCD CS
     * idle) and everything else low. That silences the buzzer. */
    s_exio_out = (1u << BOARD_EXIO_LCD_RST_BIT) |
                 (1u << BOARD_EXIO_TOUCH_RST_BIT) |
                 (1u << BOARD_EXIO_LCD_CS_BIT);
    ESP_RETURN_ON_ERROR(tca_write(TCA_REG_OUTPUT, s_exio_out), TAG, "expander not responding");
    ESP_RETURN_ON_ERROR(tca_write(TCA_REG_CONFIG, 0x00), TAG, "exio cfg (all outputs, as Waveshare demo)");
    return ESP_OK;
}

/* ========================================================================= */
/* ST7701 init over 9-bit "3-wire" SPI (command table from Waveshare demo)   */
/* ========================================================================= */
typedef struct {
    uint8_t  cmd;
    uint8_t  len;
    uint8_t  data[16];
    uint16_t delay_ms;
} lcd_cmd_t;

static const lcd_cmd_t st7701_init_cmds[] = {
    { 0xFF, 5,  { 0x77, 0x01, 0x00, 0x00, 0x13 }, 0 },
    { 0xEF, 1,  { 0x08 }, 0 },
    { 0xFF, 5,  { 0x77, 0x01, 0x00, 0x00, 0x10 }, 0 },
    { 0xC0, 2,  { 0x3B, 0x00 }, 0 },
    { 0xC1, 2,  { 0x10, 0x0C }, 0 },
    { 0xC2, 2,  { 0x07, 0x0A }, 0 },
    { 0xC7, 1,  { 0x00 }, 0 },
    { 0xCC, 1,  { 0x10 }, 0 },
    { 0xCD, 1,  { 0x08 }, 0 },
    { 0xB0, 16, { 0x05, 0x12, 0x98, 0x0E, 0x0F, 0x07, 0x07, 0x09,
                  0x09, 0x23, 0x05, 0x52, 0x0F, 0x67, 0x2C, 0x11 }, 0 },
    { 0xB1, 16, { 0x0B, 0x11, 0x97, 0x0C, 0x12, 0x06, 0x06, 0x08,
                  0x08, 0x22, 0x03, 0x51, 0x11, 0x66, 0x2B, 0x0F }, 0 },
    { 0xFF, 5,  { 0x77, 0x01, 0x00, 0x00, 0x11 }, 0 },
    { 0xB0, 1,  { 0x5D }, 0 },
    { 0xB1, 1,  { 0x3E }, 0 },
    { 0xB2, 1,  { 0x81 }, 0 },
    { 0xB3, 1,  { 0x80 }, 0 },
    { 0xB5, 1,  { 0x4E }, 0 },
    { 0xB7, 1,  { 0x85 }, 0 },
    { 0xB8, 1,  { 0x20 }, 0 },
    { 0xC1, 1,  { 0x78 }, 0 },
    { 0xC2, 1,  { 0x78 }, 0 },
    { 0xD0, 1,  { 0x88 }, 0 },
    { 0xE0, 3,  { 0x00, 0x00, 0x02 }, 0 },
    { 0xE1, 11, { 0x06, 0x30, 0x08, 0x30, 0x05, 0x30, 0x07, 0x30,
                  0x00, 0x33, 0x33 }, 0 },
    { 0xE2, 12, { 0x11, 0x11, 0x33, 0x33, 0xF4, 0x00, 0x00, 0x00,
                  0xF4, 0x00, 0x00, 0x00 }, 0 },
    { 0xE3, 4,  { 0x00, 0x00, 0x11, 0x11 }, 0 },
    { 0xE4, 2,  { 0x44, 0x44 }, 0 },
    { 0xE5, 16, { 0x0D, 0xF5, 0x30, 0xF0, 0x0F, 0xF7, 0x30, 0xF0,
                  0x09, 0xF1, 0x30, 0xF0, 0x0B, 0xF3, 0x30, 0xF0 }, 0 },
    { 0xE6, 4,  { 0x00, 0x00, 0x11, 0x11 }, 0 },
    { 0xE7, 2,  { 0x44, 0x44 }, 0 },
    { 0xE8, 16, { 0x0C, 0xF4, 0x30, 0xF0, 0x0E, 0xF6, 0x30, 0xF0,
                  0x08, 0xF0, 0x30, 0xF0, 0x0A, 0xF2, 0x30, 0xF0 }, 0 },
    { 0xE9, 2,  { 0x36, 0x01 }, 0 },
    { 0xEB, 7,  { 0x00, 0x01, 0xE4, 0xE4, 0x44, 0x88, 0x40 }, 0 },
    { 0xED, 16, { 0xFF, 0x10, 0xAF, 0x76, 0x54, 0x2B, 0xCF, 0xFF,
                  0xFF, 0xFC, 0xB2, 0x45, 0x67, 0xFA, 0x01, 0xFF }, 0 },
    { 0xEF, 6,  { 0x08, 0x08, 0x08, 0x45, 0x3F, 0x54 }, 0 },
    { 0xFF, 5,  { 0x77, 0x01, 0x00, 0x00, 0x00 }, 0 },
    { 0x11, 0,  { 0 }, 120 },            /* sleep out */
    { 0x3A, 1,  { 0x66 }, 0 },           /* pixel format, as in the demo */
    { 0x36, 1,  { 0x00 }, 0 },
    { 0x35, 1,  { 0x00 }, 0 },
    { 0x29, 0,  { 0 }, 0 },              /* display on */
};

static spi_device_handle_t s_spi;

/* dc: 0 = command, 1 = data (sent as the 9th "command" bit ahead of the byte) */
static esp_err_t st7701_send(uint8_t dc, uint8_t byte)
{
    spi_transaction_t t = { .cmd = dc, .addr = byte };
    return spi_device_transmit(s_spi, &t);
}

static esp_err_t st7701_init_over_spi(void)
{
    /* Hardware reset via expander (EXIO1 = bit 0). */
    ESP_RETURN_ON_ERROR(exio_set(BOARD_EXIO_LCD_RST_BIT, false), TAG, "rst low");
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(exio_set(BOARD_EXIO_LCD_RST_BIT, true), TAG, "rst high");
    vTaskDelay(pdMS_TO_TICKS(50));

    const spi_bus_config_t buscfg = {
        .mosi_io_num = BOARD_PIN_LCD_SPI_SDA,
        .miso_io_num = -1,
        .sclk_io_num = BOARD_PIN_LCD_SPI_SCL,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 64,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO), TAG, "spi bus");

    const spi_device_interface_config_t devcfg = {
        .command_bits = 1,
        .address_bits = 8,
        .mode = 0,                              /* SPI mode 0 (CPOL=0, CPHA=0) */
        .clock_speed_hz = 10 * 1000 * 1000,   /* demo uses 40 MHz; slower is safer and init is tiny */
        .spics_io_num = -1,                   /* CS is on the expander */
        .queue_size = 1,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &devcfg, &s_spi), TAG, "spi dev");

    ESP_RETURN_ON_ERROR(exio_set(BOARD_EXIO_LCD_CS_BIT, false), TAG, "cs low");   /* CS enable */
    vTaskDelay(pdMS_TO_TICKS(10));

    esp_err_t err = ESP_OK;
    for (size_t i = 0; i < sizeof(st7701_init_cmds) / sizeof(st7701_init_cmds[0]) && err == ESP_OK; i++) {
        const lcd_cmd_t *c = &st7701_init_cmds[i];
        err = st7701_send(0, c->cmd);
        for (uint8_t j = 0; j < c->len && err == ESP_OK; j++) {
            err = st7701_send(1, c->data[j]);
        }
        if (c->delay_ms) vTaskDelay(pdMS_TO_TICKS(c->delay_ms));
    }

    exio_set(BOARD_EXIO_LCD_CS_BIT, true);                                         /* CS disable */
    vTaskDelay(pdMS_TO_TICKS(10));

    spi_bus_remove_device(s_spi);
    spi_bus_free(SPI2_HOST);
    return err;
}

/* ========================================================================= */
/* RGB panel                                                                  */
/* ========================================================================= */
static esp_err_t init_rgb_panel(esp_lcd_panel_handle_t *panel)
{
    esp_lcd_rgb_panel_config_t cfg = {
        .clk_src = LCD_CLK_SRC_PLL240M,
        .timings = {
            .pclk_hz = BOARD_LCD_PCLK_HZ,
            .h_res = BOARD_LCD_H_RES,
            .v_res = BOARD_LCD_V_RES,
            .hsync_pulse_width = BOARD_LCD_HSYNC_PW,
            .hsync_back_porch  = BOARD_LCD_HBP,
            .hsync_front_porch = BOARD_LCD_HFP,
            .vsync_pulse_width = BOARD_LCD_VSYNC_PW,
            .vsync_back_porch  = BOARD_LCD_VBP,
            .vsync_front_porch = BOARD_LCD_VFP,
            .flags.pclk_active_neg = BOARD_LCD_PCLK_ACTIVE_NEG,
        },
        .data_width = 16,
        .bits_per_pixel = 16,
        .num_fbs = 1,
        .bounce_buffer_size_px = BOARD_LCD_H_RES * 10,
        .psram_trans_align = 64,
        .hsync_gpio_num = BOARD_PIN_LCD_HSYNC,
        .vsync_gpio_num = BOARD_PIN_LCD_VSYNC,
        .de_gpio_num    = BOARD_PIN_LCD_DE,
        .pclk_gpio_num  = BOARD_PIN_LCD_PCLK,
        .disp_gpio_num  = BOARD_PIN_LCD_DISP,
        .data_gpio_nums = BOARD_LCD_DATA_PINS,
        .flags.fb_in_psram = 1,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, panel), TAG, "new rgb panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(*panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(*panel), TAG, "panel init");
    return ESP_OK;
}

/* ========================================================================= */
/* Touch (GT911) - optional; failure is non-fatal                             */
/* ========================================================================= */

/* Mirrors the Waveshare demo (Touch_GT911.cpp): hold INT low, pulse reset via
 * expander EXIO2, release INT. INT low at reset selects I2C address 0x5D. */
static void touch_reset(void)
{
#if BOARD_PIN_TOUCH_INT >= 0
    const gpio_config_t int_out = {
        .pin_bit_mask = 1ULL << BOARD_PIN_TOUCH_INT,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&int_out);
    gpio_set_level(BOARD_PIN_TOUCH_INT, 0);
#endif

    exio_set(BOARD_EXIO_TOUCH_RST_BIT, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    exio_set(BOARD_EXIO_TOUCH_RST_BIT, true);
    vTaskDelay(pdMS_TO_TICKS(200));

#if BOARD_PIN_TOUCH_INT >= 0
    gpio_set_level(BOARD_PIN_TOUCH_INT, 1);
    const gpio_config_t int_in = {
        .pin_bit_mask = 1ULL << BOARD_PIN_TOUCH_INT,
        .mode = GPIO_MODE_INPUT,
    };
    gpio_config(&int_in);
#endif
    vTaskDelay(pdMS_TO_TICKS(50));   /* let the controller settle */
}

static esp_err_t init_touch(esp_lcd_touch_handle_t *tp)
{
    touch_reset();

    /* Use whichever GT911 address actually answers (0x5D expected). */
    const uint8_t addrs[] = { 0x5D, 0x14 };
    int found = -1;
    for (size_t i = 0; i < sizeof addrs; i++) {
        if (i2c_master_probe(s_i2c, addrs[i], 50) == ESP_OK) {
            found = addrs[i];
            break;
        }
    }
    if (found < 0) {
        return ESP_ERR_NOT_FOUND;
    }

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_cfg.dev_addr = found;
    io_cfg.scl_speed_hz = 400000;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c, &io_cfg, &io), TAG, "touch io");

    /* INT and RST are left unset here on purpose: reset was done above, and with
     * INT unset the driver is polled, which doesn't depend on the INT pin number. */
    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
        .levels = { .reset = 0, .interrupt = 0 },
        .flags = { .swap_xy = 0, .mirror_x = 0, .mirror_y = 0 },
    };
    esp_err_t err = esp_lcd_touch_new_i2c_gt911(io, &tp_cfg, tp);
    if (err != ESP_OK) {
        esp_lcd_panel_io_del(io);
        return err;
    }
    ESP_LOGI(TAG, "GT911 ready at 0x%02X (polled)", found);
    return ESP_OK;
}

/* ========================================================================= */
/* Backlight (GPIO6, active high, 20 kHz / 10-bit PWM)                        */
/* ========================================================================= */
static void init_backlight(void)
{
    const ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 20000, .clk_cfg = LEDC_AUTO_CLK,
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
#if !BOARD_PINS_CONFIGURED
    ESP_LOGE(TAG, "board_pins.h is not filled in yet (BOARD_PINS_CONFIGURED == 0)");
    return ESP_ERR_INVALID_STATE;
#endif
    memset(out, 0, sizeof *out);

    ESP_RETURN_ON_ERROR(init_i2c_and_expander(), TAG, "i2c/expander");
    ESP_RETURN_ON_ERROR(st7701_init_over_spi(), TAG, "st7701 init");
    ESP_RETURN_ON_ERROR(init_rgb_panel(&out->panel), TAG, "rgb panel");
    init_backlight();

#if BOARD_TOUCH_ENABLED
    if (init_touch(&out->touch) != ESP_OK) {
        ESP_LOGW(TAG, "touch not found - continuing without touch");
        out->touch = NULL;
    }
#else
    (void)init_touch;   /* touch disabled in board_pins.h */
    out->touch = NULL;
#endif

    board_backlight_set(70);
    return ESP_OK;
}

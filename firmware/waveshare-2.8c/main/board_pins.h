#pragma once
/*
 * ESP32-S3-Touch-LCD-2.8C pin map and panel timings.
 * Source: Waveshare wiki + Waveshare demo (Display_ST7701.h, TCA9554PWR.h).
 *
 * Display: complete (init table lives in board.c, ported from Display_ST7701.cpp).
 * Touch:    reset line confirmed (expander EXIO2, from the demo's GT911.c).
 *           INT = GPIO16, address 0x5D (confirmed by demo Touch_GT911.h).
 */
#define BOARD_PINS_CONFIGURED   1

/* Touch init is non-fatal: if the GT911 isn't found the gauge just runs without touch. */
#define BOARD_TOUCH_ENABLED     1

#define BOARD_LCD_H_RES         480
#define BOARD_LCD_V_RES         480

/* ---- RGB565 parallel bus (from Waveshare demo) ---- */
#define BOARD_LCD_PCLK_HZ         (16 * 1000 * 1000)   /* was 30 MHz: tears/drifts on the 2.8C; 16 MHz = ~57 fps */
#define BOARD_LCD_HSYNC_PW        8
#define BOARD_LCD_HBP             10
#define BOARD_LCD_HFP             50
#define BOARD_LCD_VSYNC_PW        2
#define BOARD_LCD_VBP             18
#define BOARD_LCD_VFP             8
#define BOARD_LCD_PCLK_ACTIVE_NEG 0

#define BOARD_PIN_LCD_HSYNC     (38)
#define BOARD_PIN_LCD_VSYNC     (39)
#define BOARD_PIN_LCD_DE        (40)
#define BOARD_PIN_LCD_PCLK      (41)
#define BOARD_PIN_LCD_DISP      (-1)

/* Data pins D0..D15, same order as the demo's ESP_PANEL_LCD_PIN_NUM_RGB_DATA0..15 */
#define BOARD_LCD_DATA_PINS { 5, 45, 48, 47, 21, 14, 13, 12, 11, 10, 9, 46, 3, 8, 18, 17 }

/* ---- I2C bus shared by TCA9554 expander, GT911 touch, IMU, RTC ---- */
#define BOARD_PIN_I2C_SDA       (15)
#define BOARD_PIN_I2C_SCL       (7)

/* ---- ST7701 3-wire SPI config link + TCA9554 expander ---- */
#define BOARD_PIN_LCD_SPI_SDA   (1)     /* demo: LCD_MOSI_PIN */
#define BOARD_PIN_LCD_SPI_SCL   (2)     /* demo: LCD_CLK_PIN  */
#define BOARD_TCA9554_ADDR      0x20    /* confirmed by demo header */
/* Demo numbers expander pins from 1 (EXIO1 = bit 0). LCD_RST = EXIO1, LCD_CS = EXIO3. */
#define BOARD_EXIO_LCD_RST_BIT  0       /* confirmed: demo uses bit = Pin-1 (TCA9554PWR.cpp) */
#define BOARD_EXIO_LCD_CS_BIT   2       /* confirmed: demo uses bit = Pin-1 (TCA9554PWR.cpp) */

/* ---- Touch (GT911) - all confirmed from the Waveshare demo ----
 * Reset: TCA9554 EXIO2 = bit 1.   INT: GPIO16.   I2C address: 0x5D.
 * INT is only driven during the reset/address-select sequence; touch is read by polling.
 * Set BOARD_PIN_TOUCH_INT to -1 to skip the INT handshake entirely. */
#define BOARD_EXIO_TOUCH_RST_BIT  1
#define BOARD_PIN_TOUCH_INT       (16)

/* ---- Backlight (PWM, active high; demo uses 20 kHz, 10-bit) ---- */
#define BOARD_PIN_BACKLIGHT     (6)

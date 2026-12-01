#pragma once
/*
 * Elecrow CrowPanel 1.28" HMI ESP32 Rotary Display (ESP32-S3R8, 240x240 round IPS).
 * Source: Elecrow wiki pin list + Elecrow factory firmware (RotaryScreen_1_28.ino,
 * CST816D.cpp) + Elecrow ESPHome lessons.
 */

#define BOARD_LCD_H_RES         240
#define BOARD_LCD_V_RES         240

/* Set to 1 if the gauge is mounted upside down (rotates picture and touch together). */
#define BOARD_ROTATE_180        0

/* ---- Power rails: both must be driven high or the display stays dark (factory code) ---- */
#define BOARD_PIN_PWR_EN_1      (1)
#define BOARD_PIN_PWR_EN_2      (2)

/* ---- Display: GC9A01 on SPI ---- */
#define BOARD_PIN_LCD_SCLK      (10)
#define BOARD_PIN_LCD_MOSI      (11)
#define BOARD_PIN_LCD_DC        (3)
#define BOARD_PIN_LCD_CS        (9)
#define BOARD_PIN_LCD_RST       (14)
#define BOARD_LCD_SPI_HZ        (40 * 1000 * 1000)   /* factory uses 80 MHz; 40 is plenty for 240x240 */
/* If colours look wrong: swap red/blue with BOARD_LCD_BGR, negative picture with BOARD_LCD_INVERT. */
#define BOARD_LCD_BGR           1
#define BOARD_LCD_INVERT        1
/* If text is mirrored left-right, set to 1. */
#define BOARD_LCD_MIRROR_X      1

/* ---- Backlight (PWM, active high; factory uses 5 kHz) ---- */
#define BOARD_PIN_BACKLIGHT     (46)

/* ---- Touch: CST816D on its own I2C bus, address 0x15 ---- */
#define BOARD_PIN_TOUCH_SDA     (6)
#define BOARD_PIN_TOUCH_SCL     (7)
#define BOARD_PIN_TOUCH_INT     (5)
#define BOARD_PIN_TOUCH_RST     (13)
#define BOARD_TOUCH_ADDR        0x15
/* If touches land on the wrong side of the screen, flip these. */
#define BOARD_TOUCH_MIRROR_X    0
#define BOARD_TOUCH_MIRROR_Y    0

/* ---- Knob: quadrature encoder ring + push switch (active low) ---- */
#define BOARD_PIN_KNOB_A        (45)
#define BOARD_PIN_KNOB_B        (42)
#define BOARD_PIN_KNOB_SW       (41)
#define BOARD_KNOB_COUNTS_PER_DETENT  4   /* factory firmware counts 4 edges per click */
/* Set to 1 if clockwise/anticlockwise come out swapped. */
#define BOARD_KNOB_REVERSE      0

/* ---- LEDs ---- */
#define BOARD_PIN_RGB_LED       (48)    /* 5x WS2812 ambient ring, kept off */
#define BOARD_RGB_LED_COUNT     5
#define BOARD_PIN_POWER_LED     (40)    /* power indicator; low = off (as factory firmware) */

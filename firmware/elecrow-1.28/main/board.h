#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"

typedef struct {
    esp_lcd_panel_handle_t    panel;
    esp_lcd_panel_io_handle_t io;
} board_handles_t;

/* Powers the board up and brings up the GC9A01 panel, CST816D touch, knob and backlight. */
esp_err_t board_init(board_handles_t *out);

/* 0..100 */
void board_backlight_set(uint8_t percent);

/* Touch. board_touch_read returns true while a finger is down and fills x/y (screen pixels). */
bool board_touch_present(void);
bool board_touch_read(uint16_t *x, uint16_t *y);

/* Knob. Clicks turned since the last call (+ = clockwise), and whether it is pushed in. */
int  board_knob_take_steps(void);
bool board_knob_pressed(void);

/* Ambient LED ring under the display (all 5 LEDs the same colour; 0,0,0 = off). */
void board_leds_fill(uint8_t r, uint8_t g, uint8_t b);

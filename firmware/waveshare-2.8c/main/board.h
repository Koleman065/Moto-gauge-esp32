#pragma once
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"

typedef struct {
    esp_lcd_panel_handle_t    panel;
    esp_lcd_panel_io_handle_t io;      /* NULL for pure RGB panels */
    esp_lcd_touch_handle_t    touch;
} board_handles_t;

/* Brings up the ST7701 RGB panel, GT911 touch and backlight. */
esp_err_t board_init(board_handles_t *out);

/* 0..100 */
void board_backlight_set(uint8_t percent);

#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_lvgl_port.h"
#include "board.h"
#include "board_pins.h"
#include "ble_service.h"
#include "ui.h"

static const char *TAG = "moto_gauge";

/* ---- auto dimming (tune here) ---- */
#define BRIGHT_PCT      80          /* backlight while in use                              */
#define DIM_PCT         20          /* backlight after no input for DIM_TIMEOUT_MS         */
#define DIM_TIMEOUT_MS  30000

/* ---- knob timing (tune here) ---- */
#define KNOB_POLL_MS        20
#define KNOB_HOLD_MS        700     /* push and hold this long: switch screen              */
#define KNOB_LONG_HOLD_MS   5000    /* keep holding this long: forget the paired phone     */

static bool s_dimmed;

/* Runs in the LVGL task. LVGL counts touches (and the knob and ui_update_nav's turn
 * changes, via lv_display_trigger_activity) as activity, so this just compares the
 * idle time with the timeout. */
static void dim_timer_cb(lv_timer_t *t)
{
    const uint32_t idle = lv_display_get_inactive_time(NULL);
    if (!s_dimmed && idle >= DIM_TIMEOUT_MS) {
        board_backlight_set(DIM_PCT);
        s_dimmed = true;
    } else if (s_dimmed && idle < DIM_TIMEOUT_MS) {
        board_backlight_set(BRIGHT_PCT);
        s_dimmed = false;
    }
}

/* Runs in the LVGL task. */
static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    uint16_t x, y;
    if (board_touch_read(&x, &y)) {
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

/* Runs in the LVGL task, so it may call the ui_knob_* functions directly. */
static void knob_timer_cb(lv_timer_t *t)
{
    static bool     was_down, hold_fired, long_fired;
    static uint32_t down_since;

    const int steps = board_knob_take_steps();
    if (steps != 0) {
        lv_display_trigger_activity(NULL);
        ui_knob_turn(steps);
    }

    const bool down = board_knob_pressed();
    if (down && !was_down) {
        down_since = lv_tick_get();
        hold_fired = long_fired = false;
        lv_display_trigger_activity(NULL);
    } else if (down) {
        const uint32_t held = lv_tick_elaps(down_since);
        if (!hold_fired && held >= KNOB_HOLD_MS) {
            hold_fired = true;
            ui_knob_hold();
        }
        if (!long_fired && held >= KNOB_LONG_HOLD_MS) {
            long_fired = true;
            ui_knob_long_hold();
        }
    } else if (was_down) {
        /* Released. Shorter than two polls is switch bounce, not a click. */
        if (!hold_fired && lv_tick_elaps(down_since) >= 2 * KNOB_POLL_MS) {
            ui_knob_click();
        }
    }
    was_down = down;
}

void app_main(void)
{
    ESP_LOGI(TAG, "reset reason code: %d", (int)esp_reset_reason());
    /* NVS is required by BLE (bond storage). */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    board_handles_t hw = { 0 };
    err = board_init(&hw);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "board_init failed (%s) - see board_pins.h / board.c", esp_err_to_name(err));
        while (1) vTaskDelay(pdMS_TO_TICKS(1000));
    }

    lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    lvgl_cfg.task_affinity = 1;   /* keep drawing off core 0, which the BLE stack uses */
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

    const bool flip = BOARD_ROTATE_180;
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle     = hw.io,
        .panel_handle  = hw.panel,
        .buffer_size   = BOARD_LCD_H_RES * 40,
        .double_buffer = true,
        .hres          = BOARD_LCD_H_RES,
        .vres          = BOARD_LCD_V_RES,
        .monochrome    = false,
        .color_format  = LV_COLOR_FORMAT_RGB565,
        .rotation      = { .swap_xy = false,
                           .mirror_x = (BOARD_LCD_MIRROR_X != 0) != flip,
                           .mirror_y = flip },
        .flags         = { .buff_dma = true, .swap_bytes = true },   /* SPI panel wants big-endian RGB565 */
    };
    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    assert(disp);

    if (lvgl_port_lock(0)) {
        if (board_touch_present()) {
            lv_indev_t *touch = lv_indev_create();
            lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
            lv_indev_set_read_cb(touch, touch_read_cb);
            lv_indev_set_display(touch, disp);
        }
        ui_init();
        lv_timer_create(dim_timer_cb, 500, NULL);
        lv_timer_create(knob_timer_cb, KNOB_POLL_MS, NULL);
        lvgl_port_unlock();
    }
    vTaskDelay(pdMS_TO_TICKS(100));   /* let the first frame reach the panel */
    board_backlight_set(BRIGHT_PCT);

    ESP_ERROR_CHECK(ble_service_start());
    ESP_LOGI(TAG, "gauge running");
}

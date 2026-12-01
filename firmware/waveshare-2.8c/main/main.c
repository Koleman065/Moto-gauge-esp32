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
#define BRIGHT_PCT      80          /* backlight while in use                         */
#define DIM_PCT         20          /* backlight after no touch for DIM_TIMEOUT_MS    */
#define DIM_TIMEOUT_MS  30000

static bool s_dimmed;

/* Runs in the LVGL task. LVGL counts touches (and ui_update_nav's turn changes)
 * as activity, so this just compares the idle time with the timeout. */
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

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle     = hw.io,
        .panel_handle  = hw.panel,
        .buffer_size   = BOARD_LCD_H_RES * 40,
        .double_buffer = true,
        .hres          = BOARD_LCD_H_RES,
        .vres          = BOARD_LCD_V_RES,
        .monochrome    = false,
        .color_format  = LV_COLOR_FORMAT_RGB565,
        .rotation      = { .swap_xy = false, .mirror_x = false, .mirror_y = false },
        .flags         = { .buff_dma = false, .buff_spiram = false },
    };
    const lvgl_port_display_rgb_cfg_t rgb_cfg = {
        .flags = { .bb_mode = true, .avoid_tearing = false },
    };
    lv_display_t *disp = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_cfg);
    assert(disp);

    if (hw.touch) {
        const lvgl_port_touch_cfg_t touch_cfg = { .disp = disp, .handle = hw.touch };
        lvgl_port_add_touch(&touch_cfg);
    }

    if (lvgl_port_lock(0)) {
        ui_init();
        lv_timer_create(dim_timer_cb, 500, NULL);
        lvgl_port_unlock();
    }
    vTaskDelay(pdMS_TO_TICKS(100));   /* let the first frame reach the panel */
    board_backlight_set(BRIGHT_PCT);

    ESP_ERROR_CHECK(ble_service_start());
    ESP_LOGI(TAG, "gauge running");
}

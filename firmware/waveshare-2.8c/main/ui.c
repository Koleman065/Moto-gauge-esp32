#include "ui.h"
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "esp_lvgl_port.h"
#include "ble_service.h"

/* Layout is centred and kept inside the inscribed square (~340 px) so it stays
 * clear of the corners on the round panel. */

static lv_obj_t *s_status;
static lv_obj_t *s_arrow, *s_dist, *s_maneuver, *s_street, *s_footer;
static lv_obj_t *s_title, *s_artist, *s_bar, *s_time, *s_play_lbl;

/* Maneuver icon from the phone: 64x64 alpha mask drawn in white, scaled 1.5x. */
static lv_obj_t *s_icon;
static uint8_t s_icon_stage[ICON_BYTES];   /* chunks are assembled here ...            */
static uint8_t s_icon_buf[ICON_BYTES];     /* ... then copied here under the LVGL lock */
static lv_image_dsc_t s_icon_dsc;

/* Placeholder arrows from LVGL's built-in symbol font. Replace with custom
 * icons (LVGL image/canvas) later; indices match arrow_id_t. */
static const char *ARROW_SYM[ARROW_COUNT] = {
    [ARROW_NONE]        = "",
    [ARROW_STRAIGHT]    = LV_SYMBOL_UP,
    [ARROW_LEFT]        = LV_SYMBOL_LEFT,
    [ARROW_RIGHT]       = LV_SYMBOL_RIGHT,
    [ARROW_SLIGHT_LEFT] = LV_SYMBOL_LEFT,
    [ARROW_SLIGHT_RIGHT]= LV_SYMBOL_RIGHT,
    [ARROW_SHARP_LEFT]  = LV_SYMBOL_LEFT,
    [ARROW_SHARP_RIGHT] = LV_SYMBOL_RIGHT,
    [ARROW_UTURN]       = LV_SYMBOL_LOOP,
    [ARROW_ROUNDABOUT]  = LV_SYMBOL_REFRESH,
    [ARROW_ARRIVE]      = LV_SYMBOL_OK,
};

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color,
                            lv_align_t align, int32_t x, int32_t y, int32_t width)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    if (width > 0) {
        lv_obj_set_width(l, width);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    }
    lv_obj_align(l, align, x, y);
    lv_label_set_text(l, "");
    return l;
}

static void cmd_cb(lv_event_t *e)
{
    const char *cmd = (const char *)lv_event_get_user_data(e);
    ble_service_send_cmd(cmd);
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *symbol, const char *cmd,
                             int32_t x, int32_t y, int32_t size, lv_obj_t **label_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_align(b, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x2A2A2A), 0);
    lv_obj_add_event_cb(b, cmd_cb, LV_EVENT_CLICKED, (void *)cmd);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_32, 0);
    lv_obj_center(l);
    if (label_out) *label_out = l;
    return b;
}

static void build_nav_tile(lv_obj_t *t)
{
    const lv_color_t white = lv_color_white();
    const lv_color_t grey  = lv_color_hex(0xA0A0A0);

    s_arrow    = make_label(t, &lv_font_montserrat_48, white, LV_ALIGN_CENTER, 0, -110, 0);

    s_icon_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
    s_icon_dsc.header.cf     = LV_COLOR_FORMAT_A8;
    s_icon_dsc.header.w      = ICON_W;
    s_icon_dsc.header.h      = ICON_H;
    s_icon_dsc.header.stride = ICON_W;
    s_icon_dsc.data_size     = ICON_BYTES;
    s_icon_dsc.data          = s_icon_buf;

    s_icon = lv_image_create(t);
    lv_image_set_src(s_icon, &s_icon_dsc);
    lv_image_set_scale(s_icon, 384);                       /* 256 = 100% -> 96 px */
    lv_obj_set_style_image_recolor(s_icon, white, 0);
    lv_obj_set_style_image_recolor_opa(s_icon, LV_OPA_COVER, 0);
    lv_obj_align(s_icon, LV_ALIGN_CENTER, 0, -110);
    lv_obj_add_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
    s_dist     = make_label(t, &lv_font_montserrat_48, white, LV_ALIGN_CENTER, 0, -30, 320);
    s_maneuver = make_label(t, &lv_font_montserrat_24, white, LV_ALIGN_CENTER, 0, 35, 320);
    s_street   = make_label(t, &lv_font_montserrat_24, grey,  LV_ALIGN_CENTER, 0, 75, 320);
    s_footer   = make_label(t, &lv_font_montserrat_20, grey,  LV_ALIGN_CENTER, 0, 135, 260);

    lv_label_set_text(s_maneuver, "Waiting for phone...");
}

static void build_music_tile(lv_obj_t *t)
{
    const lv_color_t white = lv_color_white();
    const lv_color_t grey  = lv_color_hex(0xA0A0A0);

    s_title  = make_label(t, &lv_font_montserrat_32, white, LV_ALIGN_CENTER, 0, -95, 320);
    s_artist = make_label(t, &lv_font_montserrat_24, grey,  LV_ALIGN_CENTER, 0, -50, 320);

    s_bar = lv_bar_create(t);
    lv_obj_set_size(s_bar, 280, 8);
    lv_obj_align(s_bar, LV_ALIGN_CENTER, 0, -5);
    lv_bar_set_range(s_bar, 0, 100);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);

    s_time = make_label(t, &lv_font_montserrat_20, grey, LV_ALIGN_CENTER, 0, 20, 0);

    make_button(t, LV_SYMBOL_PREV, "prev",       -100, 90, 80, NULL);
    make_button(t, LV_SYMBOL_PLAY, "play_pause",    0, 90, 96, &s_play_lbl);
    make_button(t, LV_SYMBOL_NEXT, "next",        100, 90, 80, NULL);

    lv_label_set_text(s_title, "Nothing playing");
}

/* ---- garage door: asks the phone to press the door button in the myQ app ---- */
#define GARAGE_ARM_MS      3000     /* second tap must come within this time    */
#define GARAGE_STATUS_MS   10000    /* status text clears itself after this     */

static lv_obj_t *s_garage_btn, *s_garage_hint, *s_garage_status;
static lv_timer_t *s_garage_arm_timer, *s_garage_status_timer;
static bool s_garage_armed;

static void garage_set_armed(bool armed)
{
    s_garage_armed = armed;
    lv_obj_set_style_bg_color(s_garage_btn, lv_color_hex(armed ? 0xE08000 : 0x2A2A2A), 0);
    lv_label_set_text(s_garage_hint, armed ? "Tap again" : "Tap for door");
    if (s_garage_arm_timer) {
        lv_timer_delete(s_garage_arm_timer);
        s_garage_arm_timer = NULL;
    }
}

static void garage_disarm_cb(lv_timer_t *t)
{
    s_garage_arm_timer = NULL;               /* one-shot timers delete themselves */
    garage_set_armed(false);
}

static void garage_status_clear_cb(lv_timer_t *t)
{
    s_garage_status_timer = NULL;
    lv_label_set_text(s_garage_status, "");
}

/* caller must hold the LVGL lock */
static void garage_show_status(const char *text)
{
    lv_label_set_text(s_garage_status, text);
    if (s_garage_status_timer) lv_timer_delete(s_garage_status_timer);
    s_garage_status_timer = lv_timer_create(garage_status_clear_cb, GARAGE_STATUS_MS, NULL);
    lv_timer_set_repeat_count(s_garage_status_timer, 1);
}

/* One tap arms the button, a second tap within GARAGE_ARM_MS sends the command,
 * so a stray touch can't move the door. */
static void garage_btn_cb(lv_event_t *e)
{
    if (!s_garage_armed) {
        garage_set_armed(true);
        s_garage_arm_timer = lv_timer_create(garage_disarm_cb, GARAGE_ARM_MS, NULL);
        lv_timer_set_repeat_count(s_garage_arm_timer, 1);
        return;
    }
    garage_set_armed(false);
    garage_show_status(ble_service_send_cmd("garage") == ESP_OK ? "Sent to phone" : "No phone");
}

static void build_garage_tile(lv_obj_t *t)
{
    const lv_color_t grey = lv_color_hex(0xA0A0A0);

    lv_obj_t *title = make_label(t, &lv_font_montserrat_24, grey, LV_ALIGN_CENTER, 0, -140, 0);
    lv_label_set_text(title, "GARAGE");

    s_garage_btn = lv_button_create(t);
    lv_obj_set_size(s_garage_btn, 200, 200);
    lv_obj_align(s_garage_btn, LV_ALIGN_CENTER, 0, -10);
    lv_obj_set_style_radius(s_garage_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_garage_btn, lv_color_hex(0x2A2A2A), 0);
    lv_obj_add_event_cb(s_garage_btn, garage_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *sym = lv_label_create(s_garage_btn);
    lv_label_set_text(sym, LV_SYMBOL_HOME);
    lv_obj_set_style_text_font(sym, &lv_font_montserrat_48, 0);
    lv_obj_center(sym);

    s_garage_hint   = make_label(t, &lv_font_montserrat_32, lv_color_white(), LV_ALIGN_CENTER, 0, 125, 0);
    s_garage_status = make_label(t, &lv_font_montserrat_24, grey, LV_ALIGN_CENTER, 0, 170, 0);
    lv_label_set_text(s_garage_hint, "Tap for door");
}

void ui_garage_status(const char *text)
{
    if (!lvgl_port_lock(0)) return;
    garage_show_status(text);
    lv_display_trigger_activity(NULL);       /* wake a dimmed screen for the result */
    lvgl_port_unlock();
}

/* ---- pop-up message (pairing code etc.) on the top layer ---- */
static lv_obj_t *s_msg, *s_msg_title, *s_msg_body;
static lv_timer_t *s_msg_timer;
static uint32_t s_press_start;

static void msg_build(void)
{
    s_msg = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_msg, 320, 190);
    lv_obj_center(s_msg);
    lv_obj_set_style_bg_color(s_msg, lv_color_hex(0x202020), 0);
    lv_obj_set_style_border_color(s_msg, lv_color_hex(0x40A0FF), 0);
    lv_obj_set_style_border_width(s_msg, 3, 0);
    lv_obj_set_style_radius(s_msg, 24, 0);
    s_msg_title = make_label(s_msg, &lv_font_montserrat_24, lv_color_hex(0xA0A0A0),
                             LV_ALIGN_TOP_MID, 0, 10, 0);
    s_msg_body = make_label(s_msg, &lv_font_montserrat_48, lv_color_white(),
                            LV_ALIGN_CENTER, 0, 20, 0);
    lv_obj_add_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
}

static void msg_hide_cb(lv_timer_t *t)
{
    lv_obj_add_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
    s_msg_timer = NULL;                      /* one-shot timers delete themselves */
}

/* caller must hold the LVGL lock */
static void msg_show(const char *title, const char *body, uint32_t hide_ms)
{
    lv_label_set_text(s_msg_title, title);
    lv_label_set_text(s_msg_body, body);
    lv_obj_remove_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_msg);
    if (s_msg_timer) {
        lv_timer_delete(s_msg_timer);
        s_msg_timer = NULL;
    }
    if (hide_ms) {
        s_msg_timer = lv_timer_create(msg_hide_cb, hide_ms, NULL);
        lv_timer_set_repeat_count(s_msg_timer, 1);
    }
}

/* Holding the Bluetooth icon for 3 s forgets the paired phone. */
static void status_press_cb(lv_event_t *e)
{
    const lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) {
        s_press_start = lv_tick_get();
    } else if (c == LV_EVENT_RELEASED && lv_tick_elaps(s_press_start) >= 3000) {
        ble_service_clear_bonds();
        msg_show("Pairing reset", "Ready", 3000);
    }
}

void ui_show_passkey(uint32_t code)
{
    char body[16];
    snprintf(body, sizeof body, "%06lu", (unsigned long)code);
    if (!lvgl_port_lock(0)) return;
    msg_show("Pairing code", body, 90000);
    lvgl_port_unlock();
}

void ui_show_message(const char *title, const char *body, uint32_t hide_ms)
{
    if (!lvgl_port_lock(0)) return;
    msg_show(title, body, hide_ms);
    lvgl_port_unlock();
}

void ui_hide_message(void)
{
    if (!lvgl_port_lock(0)) return;
    if (s_msg_timer) {
        lv_timer_delete(s_msg_timer);
        s_msg_timer = NULL;
    }
    lv_obj_add_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
    lvgl_port_unlock();
}

void ui_init(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

    lv_obj_t *tv = lv_tileview_create(scr);
    lv_obj_set_style_bg_color(tv, lv_color_black(), 0);
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *nav_tile   = lv_tileview_add_tile(tv, 0, 0, LV_DIR_RIGHT);
    lv_obj_t *music_tile = lv_tileview_add_tile(tv, 1, 0, LV_DIR_LEFT | LV_DIR_RIGHT);
    lv_obj_t *garage_tile = lv_tileview_add_tile(tv, 2, 0, LV_DIR_LEFT);

    build_nav_tile(nav_tile);
    build_music_tile(music_tile);
    build_garage_tile(garage_tile);

    /* Connection indicator lives on the screen layer so it shows on both tiles. */
    s_status = make_label(lv_layer_top(), &lv_font_montserrat_20, lv_color_hex(0xFF4040),
                          LV_ALIGN_TOP_MID, 0, 36, 0);
    lv_label_set_text(s_status, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_pad_all(s_status, 16, 0);               /* bigger touch target */
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_status, status_press_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_status, status_press_cb, LV_EVENT_RELEASED, NULL);
    msg_build();
}

void ui_set_connected(bool connected)
{
    if (!lvgl_port_lock(0)) return;
    lv_obj_set_style_text_color(s_status,
        connected ? lv_color_hex(0x40A0FF) : lv_color_hex(0xFF4040), 0);
    lvgl_port_unlock();
}

void ui_update_nav(const nav_state_t *nav)
{
    if (!lvgl_port_lock(0)) return;
    lv_label_set_text(s_arrow, ARROW_SYM[nav->arrow < ARROW_COUNT ? nav->arrow : 0]);
    lv_label_set_text(s_dist, nav->dist);
    /* A new instruction (e.g. a turn coming up) wakes a dimmed screen. */
    static char s_last_maneuver[64];
    if (strncmp(nav->maneuver, s_last_maneuver, sizeof s_last_maneuver) != 0) {
        strlcpy(s_last_maneuver, nav->maneuver, sizeof s_last_maneuver);
        lv_display_trigger_activity(NULL);
    }
    lv_label_set_text(s_maneuver, nav->maneuver);
    lv_label_set_text(s_street, nav->street);

    char footer[48];
    snprintf(footer, sizeof footer, "%s   %s", nav->eta, nav->remaining);
    lv_label_set_text(s_footer, footer);
    lvgl_port_unlock();
}

void ui_update_music(const music_state_t *m)
{
    if (!lvgl_port_lock(0)) return;
    lv_label_set_text(s_title, m->title[0] ? m->title : "Nothing playing");
    lv_label_set_text(s_artist, m->artist);
    lv_label_set_text(s_play_lbl, m->playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);

    lv_bar_set_range(s_bar, 0, m->dur_s ? (int32_t)m->dur_s : 1);
    lv_bar_set_value(s_bar, (int32_t)(m->pos_s > m->dur_s ? m->dur_s : m->pos_s), LV_ANIM_OFF);

    /* Clamp so the string is bounded (99:59 max) and the buffer can never truncate. */
    unsigned pos = m->pos_s > 5999 ? 5999 : m->pos_s;
    unsigned dur = m->dur_s > 5999 ? 5999 : m->dur_s;
    char t[48];
    if (dur > 0) {
        snprintf(t, sizeof t, "%u:%02u / %u:%02u",
                 pos / 60, pos % 60, dur / 60, dur % 60);
    } else {   /* live radio / unknown length */
        snprintf(t, sizeof t, "%u:%02u", pos / 60, pos % 60);
    }
    lv_label_set_text(s_time, t);
    lvgl_port_unlock();
}

void ui_icon_chunk(const uint8_t *d, size_t len)
{
    if (len == 1 && d[0] == 0xFF) {                       /* clear -> back to symbol arrow */
        if (!lvgl_port_lock(0)) return;
        lv_obj_add_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_arrow, LV_OBJ_FLAG_HIDDEN);
        lvgl_port_unlock();
        return;
    }
    if (len < 3) return;

    const uint8_t idx = d[0], count = d[1];
    const size_t off = (size_t)idx * ICON_CHUNK;
    const size_t n = len - 2;
    if (count == 0 || idx >= count || n > ICON_CHUNK || off + n > ICON_BYTES) return;

    memcpy(s_icon_stage + off, d + 2, n);
    if (idx != count - 1) return;                         /* wait for the last chunk */

    if (!lvgl_port_lock(0)) return;
    memcpy(s_icon_buf, s_icon_stage, ICON_BYTES);
    lv_image_set_src(s_icon, &s_icon_dsc);   /* re-apply source so any cached decode is refreshed */
    lv_obj_invalidate(s_icon);
    lv_obj_remove_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_arrow, LV_OBJ_FLAG_HIDDEN);
    lvgl_port_unlock();
}

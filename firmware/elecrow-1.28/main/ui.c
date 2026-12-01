#include "ui.h"
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "esp_lvgl_port.h"
#include "ble_service.h"

/* 240x240 round panel. Everything is placed relative to the centre, and each row is
 * kept narrower than the circle is wide at that height (width = 2*sqrt(120^2 - y^2)). */

static lv_obj_t *s_tv, *s_nav_tile, *s_music_tile, *s_garage_tile;
static lv_obj_t *s_status;
static lv_obj_t *s_arrow, *s_dist, *s_maneuver, *s_footer;
static lv_obj_t *s_title, *s_artist, *s_bar, *s_time, *s_play_lbl;
static bool s_playing;

/* Maneuver icon from the phone: 64x64 alpha mask drawn in white, scaled to 72 px. */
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
        /* Fixed one-line box: text that doesn't fit ends in "..." instead of wrapping. */
        lv_obj_set_size(l, width, lv_font_get_line_height(font));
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
                             int32_t x, int32_t y, int32_t size, const lv_font_t *font,
                             lv_obj_t **label_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_align(b, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x2A2A2A), 0);
    lv_obj_add_event_cb(b, cmd_cb, LV_EVENT_CLICKED, (void *)cmd);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_center(l);
    if (label_out) *label_out = l;
    return b;
}

static void build_nav_tile(lv_obj_t *t)
{
    const lv_color_t white = lv_color_white();
    const lv_color_t grey  = lv_color_hex(0xA0A0A0);

    s_arrow    = make_label(t, &lv_font_montserrat_48, white, LV_ALIGN_CENTER, 0, -56, 0);

    s_icon_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
    s_icon_dsc.header.cf     = LV_COLOR_FORMAT_A8;
    s_icon_dsc.header.w      = ICON_W;
    s_icon_dsc.header.h      = ICON_H;
    s_icon_dsc.header.stride = ICON_W;
    s_icon_dsc.data_size     = ICON_BYTES;
    s_icon_dsc.data          = s_icon_buf;

    s_icon = lv_image_create(t);
    lv_image_set_src(s_icon, &s_icon_dsc);
    lv_image_set_scale(s_icon, 288);                       /* 256 = 100% -> 72 px */
    lv_obj_set_style_image_recolor(s_icon, white, 0);
    lv_obj_set_style_image_recolor_opa(s_icon, LV_OPA_COVER, 0);
    lv_obj_align(s_icon, LV_ALIGN_CENTER, 0, -56);
    lv_obj_add_flag(s_icon, LV_OBJ_FLAG_HIDDEN);
    s_dist     = make_label(t, &lv_font_montserrat_48, white, LV_ALIGN_CENTER, 0, 8, 216);
    /* One line of text under the distance: the street when the phone sends one,
     * otherwise the instruction itself (the icon above already shows the turn). */
    s_maneuver = make_label(t, &lv_font_montserrat_20, white, LV_ALIGN_CENTER, 0, 52, 200);
    s_footer   = make_label(t, &lv_font_montserrat_16, grey,  LV_ALIGN_CENTER, 0, 82, 150);

    lv_label_set_text(s_maneuver, "Waiting for phone");
}

static void build_music_tile(lv_obj_t *t)
{
    const lv_color_t white = lv_color_white();
    const lv_color_t grey  = lv_color_hex(0xA0A0A0);

    s_title  = make_label(t, &lv_font_montserrat_20, white, LV_ALIGN_CENTER, 0, -64, 184);
    s_artist = make_label(t, &lv_font_montserrat_16, grey,  LV_ALIGN_CENTER, 0, -40, 200);

    s_bar = lv_bar_create(t);
    lv_obj_set_size(s_bar, 160, 6);
    lv_obj_align(s_bar, LV_ALIGN_CENTER, 0, -20);
    lv_bar_set_range(s_bar, 0, 100);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x404040), 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, 0);

    s_time = make_label(t, &lv_font_montserrat_14, grey, LV_ALIGN_CENTER, 0, -3, 0);

    /* Touch buttons are a backup on this board: the knob does the same job with gloves on. */
    make_button(t, LV_SYMBOL_PREV, "prev",       -66, 50, 52, &lv_font_montserrat_24, NULL);
    make_button(t, LV_SYMBOL_PLAY, "play_pause",   0, 50, 64, &lv_font_montserrat_32, &s_play_lbl);
    make_button(t, LV_SYMBOL_NEXT, "next",        66, 50, 52, &lv_font_montserrat_24, NULL);

    lv_label_set_text(s_title, "Nothing playing");
}

/* ---- garage door: asks the phone to press the door button in the myQ app ---- */
#define GARAGE_ARM_MS      3000     /* second push must come within this time   */
#define GARAGE_STATUS_MS   10000    /* status text clears itself after this     */

static lv_obj_t *s_garage_btn, *s_garage_hint, *s_garage_status;
static lv_timer_t *s_garage_arm_timer, *s_garage_status_timer;
static bool s_garage_armed;

static void garage_set_armed(bool armed)
{
    s_garage_armed = armed;
    lv_obj_set_style_bg_color(s_garage_btn, lv_color_hex(armed ? 0xE08000 : 0x2A2A2A), 0);
    lv_label_set_text(s_garage_hint, armed ? "Push again" : "Push for door");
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

/* caller must be in the LVGL task */
static void garage_show_status(const char *text)
{
    lv_label_set_text(s_garage_status, text);
    if (s_garage_status_timer) lv_timer_delete(s_garage_status_timer);
    s_garage_status_timer = lv_timer_create(garage_status_clear_cb, GARAGE_STATUS_MS, NULL);
    lv_timer_set_repeat_count(s_garage_status_timer, 1);
}

/* One push arms the button, a second push within GARAGE_ARM_MS sends the command,
 * so a bump can't move the door. Same rule for the knob and for a tap on the button. */
static void garage_press(void)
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

static void garage_btn_cb(lv_event_t *e)
{
    garage_press();
}

static void build_garage_tile(lv_obj_t *t)
{
    const lv_color_t grey = lv_color_hex(0xA0A0A0);

    lv_obj_t *title = make_label(t, &lv_font_montserrat_16, grey, LV_ALIGN_CENTER, 0, -82, 0);
    lv_label_set_text(title, "GARAGE");

    s_garage_btn = lv_button_create(t);
    lv_obj_set_size(s_garage_btn, 104, 104);
    lv_obj_align(s_garage_btn, LV_ALIGN_CENTER, 0, -14);
    lv_obj_set_style_radius(s_garage_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_garage_btn, lv_color_hex(0x2A2A2A), 0);
    lv_obj_add_event_cb(s_garage_btn, garage_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *sym = lv_label_create(s_garage_btn);
    lv_label_set_text(sym, LV_SYMBOL_HOME);
    lv_obj_set_style_text_font(sym, &lv_font_montserrat_48, 0);
    lv_obj_center(sym);

    s_garage_hint   = make_label(t, &lv_font_montserrat_20, lv_color_white(), LV_ALIGN_CENTER, 0, 56, 196);
    s_garage_status = make_label(t, &lv_font_montserrat_14, grey, LV_ALIGN_CENTER, 0, 82, 160);
    lv_label_set_text(s_garage_hint, "Push for door");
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
    lv_obj_set_size(s_msg, 204, 116);
    lv_obj_center(s_msg);
    lv_obj_remove_flag(s_msg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s_msg, 6, 0);
    lv_obj_set_style_bg_color(s_msg, lv_color_hex(0x202020), 0);
    lv_obj_set_style_border_color(s_msg, lv_color_hex(0x40A0FF), 0);
    lv_obj_set_style_border_width(s_msg, 3, 0);
    lv_obj_set_style_radius(s_msg, 20, 0);
    s_msg_title = make_label(s_msg, &lv_font_montserrat_16, lv_color_hex(0xA0A0A0),
                             LV_ALIGN_TOP_MID, 0, 6, 0);
    s_msg_body = make_label(s_msg, &lv_font_montserrat_40, lv_color_white(),
                            LV_ALIGN_CENTER, 0, 12, 0);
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

/* ---- knob feedback: a symbol flashed in the middle of the screen ---- */
static lv_obj_t *s_toast, *s_toast_lbl;
static lv_timer_t *s_toast_timer;

static void toast_build(void)
{
    s_toast = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_toast, 84, 84);
    lv_obj_center(s_toast);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_toast, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_toast, 3, 0);
    s_toast_lbl = make_label(s_toast, &lv_font_montserrat_32, lv_color_white(), LV_ALIGN_CENTER, 0, 0, 0);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
}

static void toast_hide_cb(lv_timer_t *t)
{
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    s_toast_timer = NULL;                    /* one-shot timers delete themselves */
}

/* caller must be in the LVGL task */
static void toast_show(const char *symbol, lv_color_t color)
{
    if (!lv_obj_has_flag(s_msg, LV_OBJ_FLAG_HIDDEN)) return;   /* never cover the pairing code */
    lv_label_set_text(s_toast_lbl, symbol);
    lv_obj_set_style_text_color(s_toast_lbl, color, 0);
    lv_obj_set_style_border_color(s_toast, color, 0);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    if (s_toast_timer) lv_timer_delete(s_toast_timer);
    s_toast_timer = lv_timer_create(toast_hide_cb, 700, NULL);
    lv_timer_set_repeat_count(s_toast_timer, 1);
}

/* Sends a command and shows what happened: the action's symbol, or a red Bluetooth
 * symbol when no phone is listening. */
static void knob_cmd(const char *cmd, const char *symbol)
{
    if (ble_service_send_cmd(cmd) == ESP_OK) {
        toast_show(symbol, lv_color_white());
    } else {
        toast_show(LV_SYMBOL_BLUETOOTH, lv_color_hex(0xFF4040));
    }
}

void ui_knob_turn(int steps)
{
    /* One track per turn of the wrist, however many clicks it covered. */
    static uint32_t last;
    static bool have_last;
    if (steps == 0 || (have_last && lv_tick_elaps(last) < 300)) return;
    last = lv_tick_get();
    have_last = true;

    if (steps > 0) knob_cmd("next", LV_SYMBOL_NEXT);
    else           knob_cmd("prev", LV_SYMBOL_PREV);
}

/* Scroll position says which screen is showing, however it got there (knob or swipe). */
static int screen_index(void)
{
    const int32_t w = lv_obj_get_width(s_tv);
    return w > 0 ? (int)((lv_obj_get_scroll_x(s_tv) + w / 2) / w) : 0;
}

void ui_knob_click(void)
{
    if (screen_index() == 2) {
        garage_press();
        return;
    }
    knob_cmd("play_pause", s_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

void ui_knob_hold(void)
{
    lv_obj_t *const tiles[] = { s_nav_tile, s_music_tile, s_garage_tile };
    lv_tileview_set_tile(s_tv, tiles[(screen_index() + 1) % 3], LV_ANIM_ON);
}

void ui_knob_long_hold(void)
{
    ble_service_clear_bonds();
    msg_show("Pairing reset", "Ready", 3000);
}

/* Holding the Bluetooth icon for 3 s also forgets the paired phone. */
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

    s_tv = lv_tileview_create(scr);
    lv_obj_set_style_bg_color(s_tv, lv_color_black(), 0);
    lv_obj_set_scrollbar_mode(s_tv, LV_SCROLLBAR_MODE_OFF);

    s_nav_tile   = lv_tileview_add_tile(s_tv, 0, 0, LV_DIR_RIGHT);
    s_music_tile = lv_tileview_add_tile(s_tv, 1, 0, LV_DIR_LEFT | LV_DIR_RIGHT);
    s_garage_tile = lv_tileview_add_tile(s_tv, 2, 0, LV_DIR_LEFT);

    build_nav_tile(s_nav_tile);
    build_music_tile(s_music_tile);
    build_garage_tile(s_garage_tile);

    /* Connection indicator lives on the screen layer so it shows on both tiles. */
    s_status = make_label(lv_layer_top(), &lv_font_montserrat_14, lv_color_hex(0xFF4040),
                          LV_ALIGN_TOP_MID, 0, -4, 0);
    lv_label_set_text(s_status, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_pad_all(s_status, 12, 0);               /* bigger touch target */
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_status, status_press_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_status, status_press_cb, LV_EVENT_RELEASED, NULL);
    msg_build();
    toast_build();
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
    lv_label_set_text(s_maneuver, nav->street[0] ? nav->street : nav->maneuver);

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
    s_playing = m->playing;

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

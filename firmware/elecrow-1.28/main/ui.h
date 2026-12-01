#pragma once
#include <stddef.h>
#include "protocol.h"

/* Call once after LVGL port + display are up. */
void ui_init(void);

/* These take the LVGL lock internally, so they're safe to call from the BLE task. */
void ui_set_connected(bool connected);
void ui_update_nav(const nav_state_t *nav);
void ui_update_music(const music_state_t *m);

/* Receives one chunk of the maneuver icon (see ICON_* in protocol.h). */
void ui_icon_chunk(const uint8_t *data, size_t len);

/* Pop-up messages on top of everything (pairing code, "pairing reset", ...). */
void ui_show_passkey(uint32_t code);
void ui_show_message(const char *title, const char *body, uint32_t hide_ms);  /* 0 = stay until hidden */
void ui_hide_message(void);

/* Status text from the phone for the garage screen ("Door button pressed", ...). */
void ui_garage_status(const char *text);

/* Knob input. Call these from the LVGL task only (main.c does, from an LVGL timer).
 *   turn      : steps > 0 clockwise -> next track, steps < 0 -> previous track
 *   click     : play / pause; on the garage screen: door button (push twice to confirm)
 *   hold      : next screen (nav -> music -> garage -> nav)
 *   long hold : forget the paired phone */
void ui_knob_turn(int steps);
void ui_knob_click(void);
void ui_knob_hold(void);
void ui_knob_long_hold(void);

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

/* Status text from the phone for the garage screen ("Opening door", "Phone locked", ...). */
void ui_garage_status(const char *text);

/* Pop-up messages on top of everything (pairing code, "pairing reset", ...). */
void ui_show_passkey(uint32_t code);
void ui_show_message(const char *title, const char *body, uint32_t hide_ms);  /* 0 = stay until hidden */
void ui_hide_message(void);

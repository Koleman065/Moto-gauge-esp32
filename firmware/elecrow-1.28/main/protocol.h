#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Arrow IDs shared with the Android app. Keep numbering stable. */
typedef enum {
    ARROW_NONE = 0,
    ARROW_STRAIGHT,
    ARROW_LEFT,
    ARROW_RIGHT,
    ARROW_SLIGHT_LEFT,
    ARROW_SLIGHT_RIGHT,
    ARROW_SHARP_LEFT,
    ARROW_SHARP_RIGHT,
    ARROW_UTURN,
    ARROW_ROUNDABOUT,
    ARROW_ARRIVE,
    ARROW_COUNT
} arrow_id_t;

typedef struct {
    char    dist[16];       /* "250 m"          (formatted by phone) */
    char    maneuver[64];   /* "Turn left"                            */
    char    street[64];     /* "onto Main St"                         */
    char    eta[16];        /* "12:45"                                */
    char    remaining[16];  /* "5.2 mi"                               */
    uint8_t arrow;          /* arrow_id_t                             */
} nav_state_t;

typedef struct {
    char     title[64];
    char     artist[64];
    bool     playing;
    uint32_t pos_s;
    uint32_t dur_s;
} music_state_t;

/* Wire format (UTF-8 JSON, one full snapshot per write):
 *   nav   : {"a":3,"d":"250 m","m":"Turn left","s":"onto Main St","eta":"12:45","rem":"5.2 mi"}
 *   music : {"t":"Song","r":"Artist","p":1,"pos":42,"dur":215}
 * Gauge -> phone (notify, plain ASCII):
 *   "play_pause" | "next" | "prev" | "vol_up" | "vol_down" | "garage"
 *
 * Garage door: "garage" asks the phone to press the door button in the myQ app. The phone
 * reports progress as short status text, written to the nav characteristic:
 *   {"g":"Door button pressed"}
 */
/* Maneuver icon (characteristic ...0005): 64x64 8-bit alpha mask, sent in chunks.
 *   packet = [chunk_index, chunk_count, data...]   (up to ICON_CHUNK data bytes, in order)
 *   a single byte 0xFF clears the icon and falls back to the symbol arrow.
 * The image is applied when the last chunk arrives. */
#define ICON_W      64
#define ICON_H      64
#define ICON_BYTES  (ICON_W * ICON_H)
#define ICON_CHUNK  240

bool proto_parse_nav(const char *json, nav_state_t *out);
bool proto_parse_music(const char *json, music_state_t *out);
/* True (and fills out) only for a garage status message, i.e. an object with a string "g". */
bool proto_parse_garage(const char *json, char *out, size_t out_len);

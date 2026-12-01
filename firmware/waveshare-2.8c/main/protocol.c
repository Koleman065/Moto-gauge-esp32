#include "protocol.h"
#include <string.h>
#include "cJSON.h"

static void copy_str(char *dst, size_t n, const cJSON *item)
{
    if (cJSON_IsString(item) && item->valuestring) {
        strlcpy(dst, item->valuestring, n);
    } else {
        dst[0] = '\0';
    }
}

static uint32_t get_u32(const cJSON *root, const char *key)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsNumber(it) && it->valuedouble > 0) {
        return (uint32_t)it->valuedouble;
    }
    return 0;
}

bool proto_parse_nav(const char *json, nav_state_t *out)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;

    memset(out, 0, sizeof(*out));
    copy_str(out->dist,      sizeof out->dist,      cJSON_GetObjectItemCaseSensitive(root, "d"));
    copy_str(out->maneuver,  sizeof out->maneuver,  cJSON_GetObjectItemCaseSensitive(root, "m"));
    copy_str(out->street,    sizeof out->street,    cJSON_GetObjectItemCaseSensitive(root, "s"));
    copy_str(out->eta,       sizeof out->eta,       cJSON_GetObjectItemCaseSensitive(root, "eta"));
    copy_str(out->remaining, sizeof out->remaining, cJSON_GetObjectItemCaseSensitive(root, "rem"));

    uint32_t a = get_u32(root, "a");
    out->arrow = (a < ARROW_COUNT) ? (uint8_t)a : ARROW_NONE;

    cJSON_Delete(root);
    return true;
}

bool proto_parse_music(const char *json, music_state_t *out)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;

    memset(out, 0, sizeof(*out));
    copy_str(out->title,  sizeof out->title,  cJSON_GetObjectItemCaseSensitive(root, "t"));
    copy_str(out->artist, sizeof out->artist, cJSON_GetObjectItemCaseSensitive(root, "r"));
    out->playing = get_u32(root, "p") != 0;
    out->pos_s   = get_u32(root, "pos");
    out->dur_s   = get_u32(root, "dur");

    cJSON_Delete(root);
    return true;
}

bool proto_parse_garage(const char *json, char *out, size_t out_len)
{
    if (!strstr(json, "\"g\"")) return false;       /* cheap skip for ordinary nav updates */

    cJSON *root = cJSON_Parse(json);
    if (!root) return false;

    const cJSON *g = cJSON_GetObjectItemCaseSensitive(root, "g");
    const bool ok = cJSON_IsString(g) && g->valuestring;
    if (ok) strlcpy(out, g->valuestring, out_len);

    cJSON_Delete(root);
    return ok;
}

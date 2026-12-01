#include "ble_service.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_random.h"
#include "nvs_flash.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "store/config/ble_store_config.h"

/* Not declared in any ESP-IDF header; implemented by the NimBLE NVS store (see IDF examples). */
void ble_store_config_init(void);

#include "protocol.h"
#include "ui.h"

static const char *TAG = "ble";

#define DEVICE_NAME   "MotoGauge"
#define MAX_PAYLOAD   512

/* Set to 1 once bring-up is done: forces encrypted (bonded) links for writes. */
#define MOTO_REQUIRE_ENC 1

/* 128-bit UUIDs (written little-endian by the macro):
 *   service : 4d4f544f-0001-4e6f-8a11-6d6f746f6761
 *   nav     : 4d4f544f-0002-4e6f-8a11-6d6f746f6761   (write)
 *   music   : 4d4f544f-0003-4e6f-8a11-6d6f746f6761   (write)
 *   cmd     : 4d4f544f-0004-4e6f-8a11-6d6f746f6761   (notify)
 */
#define MOTO_UUID128(n) BLE_UUID128_INIT(0x61,0x67,0x6f,0x74,0x6f,0x6d,0x11,0x8a, \
                                         0x6f,0x4e,(n),0x00,0x4f,0x54,0x4f,0x4d)

static const ble_uuid128_t svc_uuid   = MOTO_UUID128(0x01);
static const ble_uuid128_t nav_uuid   = MOTO_UUID128(0x02);
static const ble_uuid128_t music_uuid = MOTO_UUID128(0x03);
static const ble_uuid128_t cmd_uuid   = MOTO_UUID128(0x04);
static const ble_uuid128_t icon_uuid  = MOTO_UUID128(0x05);

enum { CHR_NAV = 1, CHR_MUSIC = 2, CHR_CMD = 3, CHR_ICON = 4 };

static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_cmd_handle;
static bool     s_cmd_subscribed;
static uint8_t  s_own_addr_type;
static bool     s_boot_reported;

static const char *reset_reason_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXT";
    case ESP_RST_SW:        return "SW";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    default:                return "OTHER";
    }
}

#if MOTO_REQUIRE_ENC
#define WRITE_FLAGS (BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC)
#else
#define WRITE_FLAGS (BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP)
#endif

static void advertise(void);

static int chr_access(uint16_t conn_handle, uint16_t attr_handle,
                      struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (OS_MBUF_PKTLEN(ctxt->om) > MAX_PAYLOAD) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    char buf[MAX_PAYLOAD + 1];
    uint16_t len = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, MAX_PAYLOAD, &len) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    buf[len] = '\0';

    switch ((intptr_t)arg) {
    case CHR_NAV: {
        char garage[48];
        if (proto_parse_garage(buf, garage, sizeof garage)) {
            ui_garage_status(garage);
            break;
        }
        nav_state_t nav;
        if (!proto_parse_nav(buf, &nav)) {
            ESP_LOGW(TAG, "bad nav json");
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        ui_update_nav(&nav);
        break;
    }
    case CHR_MUSIC: {
        music_state_t m;
        if (!proto_parse_music(buf, &m)) {
            ESP_LOGW(TAG, "bad music json");
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        ui_update_music(&m);
        break;
    }
    case CHR_ICON:
        ui_icon_chunk((const uint8_t *)buf, len);
        break;
    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
    return 0;
}

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            { .uuid = &nav_uuid.u,   .access_cb = chr_access, .arg = (void *)CHR_NAV,
              .flags = WRITE_FLAGS },
            { .uuid = &music_uuid.u, .access_cb = chr_access, .arg = (void *)CHR_MUSIC,
              .flags = WRITE_FLAGS },
            { .uuid = &icon_uuid.u,  .access_cb = chr_access, .arg = (void *)CHR_ICON,
              .flags = WRITE_FLAGS },
            { .uuid = &cmd_uuid.u,   .access_cb = chr_access, .arg = (void *)CHR_CMD,
              .val_handle = &s_cmd_handle, .flags = BLE_GATT_CHR_F_NOTIFY },
            { 0 },
        },
    },
    { 0 },
};

static bool has_bond(void)
{
    int n = 0;
    return ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &n) == 0 && n > 0;
}

void ble_service_clear_bonds(void)
{
    ble_store_clear();
    ESP_LOGW(TAG, "all bonds cleared");
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
    }
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        ESP_LOGI(TAG, "connect status=%d", event->connect.status);
        if (event->connect.status == 0) {
            s_conn = event->connect.conn_handle;
            ui_set_connected(true);

            /* Phones default to a ~2 s supervision timeout, so one stalled connection
             * event is enough to drop the link. Ask for 6 s and 30-50 ms intervals. */
            struct ble_gap_upd_params up = {
                .itvl_min = 24,                 /* 1.25 ms units -> 30 ms */
                .itvl_max = 40,                 /* -> 50 ms */
                .latency = 0,
                .supervision_timeout = 600,     /* 10 ms units -> 6 s */
                .min_ce_len = 0,
                .max_ce_len = 0,
            };
            int urc = ble_gap_update_params(event->connect.conn_handle, &up);
            ESP_LOGI(TAG, "conn param update request rc=%d", urc);
        } else {
            advertise();
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnect reason=%d", event->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_cmd_subscribed = false;
        ui_set_connected(false);
        ui_hide_message();
        advertise();
        break;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_cmd_handle) {
            s_cmd_subscribed = event->subscribe.cur_notify;
            ESP_LOGI(TAG, "cmd notify %s", s_cmd_subscribed ? "on" : "off");

            /* Tell the phone once per boot why we restarted, so a reboot (brownout, crash,
             * watchdog) can be told apart from a plain radio drop in the app's log. */
            if (s_cmd_subscribed && !s_boot_reported) {
                char msg[32];
                snprintf(msg, sizeof msg, "boot:%s", reset_reason_name(esp_reset_reason()));
                if (ble_service_send_cmd(msg) == ESP_OK) s_boot_reported = true;
            }
        }
        break;

    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        /* Phone started pairing: show a random 6-digit code on the gauge screen; the
         * phone asks the rider to type it. Once a phone is bonded, other phones are
         * refused (hold the Bluetooth icon for 3 s to reset pairing). */
        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            if (has_bond()) {
                ESP_LOGW(TAG, "pairing refused: a phone is already bonded");
                ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
                return 0;
            }
            struct ble_sm_io pk = { 0 };
            pk.action = BLE_SM_IOACT_DISP;
            pk.passkey = esp_random() % 1000000;
            ui_show_passkey(pk.passkey);
            int prc = ble_sm_inject_io(event->passkey.conn_handle, &pk);
            ESP_LOGI(TAG, "pairing code shown, inject rc=%d", prc);
        }
        return 0;
    }

    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "encryption change status=%d", event->enc_change.status);
        ui_hide_message();
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* Same phone pairing again (e.g. it forgot the bond): drop the old keys and retry. */
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &d) == 0) {
            ble_store_util_delete_peer(&d.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_CONN_UPDATE: {
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(event->conn_update.conn_handle, &d) == 0) {
            ESP_LOGI(TAG, "conn params: interval=%d latency=%d timeout=%d (status %d)",
                     d.conn_itvl, d.conn_latency, d.supervision_timeout,
                     event->conn_update.status);
        }
        break;
    }

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "mtu=%d", event->mtu.value);
        break;

    default:
        break;
    }
    return 0;
}

static void advertise(void)
{
    /* Name goes in the advertisement; the 128-bit service UUID goes in the scan
     * response (both together would exceed the 31-byte limit). */
    struct ble_hs_adv_fields adv = { 0 };
    adv.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv.name = (uint8_t *)DEVICE_NAME;
    adv.name_len = strlen(DEVICE_NAME);
    adv.name_is_complete = 1;

    struct ble_hs_adv_fields rsp = { 0 };
    rsp.uuids128 = (ble_uuid128_t *)&svc_uuid;
    rsp.num_uuids128 = 1;
    rsp.uuids128_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&adv);
    if (rc) { ESP_LOGE(TAG, "adv_set_fields rc=%d", rc); return; }
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc) { ESP_LOGE(TAG, "adv_rsp_set_fields rc=%d", rc); return; }

    struct ble_gap_adv_params params = { 0 };
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc) ESP_LOGE(TAG, "adv_start rc=%d", rc);
    else    ESP_LOGI(TAG, "advertising as %s", DEVICE_NAME);
}

static void on_sync(void)
{
    ESP_ERROR_CHECK(ble_hs_util_ensure_addr(0) ? ESP_FAIL : ESP_OK);
    ESP_ERROR_CHECK(ble_hs_id_infer_auto(0, &s_own_addr_type) ? ESP_FAIL : ESP_OK);
    advertise();
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "host reset, reason=%d", reason);
}

static void host_task(void *param)
{
    nimble_port_run();   /* returns only on nimble_port_stop() */
    nimble_port_freertos_deinit();
}

esp_err_t ble_service_start(void)
{
    ESP_ERROR_CHECK(nimble_port_init());

    ble_hs_cfg.sync_cb  = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;      /* passkey shown on the gauge screen */
    ble_hs_cfg.sm_mitm = 1;                              /* authenticated pairing */
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_our_key_dist   = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_store_config_init();        /* persist bonds in NVS */

    int rc = ble_gatts_count_cfg(gatt_svcs);
    if (rc) return ESP_FAIL;
    rc = ble_gatts_add_svcs(gatt_svcs);
    if (rc) return ESP_FAIL;

    ble_svc_gap_device_name_set(DEVICE_NAME);
    ble_att_set_preferred_mtu(247);

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

esp_err_t ble_service_send_cmd(const char *cmd)
{
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || !s_cmd_subscribed) {
        return ESP_ERR_INVALID_STATE;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(cmd, strlen(cmd));
    if (!om) return ESP_ERR_NO_MEM;

    int rc = ble_gatts_notify_custom(s_conn, s_cmd_handle, om);
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

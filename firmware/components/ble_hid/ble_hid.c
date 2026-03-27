// ble_hid.c — BLE HID keyboard (HOGP) using NimBLE on ESP32-S3
//
// Services: HID (0x1812), Battery (0x180F), Device Information (0x180A)
// HID report: 8-byte boot keyboard (modifier, reserved, 6 keycodes)
// Pairing: "Just Works" (no I/O) with bonding; bond persists in NVS.
// On disconnect: auto-restarts undirected advertising so macOS can reconnect.

#include "ble_hid.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <string.h>

static const char *TAG = "ble_hid";

// ── Forward declaration ───────────────────────────────────────────────────
static void start_advertising(void);

// ── Characteristic argument tags ─────────────────────────────────────────
#define ARG_PROTOCOL_MODE   (void*)0
#define ARG_REPORT_MAP      (void*)1
#define ARG_HID_INFO        (void*)2
#define ARG_HID_CP          (void*)3
#define ARG_INPUT_REPORT    (void*)4
#define ARG_REPORT_REF_DSC  (void*)5
#define ARG_BATTERY_LEVEL   (void*)6
#define ARG_PNP_ID          (void*)7

// ── HID Report Descriptor — standard 8-byte boot keyboard ────────────────
static const uint8_t s_report_map[] = {
    0x05, 0x01,  // Usage Page (Generic Desktop)
    0x09, 0x06,  // Usage (Keyboard)
    0xA1, 0x01,  // Collection (Application)
    // Modifier keys — 8 x 1-bit flags
    0x05, 0x07,  //   Usage Page (Key Codes)
    0x19, 0xE0,  //   Usage Minimum (224) = Left Control
    0x29, 0xE7,  //   Usage Maximum (231) = Right GUI
    0x15, 0x00,  //   Logical Minimum (0)
    0x25, 0x01,  //   Logical Maximum (1)
    0x75, 0x01,  //   Report Size (1 bit)
    0x95, 0x08,  //   Report Count (8)
    0x81, 0x02,  //   Input (Data, Variable, Absolute)
    // Reserved byte
    0x75, 0x08,  //   Report Size (8 bits)
    0x95, 0x01,  //   Report Count (1)
    0x81, 0x01,  //   Input (Constant)
    // Keycodes — 6 x 8-bit array entries
    0x75, 0x08,  //   Report Size (8 bits)
    0x95, 0x06,  //   Report Count (6)
    0x15, 0x00,  //   Logical Minimum (0)
    0x25, 0x73,  //   Logical Maximum (115)
    0x05, 0x07,  //   Usage Page (Key Codes)
    0x19, 0x00,  //   Usage Minimum (0)
    0x29, 0x73,  //   Usage Maximum (115)
    0x81, 0x00,  //   Input (Data, Array)
    0xC0,        // End Collection
};

// ── State ─────────────────────────────────────────────────────────────────
static uint16_t             s_conn_handle   = BLE_HS_CONN_HANDLE_NONE;
static uint16_t             s_report_handle = 0;
static ble_hid_connect_cb_t s_connect_cb    = NULL;
static bool                 s_initialized   = false;
static bool                 s_paused        = false;

// ── GATT access callbacks ─────────────────────────────────────────────────

static int chr_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                         struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle;

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        if (arg == ARG_PROTOCOL_MODE) {
            uint8_t mode = 0x01;  // Report Protocol (not Boot)
            return os_mbuf_append(ctxt->om, &mode, 1) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
        }
        if (arg == ARG_REPORT_MAP) {
            return os_mbuf_append(ctxt->om, s_report_map, sizeof(s_report_map))
                   ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
        }
        if (arg == ARG_HID_INFO) {
            // bcdHID=0x0111 (HID 1.11), bCountryCode=0, Flags=0x02 (NormallyConnectable)
            static const uint8_t info[] = {0x11, 0x01, 0x00, 0x02};
            return os_mbuf_append(ctxt->om, info, sizeof(info)) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
        }
        if (arg == ARG_INPUT_REPORT) {
            uint8_t report[8] = {0};
            return os_mbuf_append(ctxt->om, report, sizeof(report)) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
        }
        if (arg == ARG_BATTERY_LEVEL) {
            uint8_t level = 100;
            return os_mbuf_append(ctxt->om, &level, 1) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
        }
        if (arg == ARG_PNP_ID) {
            // VendorIDSource=USB(0x02), VID=Espressif(0x303A), PID=1, Version=0x0001
            static const uint8_t pnp[] = {0x02, 0x3A, 0x30, 0x01, 0x00, 0x01, 0x00};
            return os_mbuf_append(ctxt->om, pnp, sizeof(pnp)) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
        }
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        // Protocol Mode and HID Control Point — silently accept any write
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static int dsc_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                         struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle;

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_DSC && arg == ARG_REPORT_REF_DSC) {
        // Report Reference: [Report ID=1, Report Type=Input(1)]
        static const uint8_t ref[] = {0x01, 0x01};
        return os_mbuf_append(ctxt->om, ref, sizeof(ref)) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

// ── GATT service table ────────────────────────────────────────────────────

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    // HID Service (0x1812)
    // All characteristics require encryption (BLE_SM_LVL==2 per ble_svc_hid.c).
    // macOS reads Report Map first; READ_ENC triggers ATT_INSUFFICIENT_ENCRYPTION
    // which causes macOS to initiate SC "Just Works" pairing on its own.
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x1812),
        .characteristics = (struct ble_gatt_chr_def[]) {
            // Protocol Mode (0x2A4E)
            {
                .uuid      = BLE_UUID16_DECLARE(0x2A4E),
                .access_cb = chr_access_cb,
                .arg       = ARG_PROTOCOL_MODE,
                .flags     = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP |
                             BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_WRITE_ENC,
            },
            // Report Map (0x2A4B) — first thing macOS reads; READ_ENC forces pairing
            {
                .uuid      = BLE_UUID16_DECLARE(0x2A4B),
                .access_cb = chr_access_cb,
                .arg       = ARG_REPORT_MAP,
                .flags     = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC,
            },
            // HID Information (0x2A4A)
            {
                .uuid      = BLE_UUID16_DECLARE(0x2A4A),
                .access_cb = chr_access_cb,
                .arg       = ARG_HID_INFO,
                .flags     = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC,
            },
            // HID Control Point (0x2A4C)
            {
                .uuid      = BLE_UUID16_DECLARE(0x2A4C),
                .access_cb = chr_access_cb,
                .arg       = ARG_HID_CP,
                .flags     = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC,
            },
            // Input Report (0x2A4D) — keyboard key report
            {
                .uuid        = BLE_UUID16_DECLARE(0x2A4D),
                .access_cb   = chr_access_cb,
                .arg         = ARG_INPUT_REPORT,
                .val_handle  = &s_report_handle,
                .flags       = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY |
                               BLE_GATT_CHR_F_WRITE |
                               BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_WRITE_ENC,
                .descriptors = (struct ble_gatt_dsc_def[]) {
                    {
                        // Report Reference (0x2908): [ID=1, Type=Input]
                        .uuid      = BLE_UUID16_DECLARE(0x2908),
                        .att_flags = BLE_ATT_F_READ,
                        .access_cb = dsc_access_cb,
                        .arg       = ARG_REPORT_REF_DSC,
                    },
                    { 0 }
                },
            },
            { 0 }
        },
    },
    // Battery Service (0x180F)
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x180F),
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid      = BLE_UUID16_DECLARE(0x2A19),  // Battery Level
                .access_cb = chr_access_cb,
                .arg       = ARG_BATTERY_LEVEL,
                .flags     = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 }
        },
    },
    // Device Information Service (0x180A)
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x180A),
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid      = BLE_UUID16_DECLARE(0x2A50),  // PnP ID
                .access_cb = chr_access_cb,
                .arg       = ARG_PNP_ID,
                .flags     = BLE_GATT_CHR_F_READ,
            },
            { 0 }
        },
    },
    { 0 }
};

// ── GAP event handler ─────────────────────────────────────────────────────

static int gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            ESP_LOGI(TAG, "LE connected, conn=%d — waiting for macOS to initiate security", s_conn_handle);
            // Do NOT call security_initiate() here. macOS will initiate pairing
            // on its own when it tries to read the encrypted Input Report
            // characteristic and receives ATT_ERR_INSUFFICIENT_ENCRYPTION.
        } else {
            ESP_LOGW(TAG, "connect failed status=%d, restarting adv", event->connect.status);
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            start_advertising();
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected, reason=%d", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        if (s_connect_cb) s_connect_cb(false);
        start_advertising();  // re-advertise so macOS can reconnect
        break;

    case BLE_GAP_EVENT_ENC_CHANGE:
        // Encryption established — HID reports can now be sent.
        // Signal connected only here, not on raw LE connect.
        if (event->enc_change.status == 0) {
            ESP_LOGI(TAG, "encrypted — HID ready, conn=%d", event->enc_change.conn_handle);
            if (s_connect_cb) s_connect_cb(true);
        } else {
            ESP_LOGW(TAG, "encryption failed status=%d", event->enc_change.status);
            // Disconnect and re-advertise; macOS will retry
            ble_gap_terminate(s_conn_handle, BLE_ERR_AUTH_FAIL);
        }
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:
        // macOS wrote the CCCD to subscribe to Input Report notifications.
        // Now initiate security — this is the correct trigger point:
        // connection is established + service discovery done + macOS is ready.
        if (event->subscribe.cur_notify && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            ESP_LOGI(TAG, "CCCD subscribed — initiating security, conn=%d", s_conn_handle);
            ble_gap_security_initiate(s_conn_handle);
        }
        break;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // Already bonded — delete the old bond and allow re-pair
        struct ble_gap_conn_desc desc;
        ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_PASSKEY_ACTION:
        // No I/O capability — nothing to do
        break;

    default:
        break;
    }
    return 0;
}

// ── GAP advertising ───────────────────────────────────────────────────────

static void start_advertising(void)
{
    if (s_paused) return;

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));

    fields.flags                 = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl            = BLE_HS_ADV_TX_PWR_LVL_AUTO;

    // HID keyboard appearance (0x03C1)
    fields.appearance            = 0x03C1;
    fields.appearance_is_present = 1;

    // Device name in advertising packet
    static const char *dev_name = "Memento Deck";
    fields.name             = (const uint8_t *)dev_name;
    fields.name_len         = (uint8_t)strlen(dev_name);
    fields.name_is_complete = 1;

    // Include HID service UUID so macOS recognises it as a HID device
    static const ble_uuid16_t hid_uuid = BLE_UUID16_INIT(0x1812);
    fields.uuids16             = &hid_uuid;
    fields.num_uuids16         = 1;
    fields.uuids16_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv_set_fields failed: %d", rc);
        return;
    }

    struct ble_gap_adv_params adv_params;
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min  = BLE_GAP_ADV_ITVL_MS(20);
    adv_params.itvl_max  = BLE_GAP_ADV_ITVL_MS(30);

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER,
                           &adv_params, gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "adv_start failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "advertising as \"%s\"", dev_name);
    }
}

// ── NimBLE host sync callback ─────────────────────────────────────────────

static void ble_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);  // prefer public address
    if (rc != 0) {
        ESP_LOGE(TAG, "ensure_addr failed: %d", rc);
        return;
    }
    ESP_LOGI(TAG, "BLE stack synced, starting advertising");
    start_advertising();
}

static void ble_on_reset(int reason)
{
    ESP_LOGW(TAG, "BLE stack reset, reason=%d", reason);
}

// ── NimBLE host task ──────────────────────────────────────────────────────

static void ble_host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "BLE host task started");
    nimble_port_run();          // blocks until nimble_port_stop()
    nimble_port_freertos_deinit();
}

// ── Public API ────────────────────────────────────────────────────────────

void ble_hid_init(void)
{
    if (s_initialized) {
        ble_hid_resume();
        return;
    }

    ESP_LOGI(TAG, "initializing BLE HID keyboard");

    esp_err_t rc = nimble_port_init();
    if (rc != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %d", rc);
        return;
    }

    // Security: Secure Connections "Just Works" bonding, no MITM, no I/O.
    // Do NOT call security_initiate() from peripheral — let macOS initiate.
    // macOS initiates pairing when it hits BLE_GATT_CHR_F_READ_ENC on Input Report.
    ble_hs_cfg.reset_cb          = ble_on_reset;
    ble_hs_cfg.sync_cb           = ble_on_sync;
    ble_hs_cfg.store_status_cb   = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap         = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding        = 1;
    ble_hs_cfg.sm_sc             = 1;   // LE Secure Connections — macOS prefers this
    ble_hs_cfg.sm_our_key_dist   |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    // Init built-in GAP and GATT services first
    ble_svc_gap_init();
    ble_svc_gatt_init();

    // Set device name (must be after ble_svc_gap_init)
    ble_svc_gap_device_name_set("Memento Deck");

    // Register HID + Battery + Device Information services
    int grc = ble_gatts_count_cfg(s_gatt_svcs);
    if (grc != 0) {
        ESP_LOGE(TAG, "gatts_count_cfg failed: %d", grc);
        return;
    }
    grc = ble_gatts_add_svcs(s_gatt_svcs);
    if (grc != 0) {
        ESP_LOGE(TAG, "gatts_add_svcs failed: %d", grc);
        return;
    }

    s_initialized = true;
    s_paused      = false;

    // Start NimBLE host task (pinned to core 0 via sdkconfig)
    nimble_port_freertos_init(ble_host_task);
    ESP_LOGI(TAG, "NimBLE host task launched");
}

void ble_hid_pause(void)
{
    s_paused = true;
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    ESP_LOGI(TAG, "BLE HID paused");
}

void ble_hid_resume(void)
{
    s_paused = false;
    if (!ble_gap_adv_active() && s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        start_advertising();
    }
    ESP_LOGI(TAG, "BLE HID resumed");
}

bool ble_hid_is_connected(void)
{
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE;
}

bool ble_hid_is_bonded(void)
{
    if (!s_initialized) return false;
    int count = 0;
    ble_store_util_count(BLE_STORE_OBJ_TYPE_OUR_SEC, &count);
    return count > 0;
}

void ble_hid_clear_bonds(void)
{
    ble_store_clear();
    ESP_LOGI(TAG, "all BLE bonds cleared");
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }
    ble_hid_resume();
}

void ble_hid_set_connect_cb(ble_hid_connect_cb_t cb)
{
    s_connect_cb = cb;
}

void ble_hid_send_key(uint8_t modifier, uint8_t keycode)
{
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || s_report_handle == 0) return;

    uint8_t report[8] = {modifier, 0, keycode, 0, 0, 0, 0, 0};
    struct os_mbuf *om = ble_hs_mbuf_from_flat(report, sizeof(report));
    if (!om) {
        ESP_LOGE(TAG, "send_key: out of mbufs");
        return;
    }
    int rc = ble_gatts_notify_custom(s_conn_handle, s_report_handle, om);
    if (rc != 0) {
        ESP_LOGW(TAG, "notify_custom failed: %d", rc);
    }
}

void ble_hid_send_release(void)
{
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || s_report_handle == 0) return;

    uint8_t report[8] = {0};
    struct os_mbuf *om = ble_hs_mbuf_from_flat(report, sizeof(report));
    if (!om) return;
    ble_gatts_notify_custom(s_conn_handle, s_report_handle, om);
}

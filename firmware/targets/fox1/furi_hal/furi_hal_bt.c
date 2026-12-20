#include <furi.h>
#include <furi_hal_bt.h>

#include <string.h>

#include "esp_random.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "nvs.h"
#include "services/gatt/ble_svc_gatt.h"

/* Bonds are kept in NVS by NimBLE's store (CONFIG_BT_NIMBLE_NVS_PERSIST). */
void ble_store_config_init(void);

#define TAG "FuriHalBt"

#define BT_NAME_MAX 24
#define BT_RX_CHUNK_MAX 512
#define BT_TX_RETRY_MS 10
#define BT_TX_RETRIES 200

/* Advertising: quick for half a minute after start or a lost link, when the
 * phone is most likely looking, then slow, because it is most of the power
 * an idle board uses. Intervals in 0.625 ms units, from Apple's list. */
#define BT_ADV_FAST_MS 30000
#define BT_ADV_FAST_MIN 32 /* 20 ms */
#define BT_ADV_FAST_MAX 48 /* 30 ms */
#define BT_ADV_SLOW 668 /* 417.5 ms */

/* One notification of 244 bytes (the 247-byte MTU) in one radio packet. */
#define BT_DATA_LEN_OCTETS 251
#define BT_DATA_LEN_TIME_US 2120

/* Connection timing, within Apple's accessory guidelines so iPhones accept it.
 * Fast while an app is open: 15 ms, no skipped events. Idle: 30 to 60 ms, and
 * the board may sleep through 4 events in a row when it has nothing to send. */
static const struct ble_gap_upd_params link_fast = {
    .itvl_min = 12, /* 1.25 ms units */
    .itvl_max = 12,
    .latency = 0,
    .supervision_timeout = 400, /* 10 ms units: 4 s */
};
static const struct ble_gap_upd_params link_idle = {
    .itvl_min = 24,
    .itvl_max = 48,
    .latency = 4,
    .supervision_timeout = 500,
};

/* 6e400001-b5a3-f393-e0a9-e50e24dcca9e and friends (Nordic UART layout), little endian.
 * The app has the same values in lib/transport/ble_transport.dart. */
static const ble_uuid128_t serial_service_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t serial_rx_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t serial_tx_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static char device_name[BT_NAME_MAX + 1] = "Fox One";
static uint8_t own_address_type;
static uint16_t connection = BLE_HS_CONN_HANDLE_NONE;
static uint16_t tx_value_handle;
static volatile bool notify_enabled;
static volatile bool link_secure; /* encrypted with a key from passkey pairing */
static volatile bool link_up; /* what the bt service was last told */
static volatile bool link_fast_wanted;
static volatile bool link_update_again; /* the wish changed while an update was running */
static uint32_t passkey;

static FuriHalBtSerialRxCallback rx_callback;
static FuriHalBtStatusCallback status_callback;
static void* callback_context;

static void start_advertising(bool fast);

/* Ask the phone for the connection timing that suits what is going on. */
static void request_link_timing(void) {
    const uint16_t handle = connection;
    if(handle == BLE_HS_CONN_HANDLE_NONE || !link_up) {
        return; /* asked for once the link is secure */
    }
    const int rc = ble_gap_update_params(handle, link_fast_wanted ? &link_fast : &link_idle);
    if(rc == BLE_HS_EALREADY) {
        link_update_again = true;
    } else if(rc != 0) {
        FURI_LOG_W(TAG, "connection update: %d", rc);
    }
}

static int serial_rx_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(conn_handle);
    UNUSED(attr_handle);
    UNUSED(arg);
    if(ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    static uint8_t chunk[BT_RX_CHUNK_MAX];
    uint16_t length = 0;
    if(ble_hs_mbuf_to_flat(ctxt->om, chunk, sizeof(chunk), &length) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if(rx_callback && length > 0) {
        rx_callback(chunk, length, callback_context);
    }
    return 0;
}

static int serial_tx_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(conn_handle);
    UNUSED(attr_handle);
    UNUSED(ctxt);
    UNUSED(arg);
    /* Notify only: there is nothing to read or write here. */
    return BLE_ATT_ERR_READ_NOT_PERMITTED;
}

static const struct ble_gatt_svc_def gatt_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &serial_service_uuid.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &serial_rx_uuid.u,
                    .access_cb = serial_rx_access,
                    /* Writes are refused until the link is encrypted and the phone
                     * has proved it knows the pairing code. */
                    .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC |
                             BLE_GATT_CHR_F_WRITE_AUTHEN,
                },
                {
                    .uuid = &serial_tx_uuid.u,
                    .access_cb = serial_tx_access,
                    .val_handle = &tx_value_handle,
                    .flags = BLE_GATT_CHR_F_NOTIFY,
                },
                {0},
            },
    },
    {0},
};

/* The link counts as up only when notifications are on AND it is secure, so
 * nothing is ever sent to, or accepted from, a phone that has not paired. */
static void update_link(void) {
    const bool up = connection != BLE_HS_CONN_HANDLE_NONE && notify_enabled && link_secure;
    if(up != link_up) {
        link_up = up;
        if(status_callback) {
            status_callback(up, callback_context);
        }
        if(up) {
            request_link_timing();
        }
    }
}

static bool connection_is_secure(uint16_t conn_handle) {
    struct ble_gap_conn_desc desc;
    return ble_gap_conn_find(conn_handle, &desc) == 0 && desc.sec_state.encrypted && desc.sec_state.authenticated;
}

static int gap_event(struct ble_gap_event* event, void* arg) {
    UNUSED(arg);
    switch(event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if(event->connect.status == 0) {
            connection = event->connect.conn_handle;
            notify_enabled = false;
            link_secure = false;
            link_update_again = false;
            FURI_LOG_I(TAG, "Connected");
            /* Both are requests: a phone that cannot do them keeps the defaults. */
            ble_gap_set_data_len(connection, BT_DATA_LEN_OCTETS, BT_DATA_LEN_TIME_US);
            ble_gap_set_prefered_le_phy(
                connection, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_CODED_ANY);
        } else {
            start_advertising(true);
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        FURI_LOG_I(TAG, "Disconnected, reason %d", event->disconnect.reason);
        connection = BLE_HS_CONN_HANDLE_NONE;
        notify_enabled = false;
        link_secure = false;
        update_link();
        start_advertising(true);
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if(event->subscribe.attr_handle == tx_value_handle) {
            notify_enabled = event->subscribe.cur_notify;
            link_secure = connection_is_secure(event->subscribe.conn_handle);
            if(notify_enabled && !link_secure) {
                /* Ask the phone to pair (first time) or to encrypt (bonded). */
                ble_gap_security_initiate(event->subscribe.conn_handle);
            }
            update_link();
        }
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        link_secure = event->enc_change.status == 0 && connection_is_secure(event->enc_change.conn_handle);
        FURI_LOG_I(TAG, "Encryption %s", link_secure ? "on" : "failed");
        update_link();
        break;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        /* This device "displays" the code (it is fixed, see furi_hal_bt_get_passkey);
         * the phone asks its user to type it. */
        if(event->passkey.params.action == BLE_SM_IOACT_DISP) {
            struct ble_sm_io io = {.action = BLE_SM_IOACT_DISP, .passkey = passkey};
            ble_sm_inject_io(event->passkey.conn_handle, &io);
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The phone forgot the bond and pairs again: drop ours and let it. */
        struct ble_gap_conn_desc desc;
        if(ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_ADV_COMPLETE:
        /* The fast half minute is over (or advertising was interrupted): carry on slowly. */
        if(connection == BLE_HS_CONN_HANDLE_NONE) {
            start_advertising(false);
        }
        break;
    case BLE_GAP_EVENT_CONN_UPDATE: {
        struct ble_gap_conn_desc desc;
        if(ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0) {
            FURI_LOG_I(
                TAG,
                "Interval %u.%02u ms, latency %u",
                (unsigned)(desc.conn_itvl * 125 / 100),
                (unsigned)(desc.conn_itvl * 125 % 100),
                (unsigned)desc.conn_latency);
        }
        if(link_update_again) {
            link_update_again = false;
            request_link_timing();
        }
        break;
    }
    case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
        FURI_LOG_I(TAG, "PHY %s", event->phy_updated.tx_phy == BLE_GAP_LE_PHY_2M ? "2M" : "1M");
        break;
    case BLE_GAP_EVENT_MTU:
        FURI_LOG_I(TAG, "MTU %d", event->mtu.value);
        break;
    default:
        break;
    }
    return 0;
}

static void start_advertising(bool fast) {
    /* The advertisement carries the service UUID (the app filters on it);
     * the name goes in the scan response because both do not fit in 31 bytes. */
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &serial_service_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if(rc != 0) {
        FURI_LOG_E(TAG, "adv fields: %d", rc);
        return;
    }

    struct ble_hs_adv_fields response = {0};
    response.name = (const uint8_t*)device_name;
    response.name_len = (uint8_t)strlen(device_name);
    response.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&response);
    if(rc != 0) {
        FURI_LOG_E(TAG, "scan response: %d", rc);
        return;
    }

    struct ble_gap_adv_params params = {0};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = fast ? BT_ADV_FAST_MIN : BT_ADV_SLOW;
    params.itvl_max = fast ? BT_ADV_FAST_MAX : BT_ADV_SLOW;
    rc = ble_gap_adv_start(own_address_type, NULL, fast ? BT_ADV_FAST_MS : BLE_HS_FOREVER, &params, gap_event, NULL);
    if(rc != 0 && rc != BLE_HS_EALREADY) {
        FURI_LOG_E(TAG, "adv start: %d", rc);
    }
}

static void on_sync(void) {
    int rc = ble_hs_util_ensure_addr(0);
    furi_check(rc == 0);
    rc = ble_hs_id_infer_auto(0, &own_address_type);
    furi_check(rc == 0);
    start_advertising(true);
    FURI_LOG_I(TAG, "Advertising as \"%s\"", device_name);
}

static void on_reset(int reason) {
    FURI_LOG_W(TAG, "Host reset, reason %d", reason);
}

static void host_task(void* arg) {
    UNUSED(arg);
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void furi_hal_bt_set_callbacks(FuriHalBtSerialRxCallback rx, FuriHalBtStatusCallback status, void* context) {
    rx_callback = rx;
    status_callback = status;
    callback_context = context;
}

/* The pairing code: six random digits made on first boot and kept in NVS. */
static uint32_t load_passkey(void) {
    nvs_handle_t nvs;
    uint32_t value = 0;
    furi_check(nvs_open("fox", NVS_READWRITE, &nvs) == ESP_OK);
    if(nvs_get_u32(nvs, "passkey", &value) != ESP_OK || value > 999999) {
        value = esp_random() % 1000000;
        furi_check(nvs_set_u32(nvs, "passkey", value) == ESP_OK);
        furi_check(nvs_commit(nvs) == ESP_OK);
    }
    nvs_close(nvs);
    return value;
}

uint32_t furi_hal_bt_get_passkey(void) {
    return passkey;
}

void furi_hal_bt_init(const char* name) {
    if(name) {
        strlcpy(device_name, name, sizeof(device_name));
    }
    passkey = load_passkey();
    FURI_LOG_W(TAG, "Bluetooth pairing code: %06lu", (unsigned long)passkey);

    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    /* LE Secure Connections with a passkey, and the keys are kept (bonding). */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();

    ble_svc_gap_init();
    ble_svc_gatt_init();
    furi_check(ble_gatts_count_cfg(gatt_services) == 0);
    furi_check(ble_gatts_add_svcs(gatt_services) == 0);
    furi_check(ble_svc_gap_device_name_set(device_name) == 0);

    nimble_port_freertos_init(host_task);
}

bool furi_hal_bt_is_connected(void) {
    return link_up;
}

void furi_hal_bt_set_fast_link(bool fast) {
    if(fast == link_fast_wanted) {
        return;
    }
    link_fast_wanted = fast;
    request_link_timing();
}

bool furi_hal_bt_serial_tx(const uint8_t* data, size_t length) {
    size_t offset = 0;
    while(offset < length) {
        const uint16_t handle = connection;
        if(handle == BLE_HS_CONN_HANDLE_NONE || !link_up) {
            return false;
        }
        uint16_t mtu = ble_att_mtu(handle);
        if(mtu < 23) {
            mtu = 23;
        }
        size_t chunk = (size_t)mtu - 3;
        if(chunk > length - offset) {
            chunk = length - offset;
        }

        int rc = BLE_HS_ENOMEM;
        for(int attempt = 0; attempt < BT_TX_RETRIES; attempt++) {
            struct os_mbuf* om = ble_hs_mbuf_from_flat(data + offset, (uint16_t)chunk);
            if(om) {
                rc = ble_gatts_notify_custom(handle, tx_value_handle, om);
            } else {
                rc = BLE_HS_ENOMEM;
            }
            if(rc != BLE_HS_ENOMEM && rc != BLE_HS_EBUSY) {
                break;
            }
            /* The controller's buffers are full: let it drain. */
            furi_delay_ms(BT_TX_RETRY_MS);
        }
        if(rc != 0) {
            FURI_LOG_W(TAG, "notify failed: %d", rc);
            return false;
        }
        offset += chunk;
    }
    return true;
}

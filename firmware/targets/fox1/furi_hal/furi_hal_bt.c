#include <furi.h>
#include <furi_hal_bt.h>
#include <furi_hal_power.h>
#include <bt_link/bt_link.h>
#include <hid/hid_report.h>

#include <string.h>

#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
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
#define BT_HID_TX_RETRIES 20
#define BT_DISCONNECT_WAIT_MS 1000

/* The phone and, while an app runs the HID profile, a HID host. */
#define BT_MAX_LINKS CONFIG_BT_NIMBLE_MAX_CONNECTIONS
_Static_assert(BT_MAX_LINKS >= 2, "the HID profile needs a second link: CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2");

/* Advertising: quick for half a minute after start, a lost link or the HID
 * profile starting, when someone is most likely looking, then slow, because
 * it is most of the power an idle board uses. Intervals in 0.625 ms units,
 * from Apple's list. */
#define BT_ADV_FAST_MS 30000
#define BT_ADV_FAST_MIN 32 /* 20 ms */
#define BT_ADV_FAST_MAX 48 /* 30 ms */
#define BT_ADV_SLOW 668 /* 417.5 ms */

/* One notification of 244 bytes (the 247-byte MTU) in one radio packet. */
#define BT_DATA_LEN_OCTETS 251
#define BT_DATA_LEN_TIME_US 2120

/* Connection timing for the phone, within Apple's accessory guidelines so
 * iPhones accept it. Fast while an app is open: 15 ms, no skipped events.
 * Idle: 30 to 60 ms, and the board may sleep through 4 events in a row when
 * it has nothing to send. A HID host picks its own. */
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

/* ---- Links ----
 * A link is Unknown until it shows what it is: the phone subscribes to the
 * serial service's notifications; a HID host subscribes to an input report,
 * or encrypts with a bond Fox One knows to be a HID host's. Everything below
 * runs in the Bluetooth host task (NimBLE's), apps' calls included (see
 * host_call), so it needs no lock; the few values other tasks read are
 * volatile. */

typedef enum {
    LinkRoleUnknown,
    LinkRolePhone,
    LinkRoleHidHost,
} LinkRole;

typedef struct {
    uint16_t handle; /* BLE_HS_CONN_HANDLE_NONE: free */
    LinkRole role;
    bool encrypted;
    bool authenticated; /* the key came from passkey pairing */
    bool serial_notify;
    uint8_t hid_notify; /* bit n: input report n + 1 */
} Link;

static Link links[BT_MAX_LINKS];

static char device_name[BT_NAME_MAX + 1] = "Fox One";
static uint8_t own_address_type;
static uint16_t tx_value_handle;
static volatile uint16_t phone_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile bool link_up; /* what the bt service was last told */
static volatile bool link_fast_wanted;
static volatile bool link_update_again; /* the wish changed while an update was running */
static uint32_t passkey;

static FuriHalBtSerialRxCallback rx_callback;
static FuriHalBtStatusCallback status_callback;
static void* callback_context;

/* HID profile. */
#define HID_INPUT_REPORTS 3 /* keyboard, mouse, consumer: report IDs 1 to 3 */
static volatile bool hid_started;
static volatile bool hid_advertise; /* furi_hal_bt_start/stop_advertising */
static volatile uint16_t hid_handle = BLE_HS_CONN_HANDLE_NONE; /* the HID host's link, once encrypted */
static volatile uint8_t hid_notify; /* that link's subscriptions */
static volatile uint8_t hid_leds;
static uint8_t hid_protocol_mode = 1; /* report protocol */
static uint8_t hid_last_report[HID_INPUT_REPORTS][HID_REPORT_MAX_SIZE];
static uint8_t hid_last_size[HID_INPUT_REPORTS];
static uint16_t hid_input_handles[HID_INPUT_REPORTS];
static char hid_name[BT_NAME_MAX + 1];
static volatile FuriHalBtHidStatus hid_status = FuriHalBtHidStatusOff;
static FuriHalBtHidStatusCallback hid_status_callback;
static void* hid_status_context;
static BtPeerList hid_hosts; /* bonded peers that are HID hosts, kept in NVS */

/* Advertising. */
static BtAdvContent adv_content; /* what the running advertisement offers */
static volatile bool adv_hid; /* adv_content.hid, for other tasks */
static uint32_t adv_fast_until;

static void update_advertising(void);
static void update_hid_status(void);
static int gap_event(struct ble_gap_event* event, void* arg);

/* ---- Calling into the host task ---- */

typedef void (*HostCall)(void* arg);

static TaskHandle_t host_task_handle;
static struct ble_npl_event host_call_event;
static SemaphoreHandle_t host_call_lock;
static SemaphoreHandle_t host_call_done;
static HostCall host_call_fn;
static void* host_call_arg;

static void host_call_handler(struct ble_npl_event* event) {
    UNUSED(event);
    host_call_fn(host_call_arg);
    xSemaphoreGive(host_call_done);
}

/* Run `fn` in the host task, between two Bluetooth events, and wait for it. */
static void host_call(HostCall fn, void* arg) {
    if(xTaskGetCurrentTaskHandle() == host_task_handle) {
        fn(arg);
        return;
    }
    furi_check(host_task_handle);
    xSemaphoreTake(host_call_lock, portMAX_DELAY);
    host_call_fn = fn;
    host_call_arg = arg;
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &host_call_event);
    xSemaphoreTake(host_call_done, portMAX_DELAY);
    xSemaphoreGive(host_call_lock);
}

/* ---- Links ---- */

static Link* link_find(uint16_t handle) {
    for(size_t i = 0; i < BT_MAX_LINKS; i++) {
        if(links[i].handle == handle && handle != BLE_HS_CONN_HANDLE_NONE) {
            return &links[i];
        }
    }
    return NULL;
}

static Link* link_with_role(LinkRole role) {
    for(size_t i = 0; i < BT_MAX_LINKS; i++) {
        if(links[i].handle != BLE_HS_CONN_HANDLE_NONE && links[i].role == role) {
            return &links[i];
        }
    }
    return NULL;
}

static uint8_t link_count(void) {
    uint8_t count = 0;
    for(size_t i = 0; i < BT_MAX_LINKS; i++) {
        count += links[i].handle != BLE_HS_CONN_HANDLE_NONE;
    }
    return count;
}

static bool link_peer(const Link* link, BtPeerAddr* peer) {
    struct ble_gap_conn_desc desc;
    if(ble_gap_conn_find(link->handle, &desc) != 0) {
        return false;
    }
    peer->type = desc.peer_id_addr.type;
    memcpy(peer->val, desc.peer_id_addr.val, sizeof(peer->val));
    return true;
}

/* The bond remembers a subscription to the serial service: that peer runs the Fox One app. */
static bool peer_subscribed_to_serial(const ble_addr_t* peer) {
    struct ble_store_key_cccd key = {.peer_addr = *peer, .chr_val_handle = tx_value_handle, .idx = 0};
    struct ble_store_value_cccd value;
    return ble_store_read_cccd(&key, &value) == 0 && (value.flags & 0x0001) /* the notify bit */;
}

static void link_drop(Link* link, const char* why) {
    FURI_LOG_I(TAG, "Disconnecting link %u: %s", link->handle, why);
    ble_gap_terminate(link->handle, BLE_ERR_REM_USER_CONN_TERM);
}

/* ---- The HID host list, in NVS ---- */

static void hid_hosts_save(void) {
    nvs_handle_t nvs;
    if(nvs_open("fox", NVS_READWRITE, &nvs) != ESP_OK) {
        return;
    }
    nvs_set_blob(nvs, "hidhosts", &hid_hosts, sizeof(hid_hosts));
    nvs_commit(nvs);
    nvs_close(nvs);
}

static void hid_hosts_load(void) {
    bt_peer_list_clear(&hid_hosts);
    nvs_handle_t nvs;
    if(nvs_open("fox", NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    size_t size = sizeof(hid_hosts);
    if(nvs_get_blob(nvs, "hidhosts", &hid_hosts, &size) != ESP_OK || size != sizeof(hid_hosts)) {
        bt_peer_list_clear(&hid_hosts);
    }
    bt_peer_list_validate(&hid_hosts);
    nvs_close(nvs);
}

/* ---- The phone's link ---- */

/* Ask the phone for the connection timing that suits what is going on. */
static void request_link_timing(void) {
    const uint16_t handle = phone_handle;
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

/* The link counts as up only when notifications are on AND it is secure, so
 * nothing is ever sent to, or accepted from, a phone that has not paired. */
static void update_link(void) {
    const Link* phone = link_with_role(LinkRolePhone);
    phone_handle = phone ? phone->handle : BLE_HS_CONN_HANDLE_NONE;
    const bool up = phone && phone->serial_notify && phone->encrypted && phone->authenticated;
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

/* ---- The HID host's link ---- */

static void hid_link_changed(void) {
    const Link* host = link_with_role(LinkRoleHidHost);
    const bool ready = host && host->encrypted && hid_started;
    hid_notify = ready ? host->hid_notify : 0;
    hid_handle = ready ? host->handle : BLE_HS_CONN_HANDLE_NONE;
    if(!ready) {
        hid_leds = 0;
    }
    update_hid_status();
}

/* Keep the bond's identity as a HID host's, once the link is encrypted (before, it may be a private address). */
static void hid_remember(Link* link) {
    BtPeerAddr peer;
    if(link->role == LinkRoleHidHost && link->encrypted && link_peer(link, &peer) &&
       bt_peer_list_add(&hid_hosts, &peer)) {
        hid_hosts_save();
    }
}

/* `link` showed itself to be a HID host. */
static void link_set_hid_host(Link* link) {
    if(link->role == LinkRoleHidHost) {
        return;
    }
    if(link->role == LinkRolePhone) {
        return; /* the phone's own system may look at the HID service: it gets nothing */
    }
    if(link_with_role(LinkRoleHidHost)) {
        link_drop(link, "a second HID host");
        return;
    }
    link->role = LinkRoleHidHost;
    FURI_LOG_I(TAG, "HID host linked");
    hid_remember(link);
    hid_link_changed();
    update_advertising();
}

/* `link` subscribed to the serial service: it runs the Fox One app. */
static void link_set_phone(Link* link) {
    if(link->role == LinkRolePhone) {
        return;
    }
    const Link* phone = link_with_role(LinkRolePhone);
    if(phone) {
        link_drop(link, "a second phone");
        return;
    }
    if(link->role == LinkRoleHidHost) {
        /* It looked like a HID host (its system subscribed first): it is the phone. */
        BtPeerAddr peer;
        if(link_peer(link, &peer) && bt_peer_list_remove(&hid_hosts, &peer)) {
            hid_hosts_save();
        }
        link->hid_notify = 0;
    }
    link->role = LinkRolePhone;
    hid_link_changed();
    update_advertising();
}

static FuriHalBtHidStatus hid_status_now(void) {
    if(!hid_started) {
        return FuriHalBtHidStatusOff;
    }
    if(hid_handle != BLE_HS_CONN_HANDLE_NONE) {
        return FuriHalBtHidStatusConnected;
    }
    return adv_hid ? FuriHalBtHidStatusAdvertising : FuriHalBtHidStatusOff;
}

static void update_hid_status(void) {
    const FuriHalBtHidStatus status = hid_status_now();
    if(status != hid_status) {
        hid_status = status;
        static const char* const names[] = {"off", "advertising", "connected"};
        FURI_LOG_I(TAG, "HID status: %s", names[status]);
        if(hid_status_callback) {
            hid_status_callback(status, hid_status_context);
        }
    }
}

/* ---- The serial service ---- */

static int serial_rx_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(attr_handle);
    UNUSED(arg);
    if(ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if(conn_handle != phone_handle) {
        /* Only the link that subscribed to the replies talks to rpc: a HID
         * host knows the pairing code too, but it is not the phone. */
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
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

/* ---- The HID profile's services (HID over GATT), added while it runs ---- */

#define UUID_SVC_DEVICE_INFO 0x180A
#define UUID_SVC_BATTERY 0x180F
#define UUID_SVC_HID BT_UUID_HID_SERVICE
#define UUID_CHR_MANUFACTURER 0x2A29
#define UUID_CHR_PNP_ID 0x2A50
#define UUID_CHR_BATTERY_LEVEL 0x2A19
#define UUID_CHR_HID_INFO 0x2A4A
#define UUID_CHR_REPORT_MAP 0x2A4B
#define UUID_CHR_HID_CONTROL 0x2A4C
#define UUID_CHR_REPORT 0x2A4D
#define UUID_CHR_PROTOCOL_MODE 0x2A4E
#define UUID_DSC_REPORT_REF 0x2908

#define HID_REPORT_TYPE_INPUT 1
#define HID_REPORT_TYPE_OUTPUT 2

/* HID 1.11, no country, normally connectable. */
static const uint8_t hid_info[4] = {0x11, 0x01, 0x00, 0x02};
/* Vendor ID source: Bluetooth SIG; vendor: Espressif (0x02E5); product 1, version 1.0. */
static const uint8_t pnp_id[7] = {0x01, 0xE5, 0x02, 0x01, 0x00, 0x00, 0x01};

static const uint8_t report_ref_keyboard_in[2] = {HidReportIdKeyboard, HID_REPORT_TYPE_INPUT};
static const uint8_t report_ref_mouse_in[2] = {HidReportIdMouse, HID_REPORT_TYPE_INPUT};
static const uint8_t report_ref_consumer_in[2] = {HidReportIdConsumer, HID_REPORT_TYPE_INPUT};
static const uint8_t report_ref_keyboard_out[2] = {HidReportIdKeyboard, HID_REPORT_TYPE_OUTPUT};

typedef enum {
    HidChrInfo,
    HidChrReportMap,
    HidChrControl,
    HidChrProtocolMode,
    HidChrInputKeyboard,
    HidChrInputMouse,
    HidChrInputConsumer,
    HidChrOutputKeyboard,
} HidChr;

static int append(struct ble_gatt_access_ctxt* ctxt, const void* data, size_t size) {
    return os_mbuf_append(ctxt->om, data, size) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int device_info_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(conn_handle);
    UNUSED(attr_handle);
    if(ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if((uintptr_t)arg == UUID_CHR_PNP_ID) {
        return append(ctxt, pnp_id, sizeof(pnp_id));
    }
    static const char manufacturer[] = "Fox One";
    return append(ctxt, manufacturer, sizeof(manufacturer) - 1);
}

static int battery_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(conn_handle);
    UNUSED(attr_handle);
    UNUSED(arg);
    if(ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    FuriHalPowerInfo info;
    uint8_t level = 100;
    if(furi_hal_power_get_info(&info) && info.gauge_present) {
        level = info.percent > 100 ? 100 : info.percent;
    }
    return append(ctxt, &level, 1);
}

static int hid_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(attr_handle);
    /* The phone's own system may find the HID service while it exists: it
     * must not set Fox One up as its keyboard (that would hide the phone's
     * on-screen keyboard), so the phone's link gets nothing from it. */
    if(conn_handle == phone_handle) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    }
    const HidChr chr = (HidChr)(uintptr_t)arg;
    const bool read = ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR;
    const bool write = ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR;
    uint8_t value[2];
    uint16_t length = 0;
    switch(chr) {
    case HidChrInfo:
        return read ? append(ctxt, hid_info, sizeof(hid_info)) : BLE_ATT_ERR_UNLIKELY;
    case HidChrReportMap:
        return read ? append(ctxt, hid_report_descriptor, hid_report_descriptor_size) : BLE_ATT_ERR_UNLIKELY;
    case HidChrControl:
        return 0; /* suspend and exit suspend: nothing to do */
    case HidChrProtocolMode:
        if(read) {
            return append(ctxt, &hid_protocol_mode, 1);
        }
        if(write && ble_hs_mbuf_to_flat(ctxt->om, value, 1, &length) == 0 && length == 1 && value[0] <= 1) {
            hid_protocol_mode = value[0];
            return 0;
        }
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    case HidChrInputKeyboard:
    case HidChrInputMouse:
    case HidChrInputConsumer: {
        const size_t index = chr - HidChrInputKeyboard;
        return read ? append(ctxt, hid_last_report[index], hid_last_size[index]) : BLE_ATT_ERR_UNLIKELY;
    }
    case HidChrOutputKeyboard:
        if(read) {
            const uint8_t leds = hid_leds;
            return append(ctxt, &leds, 1);
        }
        if(write && ble_hs_mbuf_to_flat(ctxt->om, value, sizeof(value), &length) == 0 && length >= 1) {
            HidState state = {0};
            hid_report_set_leds(&state, value, length);
            hid_leds = state.leds;
            return 0;
        }
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static int report_ref_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    UNUSED(attr_handle);
    if(conn_handle == phone_handle) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    }
    if(ctxt->op != BLE_GATT_ACCESS_OP_READ_DSC) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    return append(ctxt, arg, 2);
}

#define HID_ARG(chr) ((void*)(uintptr_t)(chr))
#define REPORT_REF(ref)                                                                                   \
    (struct ble_gatt_dsc_def[]) {                                                                         \
        {.uuid = BLE_UUID16_DECLARE(UUID_DSC_REPORT_REF),                                                 \
         .att_flags = BLE_ATT_F_READ | BLE_ATT_F_READ_ENC,                                                \
         .access_cb = report_ref_access,                                                                  \
         .arg = (void*)(ref)},                                                                            \
            {0},                                                                                          \
    }

/* Hosts pair before reading anything of the HID service: every value needs
 * an encrypted link, and Fox One's pairing asks for its six-digit code. */
#define HID_READ (BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC)
#define HID_WRITE_NR (BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC)
#define HID_INPUT (HID_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC)

static const struct ble_gatt_svc_def hid_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(UUID_SVC_DEVICE_INFO),
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_MANUFACTURER),
                 .access_cb = device_info_access,
                 .arg = (void*)(uintptr_t)UUID_CHR_MANUFACTURER,
                 .flags = BLE_GATT_CHR_F_READ},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_PNP_ID),
                 .access_cb = device_info_access,
                 .arg = (void*)(uintptr_t)UUID_CHR_PNP_ID,
                 .flags = BLE_GATT_CHR_F_READ},
                {0},
            },
    },
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(UUID_SVC_BATTERY),
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_BATTERY_LEVEL),
                 .access_cb = battery_access,
                 .flags = BLE_GATT_CHR_F_READ},
                {0},
            },
    },
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(UUID_SVC_HID),
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_HID_INFO),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrInfo),
                 .flags = HID_READ},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_REPORT_MAP),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrReportMap),
                 .flags = HID_READ},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_HID_CONTROL),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrControl),
                 .flags = HID_WRITE_NR},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_PROTOCOL_MODE),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrProtocolMode),
                 .flags = HID_READ | HID_WRITE_NR},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_REPORT),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrInputKeyboard),
                 .val_handle = &hid_input_handles[0],
                 .flags = HID_INPUT,
                 .descriptors = REPORT_REF(report_ref_keyboard_in)},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_REPORT),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrInputMouse),
                 .val_handle = &hid_input_handles[1],
                 .flags = HID_INPUT,
                 .descriptors = REPORT_REF(report_ref_mouse_in)},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_REPORT),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrInputConsumer),
                 .val_handle = &hid_input_handles[2],
                 .flags = HID_INPUT,
                 .descriptors = REPORT_REF(report_ref_consumer_in)},
                {.uuid = BLE_UUID16_DECLARE(UUID_CHR_REPORT),
                 .access_cb = hid_access,
                 .arg = HID_ARG(HidChrOutputKeyboard),
                 .flags = HID_READ | BLE_GATT_CHR_F_WRITE | HID_WRITE_NR,
                 .descriptors = REPORT_REF(report_ref_keyboard_out)},
                {0},
            },
    },
    {0},
};

static int hid_input_index(uint16_t attr_handle) {
    for(int i = 0; i < HID_INPUT_REPORTS; i++) {
        if(hid_started && hid_input_handles[i] == attr_handle) {
            return i;
        }
    }
    return -1;
}

/* ---- Advertising ---- */

static void update_advertising_ex(bool restart) {
    const BtAdvState state = {
        .phone_linked = link_with_role(LinkRolePhone) != NULL,
        .hid_started = hid_started,
        .hid_advertise = hid_advertise,
        .hid_linked = link_with_role(LinkRoleHidHost) != NULL,
        .links = link_count(),
        .max_links = BT_MAX_LINKS,
    };
    const BtAdvContent want = bt_adv_plan(&state);
    const bool active = ble_gap_adv_active();
    if(active && !restart && bt_adv_content_equal(want, adv_content)) {
        return;
    }
    if(active) {
        ble_gap_adv_stop();
    }
    adv_content = (BtAdvContent){0};
    adv_hid = false;

    if(want.phone || want.hid) {
        uint8_t data[BT_ADV_MAX_SIZE];
        const size_t size = bt_adv_build(want, serial_service_uuid.value, data);
        uint8_t response[BT_ADV_MAX_SIZE];
        const size_t response_size =
            bt_adv_build_scan_response(want.hid && hid_name[0] ? hid_name : device_name, response);
        int rc = ble_gap_adv_set_data(data, (int)size);
        if(rc == 0) {
            rc = ble_gap_adv_rsp_set_data(response, (int)response_size);
        }
        const int32_t fast_left = (int32_t)(adv_fast_until - furi_get_tick());
        const bool fast = fast_left > 100;
        struct ble_gap_adv_params params = {0};
        params.conn_mode = BLE_GAP_CONN_MODE_UND;
        params.disc_mode = BLE_GAP_DISC_MODE_GEN;
        params.itvl_min = fast ? BT_ADV_FAST_MIN : BT_ADV_SLOW;
        params.itvl_max = fast ? BT_ADV_FAST_MAX : BT_ADV_SLOW;
        if(rc == 0) {
            /* Every link's events come to gap_event: there is one advertisement for both kinds. */
            rc = ble_gap_adv_start(own_address_type, NULL, fast ? fast_left : BLE_HS_FOREVER, &params, gap_event, NULL);
        }
        if(rc == 0) {
            adv_content = want;
            adv_hid = want.hid;
            FURI_LOG_I(
                TAG,
                "Advertising for %s%s",
                want.phone && want.hid ? "the phone and a HID host" :
                want.hid               ? "a HID host" :
                                         "the phone",
                fast ? ", fast" : "");
        } else {
            FURI_LOG_E(TAG, "adv start: %d", rc);
        }
    }
    update_hid_status();
}

static void update_advertising(void) {
    update_advertising_ex(false);
}

/* Fast again for a while: a link was lost, or someone was asked to look. */
static void advertise_fast(void) {
    adv_fast_until = furi_get_tick() + BT_ADV_FAST_MS;
    update_advertising_ex(true);
}

/* ---- Bond storage: never evict the phone for a HID host ---- */

static bool peer_is_linked_phone(const ble_addr_t* peer) {
    const Link* phone = link_with_role(LinkRolePhone);
    struct ble_gap_conn_desc desc;
    return phone && ble_gap_conn_find(phone->handle, &desc) == 0 && ble_addr_cmp(&desc.peer_id_addr, peer) == 0;
}

static int store_status(struct ble_store_status_event* event, void* arg) {
    if(event->event_code != BLE_STORE_EVENT_OVERFLOW) {
        return ble_store_util_status_rr(event, arg);
    }
    /* Full: delete the oldest bond, preferring HID hosts', never the one
     * being written and never the linked phone's. */
    const ble_addr_t* keep = NULL;
    switch(event->overflow.obj_type) {
    case BLE_STORE_OBJ_TYPE_OUR_SEC:
    case BLE_STORE_OBJ_TYPE_PEER_SEC:
        keep = &event->overflow.value->sec.peer_addr;
        break;
    case BLE_STORE_OBJ_TYPE_CCCD:
        keep = &event->overflow.value->cccd.peer_addr;
        break;
    default:
        return ble_store_util_status_rr(event, arg);
    }
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int count = 0;
    if(ble_store_util_bonded_peers(peers, &count, CONFIG_BT_NIMBLE_MAX_BONDS) != 0) {
        return BLE_HS_EUNKNOWN;
    }
    int victim = -1;
    for(int pass = 0; pass < 2 && victim < 0; pass++) {
        for(int i = 0; i < count; i++) {
            BtPeerAddr peer = {.type = peers[i].type};
            memcpy(peer.val, peers[i].val, sizeof(peer.val));
            const bool hid_host = bt_peer_list_contains(&hid_hosts, &peer);
            if(ble_addr_cmp(&peers[i], keep) == 0 || peer_is_linked_phone(&peers[i]) || (pass == 0 && !hid_host)) {
                continue;
            }
            victim = i;
            break;
        }
    }
    if(victim < 0) {
        return BLE_HS_EUNKNOWN;
    }
    FURI_LOG_I(TAG, "Bond storage full: forgetting the oldest peer");
    BtPeerAddr peer = {.type = peers[victim].type};
    memcpy(peer.val, peers[victim].val, sizeof(peer.val));
    if(bt_peer_list_remove(&hid_hosts, &peer)) {
        hid_hosts_save();
    }
    return ble_store_util_delete_peer(&peers[victim]);
}

/* ---- GAP events ---- */

static int gap_event(struct ble_gap_event* event, void* arg) {
    UNUSED(arg);
    switch(event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if(event->connect.status == 0) {
            Link* link = NULL;
            for(size_t i = 0; !link && i < BT_MAX_LINKS; i++) {
                if(links[i].handle == BLE_HS_CONN_HANDLE_NONE) {
                    link = &links[i];
                }
            }
            if(!link) {
                ble_gap_terminate(event->connect.conn_handle, BLE_ERR_CONN_LIMIT);
                break;
            }
            *link = (Link){.handle = event->connect.conn_handle, .role = LinkRoleUnknown};
            FURI_LOG_I(TAG, "Connected, link %u", link->handle);
            /* Both are requests: a peer that cannot do them keeps the defaults. */
            ble_gap_set_data_len(link->handle, BT_DATA_LEN_OCTETS, BT_DATA_LEN_TIME_US);
            ble_gap_set_prefered_le_phy(
                link->handle, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_CODED_ANY);
        }
        update_advertising();
        break;
    case BLE_GAP_EVENT_DISCONNECT: {
        Link* link = link_find(event->disconnect.conn.conn_handle);
        FURI_LOG_I(TAG, "Disconnected, link %u, reason %d", event->disconnect.conn.conn_handle, event->disconnect.reason);
        if(link) {
            const LinkRole role = link->role;
            *link = (Link){.handle = BLE_HS_CONN_HANDLE_NONE};
            if(role == LinkRolePhone) {
                update_link();
            } else if(role == LinkRoleHidHost) {
                FURI_LOG_I(TAG, "HID host gone");
                hid_link_changed();
            }
        }
        advertise_fast();
        break;
    }
    case BLE_GAP_EVENT_SUBSCRIBE: {
        Link* link = link_find(event->subscribe.conn_handle);
        if(!link) {
            break;
        }
        const int report = hid_input_index(event->subscribe.attr_handle);
        if(event->subscribe.attr_handle == tx_value_handle) {
            if(event->subscribe.cur_notify) {
                link_set_phone(link);
            }
            if(link->role == LinkRolePhone) {
                link->serial_notify = event->subscribe.cur_notify;
                struct ble_gap_conn_desc desc;
                if(ble_gap_conn_find(link->handle, &desc) == 0) {
                    link->encrypted = desc.sec_state.encrypted;
                    link->authenticated = desc.sec_state.encrypted && desc.sec_state.authenticated;
                }
                if(link->serial_notify && !(link->encrypted && link->authenticated)) {
                    /* Ask the phone to pair (first time) or to encrypt (bonded). */
                    ble_gap_security_initiate(link->handle);
                }
                update_link();
            }
        } else if(report >= 0) {
            if(event->subscribe.cur_notify) {
                link_set_hid_host(link);
            }
            if(link->role == LinkRoleHidHost) {
                if(event->subscribe.cur_notify) {
                    link->hid_notify |= (uint8_t)(1 << report);
                } else {
                    link->hid_notify &= (uint8_t) ~(1 << report);
                }
                hid_link_changed();
            }
        }
        break;
    }
    case BLE_GAP_EVENT_ENC_CHANGE: {
        Link* link = link_find(event->enc_change.conn_handle);
        if(!link) {
            break;
        }
        struct ble_gap_conn_desc desc;
        const bool found = ble_gap_conn_find(link->handle, &desc) == 0;
        link->encrypted = event->enc_change.status == 0 && found && desc.sec_state.encrypted;
        link->authenticated = link->encrypted && desc.sec_state.authenticated;
        FURI_LOG_I(TAG, "Encryption %s, link %u", link->encrypted ? "on" : "failed", link->handle);
        if(link->role == LinkRolePhone) {
            update_link();
        } else if(link->role == LinkRoleHidHost) {
            hid_remember(link);
            hid_link_changed();
        } else if(link->encrypted) {
            BtPeerAddr peer;
            if(link_peer(link, &peer) && bt_peer_list_contains(&hid_hosts, &peer) &&
               !peer_subscribed_to_serial(&desc.peer_id_addr)) {
                if(hid_started) {
                    link_set_hid_host(link); /* a bonded HID host is back */
                } else {
                    /* A computer reconnecting by itself while no app wants a
                     * keyboard: it would only hold a link the phone may need. */
                    link_drop(link, "HID host while no app uses HID");
                }
            }
        }
        break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        /* This device "displays" the code (it is fixed, see furi_hal_bt_get_passkey);
         * the phone, or the HID host, asks its user to type it. */
        if(event->passkey.params.action == BLE_SM_IOACT_DISP) {
            struct ble_sm_io io = {.action = BLE_SM_IOACT_DISP, .passkey = passkey};
            ble_sm_inject_io(event->passkey.conn_handle, &io);
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The peer forgot the bond and pairs again: drop ours and let it. */
        struct ble_gap_conn_desc desc;
        if(ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_ADV_COMPLETE:
        /* The fast half minute is over (or advertising was interrupted): carry on slowly. */
        update_advertising();
        break;
    case BLE_GAP_EVENT_CONN_UPDATE: {
        struct ble_gap_conn_desc desc;
        if(ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0) {
            FURI_LOG_I(
                TAG,
                "Link %u: interval %u.%02u ms, latency %u",
                event->conn_update.conn_handle,
                (unsigned)(desc.conn_itvl * 125 / 100),
                (unsigned)(desc.conn_itvl * 125 % 100),
                (unsigned)desc.conn_latency);
        }
        if(event->conn_update.conn_handle == phone_handle && link_update_again) {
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

static void on_sync(void) {
    int rc = ble_hs_util_ensure_addr(0);
    furi_check(rc == 0);
    rc = ble_hs_id_infer_auto(0, &own_address_type);
    furi_check(rc == 0);
    advertise_fast();
    FURI_LOG_I(TAG, "Advertising as \"%s\"", device_name);
}

static void on_reset(int reason) {
    FURI_LOG_W(TAG, "Host reset, reason %d", reason);
}

static void host_task(void* arg) {
    UNUSED(arg);
    host_task_handle = xTaskGetCurrentTaskHandle();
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
    hid_hosts_load();
    for(size_t i = 0; i < BT_MAX_LINKS; i++) {
        links[i] = (Link){.handle = BLE_HS_CONN_HANDLE_NONE};
    }
    host_call_lock = xSemaphoreCreateMutex();
    host_call_done = xSemaphoreCreateBinary();
    furi_check(host_call_lock && host_call_done);

    ESP_ERROR_CHECK(nimble_port_init());
    ble_npl_event_init(&host_call_event, host_call_handler, NULL);
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    /* LE Secure Connections with a passkey, and the keys are kept (bonding). */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = store_status;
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
        const uint16_t handle = phone_handle;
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

/* ---- Flipper's advertising calls ---- */

bool furi_hal_bt_is_active(void) {
    if(!hid_started) {
        return true; /* linked to the phone, or advertising for it */
    }
    return hid_handle != BLE_HS_CONN_HANDLE_NONE || adv_hid;
}

static void start_advertising_in_host(void* arg) {
    UNUSED(arg);
    hid_advertise = true;
    if(hid_started && !link_with_role(LinkRoleHidHost)) {
        advertise_fast();
    }
}

void furi_hal_bt_start_advertising(void) {
    host_call(start_advertising_in_host, NULL);
}

static void stop_advertising_in_host(void* arg) {
    UNUSED(arg);
    hid_advertise = false;
    update_advertising();
}

void furi_hal_bt_stop_advertising(void) {
    host_call(stop_advertising_in_host, NULL);
}

/* ---- HID profile ---- */

void furi_hal_bt_hid_set_status_callback(FuriHalBtHidStatusCallback callback, void* context) {
    hid_status_callback = callback;
    hid_status_context = context;
}

typedef struct {
    const char* prefix;
    bool ok;
} HidStartCall;

static void hid_start_in_host(void* arg) {
    HidStartCall* call = arg;
    if(hid_started) {
        call->ok = true;
        return;
    }
    const int rc = ble_gatts_add_dynamic_svcs(hid_services);
    if(rc != 0) {
        FURI_LOG_E(TAG, "HID services: %d", rc);
        call->ok = false;
        return;
    }
    memset(hid_last_report, 0, sizeof(hid_last_report));
    for(size_t i = 0; i < HID_INPUT_REPORTS; i++) {
        hid_last_size[i] = (uint8_t)hid_report_build(
            &(HidState){0}, (HidReportId)(HidReportIdKeyboard + i), hid_last_report[i], HID_REPORT_MAX_SIZE);
    }
    hid_protocol_mode = 1;
    hid_leds = 0;
    bt_adv_hid_name(hid_name, sizeof(hid_name), call->prefix, device_name);
    ble_svc_gap_device_name_set(hid_name);
    ble_svc_gap_device_appearance_set(BT_APPEARANCE_KEYBOARD);
    hid_started = true;
    hid_advertise = true;
    FURI_LOG_I(TAG, "HID started as \"%s\", input reports at %u, %u, %u", hid_name,
               hid_input_handles[0], hid_input_handles[1], hid_input_handles[2]);
    advertise_fast();
    call->ok = true;
}

bool furi_hal_bt_hid_start(const char* name_prefix) {
    HidStartCall call = {.prefix = name_prefix, .ok = false};
    host_call(hid_start_in_host, &call);
    return call.ok;
}

static void hid_stop_in_host(void* arg) {
    UNUSED(arg);
    if(!hid_started) {
        return;
    }
    Link* host = link_with_role(LinkRoleHidHost);
    if(host) {
        link_drop(host, "HID profile stopped");
    }
    hid_started = false;
    hid_advertise = false;
    for(size_t i = 0; i < BT_MAX_LINKS; i++) {
        links[i].hid_notify = 0;
    }
    ble_gatts_delete_svc(BLE_UUID16_DECLARE(UUID_SVC_HID));
    ble_gatts_delete_svc(BLE_UUID16_DECLARE(UUID_SVC_BATTERY));
    ble_gatts_delete_svc(BLE_UUID16_DECLARE(UUID_SVC_DEVICE_INFO));
    memset(hid_input_handles, 0, sizeof(hid_input_handles));
    hid_name[0] = '\0';
    ble_svc_gap_device_name_set(device_name);
    ble_svc_gap_device_appearance_set(0);
    FURI_LOG_I(TAG, "HID stopped");
    hid_link_changed();
    update_advertising();
}

void furi_hal_bt_hid_stop(void) {
    host_call(hid_stop_in_host, NULL);
}

bool furi_hal_bt_hid_is_started(void) {
    return hid_started;
}

FuriHalBtHidStatus furi_hal_bt_hid_get_status(void) {
    return hid_status;
}

bool furi_hal_bt_hid_send_report(uint8_t report_id, const uint8_t* data, size_t size) {
    if(report_id < HidReportIdKeyboard || report_id > HidReportIdConsumer || size > HID_REPORT_MAX_SIZE) {
        return false;
    }
    const size_t index = report_id - HidReportIdKeyboard;
    memcpy(hid_last_report[index], data, size); /* for a host that reads it */
    hid_last_size[index] = (uint8_t)size;
    const uint16_t handle = hid_handle;
    if(handle == BLE_HS_CONN_HANDLE_NONE || !(hid_notify & (1 << index))) {
        return false;
    }
    int rc = BLE_HS_ENOMEM;
    for(int attempt = 0; attempt < BT_HID_TX_RETRIES; attempt++) {
        struct os_mbuf* om = ble_hs_mbuf_from_flat(data, (uint16_t)size);
        rc = om ? ble_gatts_notify_custom(handle, hid_input_handles[index], om) : BLE_HS_ENOMEM;
        if(rc != BLE_HS_ENOMEM && rc != BLE_HS_EBUSY) {
            break;
        }
        furi_delay_ms(BT_TX_RETRY_MS);
    }
    return rc == 0;
}

uint8_t furi_hal_bt_hid_get_led_state(void) {
    return hid_leds;
}

static void hid_disconnect_in_host(void* arg) {
    UNUSED(arg);
    Link* host = link_with_role(LinkRoleHidHost);
    if(host) {
        link_drop(host, "bt_disconnect");
    }
}

void furi_hal_bt_hid_disconnect(void) {
    host_call(hid_disconnect_in_host, NULL);
    for(uint32_t waited = 0; hid_handle != BLE_HS_CONN_HANDLE_NONE && waited < BT_DISCONNECT_WAIT_MS; waited += 10) {
        furi_delay_ms(10);
    }
}

static void hid_forget_in_host(void* arg) {
    UNUSED(arg);
    Link* host = link_with_role(LinkRoleHidHost);
    if(host) {
        link_drop(host, "its bond is deleted");
    }
    size_t forgotten = 0;
    for(size_t i = 0; i < hid_hosts.count; i++) {
        ble_addr_t peer = {.type = hid_hosts.peers[i].type};
        memcpy(peer.val, hid_hosts.peers[i].val, sizeof(peer.val));
        if(!peer_is_linked_phone(&peer) && ble_store_util_delete_peer(&peer) == 0) {
            forgotten++;
        }
    }
    bt_peer_list_clear(&hid_hosts);
    hid_hosts_save();
    FURI_LOG_I(TAG, "Forgot %u HID host bond(s), kept the phone's", (unsigned)forgotten);
}

void furi_hal_bt_hid_forget_hosts(void) {
    host_call(hid_forget_in_host, NULL);
}

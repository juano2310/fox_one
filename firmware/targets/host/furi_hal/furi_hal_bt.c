#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <furi.h>
#include <furi_hal_bt.h>
#include <bt_link/bt_link.h>
#include <hid/hid_report.h>

/* The phone link on a PC: instead of a BLE serial service, a TCP socket on
 * 127.0.0.1 carries exactly the same bytes (the frames of docs/PROTOCOL.md).
 * One client at a time, like one phone. The port is FOX_HOST_PORT, or 7341.
 *
 * The HID profile is simulated: what would go over the air is logged
 * ("BLE HID keyboard 02 00 04 ..."), and a simulated HID host links half a
 * second after Fox One starts advertising as a keyboard (FOX_HOST_HID_HOST=0
 * turns it off). */

#define TAG "FuriHalBt"
#define DEFAULT_PORT 7341
#define SIM_HOST_DELAY_MS 500
#define SIM_HOST_POLL_MS 20

static const uint8_t serial_uuid128[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e};

static FuriHalBtSerialRxCallback rx_callback;
static FuriHalBtStatusCallback status_callback;
static void* callback_context;

static pthread_mutex_t client_lock = PTHREAD_MUTEX_INITIALIZER;
static int client_fd = -1;

/* HID simulation: everything below is guarded by hid_lock. */
static pthread_mutex_t hid_lock = PTHREAD_MUTEX_INITIALIZER;
static char bt_name[32] = "Fox One";
static char hid_name[32];
static bool hid_started;
static bool hid_advertise;
static bool hid_linked;
static bool hid_bonded; /* the simulated host has paired once */
static bool sim_host_running;
static uint8_t hid_leds;
static BtAdvContent adv_content;
static bool adv_logged;
static uint32_t adv_since;
static FuriHalBtHidStatus hid_status = FuriHalBtHidStatusOff;
static FuriHalBtHidStatusCallback hid_status_callback;
static void* hid_status_context;

static void hid_update_locked(void);

static void set_client(int fd) {
    pthread_mutex_lock(&client_lock);
    client_fd = fd;
    pthread_mutex_unlock(&client_lock);
    pthread_mutex_lock(&hid_lock);
    hid_update_locked();
    pthread_mutex_unlock(&hid_lock);
}

static void log_bytes(const char* what, const uint8_t* data, size_t size) {
    char text[3 * BT_ADV_MAX_SIZE + 1];
    size_t at = 0;
    for(size_t i = 0; i < size && at + 4 <= sizeof(text); i++) {
        at += (size_t)snprintf(&text[at], sizeof(text) - at, i ? " %02X" : "%02X", data[i]);
    }
    text[at] = '\0';
    FURI_LOG_I(TAG, "%s %s", what, text);
}

/* What would be advertised now, and the HID status that follows from it. */
static void hid_update_locked(void) {
    const BtAdvState state = {
        .phone_linked = furi_hal_bt_is_connected(),
        .hid_started = hid_started,
        .hid_advertise = hid_advertise,
        .hid_linked = hid_linked,
        .links = (uint8_t)(furi_hal_bt_is_connected() + hid_linked),
        .max_links = 2,
    };
    const BtAdvContent content = bt_adv_plan(&state);
    if(!adv_logged || !bt_adv_content_equal(content, adv_content)) {
        adv_logged = true;
        adv_content = content;
        adv_since = furi_get_tick();
        if(content.phone || content.hid) {
            uint8_t adv[BT_ADV_MAX_SIZE];
            const size_t size = bt_adv_build(content, serial_uuid128, adv);
            FURI_LOG_I(
                TAG,
                "BLE advertising for %s",
                content.phone && content.hid ? "the phone and a HID host" :
                content.hid                  ? "a HID host" :
                                               "the phone");
            log_bytes("BLE advertisement", adv, size);
            uint8_t response[BT_ADV_MAX_SIZE];
            const size_t response_size =
                bt_adv_build_scan_response(content.hid && hid_name[0] ? hid_name : bt_name, response);
            log_bytes("BLE scan response", response, response_size);
        } else {
            FURI_LOG_I(TAG, "BLE advertising off");
        }
    }

    FuriHalBtHidStatus status = FuriHalBtHidStatusOff;
    if(hid_started && hid_linked) {
        status = FuriHalBtHidStatusConnected;
    } else if(hid_started && adv_content.hid) {
        status = FuriHalBtHidStatusAdvertising;
    }
    if(status != hid_status) {
        hid_status = status;
        static const char* const names[] = {"off", "advertising", "connected"};
        FURI_LOG_I(TAG, "BLE HID status: %s", names[status]);
        if(hid_status_callback) {
            hid_status_callback(status, hid_status_context);
        }
    }
}

static void hid_host_disconnect_locked(const char* why) {
    if(hid_linked) {
        hid_linked = false;
        hid_leds = 0;
        FURI_LOG_I(TAG, "BLE HID host disconnected (%s)", why);
        hid_update_locked();
    }
}

/* A computer that links as soon as it sees Fox One advertise as a keyboard,
 * pairs (the first time), turns on Num Lock and listens to every report. */
static void* sim_host_thread(void* arg) {
    UNUSED(arg);
    for(;;) {
        usleep(SIM_HOST_POLL_MS * 1000);
        pthread_mutex_lock(&hid_lock);
        if(hid_started && adv_content.hid && !hid_linked && furi_get_tick() - adv_since >= SIM_HOST_DELAY_MS) {
            hid_linked = true;
            FURI_LOG_I(TAG, "BLE HID host connected (simulated)%s", hid_bonded ? ", bonded" : ", paired");
            hid_bonded = true;
            hid_leds = HID_KB_LED_NUM;
            FURI_LOG_I(TAG, "BLE HID LEDs %02X", hid_leds);
            hid_update_locked();
        }
        pthread_mutex_unlock(&hid_lock);
    }
    return NULL;
}

static void* server_thread(void* arg) {
    const int server_fd = (int)(intptr_t)arg;
    for(;;) {
        const int fd = accept(server_fd, NULL, NULL);
        if(fd < 0) {
            if(errno == EINTR) {
                continue;
            }
            FURI_LOG_E(TAG, "accept failed: %s", strerror(errno));
            return NULL;
        }
        const int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        set_client(fd);
        if(status_callback) {
            status_callback(true, callback_context);
        }

        uint8_t buffer[512];
        for(;;) {
            const ssize_t count = recv(fd, buffer, sizeof(buffer), 0);
            if(count > 0) {
                if(rx_callback) {
                    rx_callback(buffer, (size_t)count, callback_context);
                }
            } else if(count == 0 || errno != EINTR) {
                break;
            }
        }

        set_client(-1);
        close(fd);
        if(status_callback) {
            status_callback(false, callback_context);
        }
    }
}

void furi_hal_bt_set_callbacks(FuriHalBtSerialRxCallback rx, FuriHalBtStatusCallback status, void* context) {
    rx_callback = rx;
    status_callback = status;
    callback_context = context;
}

void furi_hal_bt_init(const char* device_name) {
    const char* port_text = getenv("FOX_HOST_PORT");
    const int port = port_text ? atoi(port_text) : DEFAULT_PORT;

    const int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    furi_check(server_fd >= 0);
    const int one = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* this machine only */
    address.sin_port = htons((uint16_t)port);
    if(bind(server_fd, (struct sockaddr*)&address, sizeof(address)) != 0 || listen(server_fd, 1) != 0) {
        FURI_LOG_E(TAG, "Cannot listen on 127.0.0.1:%d: %s", port, strerror(errno));
        furi_crash("host link");
    }

    pthread_mutex_lock(&hid_lock);
    if(device_name) {
        snprintf(bt_name, sizeof(bt_name), "%s", device_name);
    }
    hid_update_locked();
    pthread_mutex_unlock(&hid_lock);

    pthread_t thread;
    furi_check(pthread_create(&thread, NULL, server_thread, (void*)(intptr_t)server_fd) == 0);
    pthread_detach(thread);
    FURI_LOG_I(TAG, "%s is listening on 127.0.0.1:%d", bt_name, port);
}

uint32_t furi_hal_bt_get_passkey(void) {
    return 0; /* a local socket, nothing to pair */
}

void furi_hal_bt_set_fast_link(bool fast) {
    (void)fast; /* a local socket has no connection interval */
}

bool furi_hal_bt_is_connected(void) {
    pthread_mutex_lock(&client_lock);
    const bool connected = client_fd >= 0;
    pthread_mutex_unlock(&client_lock);
    return connected;
}

bool furi_hal_bt_serial_tx(const uint8_t* data, size_t length) {
    bool ok = false;
    pthread_mutex_lock(&client_lock);
    if(client_fd >= 0) {
        ok = true;
        size_t sent = 0;
        while(sent < length) {
            const ssize_t count = send(client_fd, data + sent, length - sent, MSG_NOSIGNAL);
            if(count > 0) {
                sent += (size_t)count;
            } else if(errno != EINTR) {
                ok = false;
                break;
            }
        }
    }
    pthread_mutex_unlock(&client_lock);
    return ok;
}

/* ---- Flipper's advertising calls and the HID profile, simulated ---- */

bool furi_hal_bt_is_active(void) {
    pthread_mutex_lock(&hid_lock);
    const bool active = !hid_started || hid_linked || adv_content.hid;
    pthread_mutex_unlock(&hid_lock);
    return active;
}

void furi_hal_bt_start_advertising(void) {
    pthread_mutex_lock(&hid_lock);
    if(hid_started && !hid_advertise) {
        hid_advertise = true;
        hid_update_locked();
    }
    pthread_mutex_unlock(&hid_lock);
}

void furi_hal_bt_stop_advertising(void) {
    pthread_mutex_lock(&hid_lock);
    if(hid_advertise) {
        hid_advertise = false;
        hid_update_locked();
    }
    pthread_mutex_unlock(&hid_lock);
}

void furi_hal_bt_hid_set_status_callback(FuriHalBtHidStatusCallback callback, void* context) {
    pthread_mutex_lock(&hid_lock);
    hid_status_callback = callback;
    hid_status_context = context;
    pthread_mutex_unlock(&hid_lock);
}

bool furi_hal_bt_hid_start(const char* name_prefix) {
    pthread_mutex_lock(&hid_lock);
    if(!hid_started) {
        bt_adv_hid_name(hid_name, sizeof(hid_name), name_prefix, bt_name);
        FURI_LOG_I(
            TAG,
            "BLE HID started as \"%s\": HID (report map %u bytes), Device Information and Battery services added",
            hid_name,
            (unsigned)hid_report_descriptor_size);
        hid_started = true;
        hid_advertise = true;
        hid_leds = 0;
        if(!sim_host_running && !(getenv("FOX_HOST_HID_HOST") && strcmp(getenv("FOX_HOST_HID_HOST"), "0") == 0)) {
            pthread_t thread;
            furi_check(pthread_create(&thread, NULL, sim_host_thread, NULL) == 0);
            pthread_detach(thread);
            sim_host_running = true;
        }
        hid_update_locked();
    }
    pthread_mutex_unlock(&hid_lock);
    return true;
}

void furi_hal_bt_hid_stop(void) {
    pthread_mutex_lock(&hid_lock);
    if(hid_started) {
        if(hid_linked) {
            hid_linked = false;
            hid_leds = 0;
            FURI_LOG_I(TAG, "BLE HID host disconnected (HID profile stopped)");
        }
        hid_started = false;
        hid_advertise = false;
        hid_name[0] = '\0';
        FURI_LOG_I(TAG, "BLE HID stopped: services removed");
        hid_update_locked();
    }
    pthread_mutex_unlock(&hid_lock);
}

bool furi_hal_bt_hid_is_started(void) {
    pthread_mutex_lock(&hid_lock);
    const bool started = hid_started;
    pthread_mutex_unlock(&hid_lock);
    return started;
}

FuriHalBtHidStatus furi_hal_bt_hid_get_status(void) {
    pthread_mutex_lock(&hid_lock);
    const FuriHalBtHidStatus status = hid_status;
    pthread_mutex_unlock(&hid_lock);
    return status;
}

bool furi_hal_bt_hid_send_report(uint8_t report_id, const uint8_t* data, size_t size) {
    static const char* const names[] = {NULL, "keyboard", "mouse", "consumer"};
    if(report_id < HidReportIdKeyboard || report_id > HidReportIdConsumer || size > HID_REPORT_MAX_SIZE) {
        return false;
    }
    pthread_mutex_lock(&hid_lock);
    const bool sent = hid_started && hid_linked;
    if(sent) {
        char what[32];
        snprintf(what, sizeof(what), "BLE HID %s", names[report_id]);
        log_bytes(what, data, size);
    }
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

uint8_t furi_hal_bt_hid_get_led_state(void) {
    pthread_mutex_lock(&hid_lock);
    const uint8_t leds = hid_leds;
    pthread_mutex_unlock(&hid_lock);
    return leds;
}

void furi_hal_bt_hid_disconnect(void) {
    pthread_mutex_lock(&hid_lock);
    hid_host_disconnect_locked("bt_disconnect");
    pthread_mutex_unlock(&hid_lock);
}

void furi_hal_bt_hid_forget_hosts(void) {
    pthread_mutex_lock(&hid_lock);
    hid_host_disconnect_locked("its bond is deleted");
    FURI_LOG_I(TAG, "BLE HID: forgot %d HID host bond(s), kept the phone's", hid_bonded ? 1 : 0);
    hid_bonded = false;
    pthread_mutex_unlock(&hid_lock);
}

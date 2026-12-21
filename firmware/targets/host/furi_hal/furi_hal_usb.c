#include <pthread.h>
#include <unistd.h>

#include <furi.h>
#include <furi_hal_usb.h>
#include <usb/usb_config.h>

#include "furi_hal_usb_i.h"

/* The USB device on a PC: a pretend computer configures it shortly after
 * start, with its terminal open on the serial port. Reports and serial data
 * the firmware sends are logged (furi_hal_usb_hid.c, furi_hal_usb_cdc.c), so
 * tests can read them. */

#define TAG "FuriHalUsb"

#define USB_HOST_CONNECT_DELAY_MS 300
#define USB_RECONNECT_DELAY_MS 500

FuriHalUsbInterface usb_cdc_single;
FuriHalUsbInterface usb_cdc_dual;
FuriHalUsbInterface usb_hid;
FuriHalUsbInterface usb_hid_u2f;
FuriHalUsbInterface usb_ccid;

static pthread_mutex_t usb_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    bool enabled;
    bool connected;
    UsbConfigState config;
    FuriHalUsbInterface* interface;
    FuriHalUsbStateCallback callback;
    void* callback_context;
} usb = {
    .config = {.current = UsbConfigCdcSingle},
    .interface = &usb_cdc_single,
};

static void usb_set_connected(bool connected) {
    pthread_mutex_lock(&usb_lock);
    const bool changed = usb.connected != connected;
    usb.connected = connected;
    const FuriHalUsbStateCallback callback = usb.callback;
    void* const context = usb.callback_context;
    pthread_mutex_unlock(&usb_lock);
    if(!changed) {
        return;
    }
    FURI_LOG_I(TAG, "%s", connected ? "Host connected (simulated)" : "Host gone");
    furi_hal_usb_hid_on_connect(connected);
    furi_hal_usb_cdc_on_connect(connected);
    if(callback) {
        callback(connected ? FuriHalUsbStateEventWakeup : FuriHalUsbStateEventSuspend, context);
    }
}

static void* usb_host_thread(void* arg) {
    UNUSED(arg);
    usleep(USB_HOST_CONNECT_DELAY_MS * 1000);
    pthread_mutex_lock(&usb_lock);
    const bool enabled = usb.enabled;
    pthread_mutex_unlock(&usb_lock);
    if(enabled) {
        usb_set_connected(true);
    }
    return NULL;
}

void furi_hal_usb_init(void) {
    usb_config_init(&usb.config);
    usb.enabled = true;
    pthread_t thread;
    furi_check(pthread_create(&thread, NULL, usb_host_thread, NULL) == 0);
    pthread_detach(thread);
    FURI_LOG_I(TAG, "Init OK: simulated, a host connects in %d ms", USB_HOST_CONNECT_DELAY_MS);
}

static UsbConfig usb_config_of(const FuriHalUsbInterface* interface) {
    if(interface == NULL) {
        return UsbConfigNone;
    } else if(interface == &usb_cdc_single) {
        return UsbConfigCdcSingle;
    } else if(interface == &usb_cdc_dual) {
        return UsbConfigCdcDual;
    } else if(interface == &usb_hid) {
        return UsbConfigHid;
    }
    return UsbConfigUnsupported;
}

static const char* usb_config_name(UsbConfig config) {
    switch(config) {
    case UsbConfigNone:
        return "none";
    case UsbConfigCdcSingle:
        return "cdc_single";
    case UsbConfigCdcDual:
        return "cdc_dual";
    case UsbConfigHid:
        return "hid";
    case UsbConfigUnsupported:
        break;
    }
    return "unsupported";
}

bool furi_hal_usb_set_config(FuriHalUsbInterface* new_if, void* ctx) {
    UNUSED(ctx);
    const UsbConfig config = usb_config_of(new_if);
    pthread_mutex_lock(&usb_lock);
    const bool done = usb_config_set(&usb.config, config);
    if(done) {
        usb.interface = new_if;
    }
    const bool locked = usb.config.locked;
    pthread_mutex_unlock(&usb_lock);
    if(done) {
        FURI_LOG_I(TAG, "USB config %s", usb_config_name(config));
    } else {
        FURI_LOG_W(TAG, "USB config %s refused: %s", usb_config_name(config), locked ? "locked" : "not available");
    }
    return done;
}

FuriHalUsbInterface* furi_hal_usb_get_config(void) {
    pthread_mutex_lock(&usb_lock);
    FuriHalUsbInterface* interface = usb.interface;
    pthread_mutex_unlock(&usb_lock);
    return interface;
}

void furi_hal_usb_lock(void) {
    pthread_mutex_lock(&usb_lock);
    usb.config.locked = true;
    pthread_mutex_unlock(&usb_lock);
}

void furi_hal_usb_unlock(void) {
    pthread_mutex_lock(&usb_lock);
    usb.config.locked = false;
    pthread_mutex_unlock(&usb_lock);
}

bool furi_hal_usb_is_locked(void) {
    pthread_mutex_lock(&usb_lock);
    const bool locked = usb.config.locked;
    pthread_mutex_unlock(&usb_lock);
    return locked;
}

void furi_hal_usb_disable(void) {
    pthread_mutex_lock(&usb_lock);
    const bool was_enabled = usb.enabled;
    usb.enabled = false;
    pthread_mutex_unlock(&usb_lock);
    if(was_enabled) {
        FURI_LOG_I(TAG, "USB disable");
        usb_set_connected(false);
    }
}

void furi_hal_usb_enable(void) {
    pthread_mutex_lock(&usb_lock);
    const bool was_enabled = usb.enabled;
    usb.enabled = true;
    pthread_mutex_unlock(&usb_lock);
    if(!was_enabled) {
        FURI_LOG_I(TAG, "USB enable");
        usb_set_connected(true); /* the pretend computer is always plugged in */
    }
}

void furi_hal_usb_set_state_callback(FuriHalUsbStateCallback cb, void* ctx) {
    pthread_mutex_lock(&usb_lock);
    usb.callback = cb;
    usb.callback_context = ctx;
    pthread_mutex_unlock(&usb_lock);
}

void furi_hal_usb_reinit(void) {
    FURI_LOG_I(TAG, "USB reinit");
    usb_set_connected(false);
    furi_delay_ms(USB_RECONNECT_DELAY_MS);
    pthread_mutex_lock(&usb_lock);
    usb.enabled = true;
    pthread_mutex_unlock(&usb_lock);
    usb_set_connected(true);
}

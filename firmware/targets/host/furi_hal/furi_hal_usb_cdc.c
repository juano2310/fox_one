#include <pthread.h>
#include <stdio.h>

#include <furi.h>
#include <furi_hal_usb_cdc.h>
#include <usb/usb_config.h>

#include "furi_hal_usb_i.h"

/* The USB serial port on a PC. The pretend computer opens its terminal (DTR
 * and RTS on) when it connects and never types anything, so receive returns 0.
 * What the firmware sends is logged in hex, for example
 * `USB CDC send 68 69 0D 0A`, and the transmit callback follows at once. The
 * log itself goes to stderr whoever holds the port. */

#define TAG "FuriHalCdc"

#define CDC_LOG_BYTES_MAX 64

typedef struct {
    CdcCallbacks* callbacks;
    void* context;
} CdcSlot;

static pthread_mutex_t cdc_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    bool connected;
    uint8_t ctrl_lines;
    struct usb_cdc_line_coding line_coding;
    UsbSerialPort port;
    CdcSlot slots[USB_SERIAL_IF_COUNT];
} cdc = {
    .line_coding = {.dwDTERate = 115200, .bCharFormat = USB_CDC_1_STOP_BITS, .bParityType = USB_CDC_NO_PARITY, .bDataBits = 8},
    .port = {.owner = USB_SERIAL_CONSOLE},
};

static CdcSlot cdc_owner(void) {
    CdcSlot owner = {0};
    pthread_mutex_lock(&cdc_lock);
    if(cdc.port.owner != USB_SERIAL_CONSOLE) {
        owner = cdc.slots[cdc.port.owner];
    }
    pthread_mutex_unlock(&cdc_lock);
    return owner;
}

void furi_hal_usb_cdc_on_connect(bool connected) {
    pthread_mutex_lock(&cdc_lock);
    cdc.connected = connected;
    cdc.ctrl_lines = connected ? (CdcCtrlLineDTR | CdcCtrlLineRTS) : 0;
    const uint8_t ctrl_lines = cdc.ctrl_lines;
    CdcSlot slots[USB_SERIAL_IF_COUNT];
    for(size_t i = 0; i < USB_SERIAL_IF_COUNT; i++) {
        slots[i] = cdc.slots[i];
    }
    pthread_mutex_unlock(&cdc_lock);

    for(size_t i = 0; i < USB_SERIAL_IF_COUNT; i++) {
        if(slots[i].callbacks && slots[i].callbacks->state_callback) {
            slots[i].callbacks->state_callback(slots[i].context, connected ? CdcStateConnected : CdcStateDisconnected);
        }
    }
    const CdcSlot owner = cdc_owner();
    if(owner.callbacks && owner.callbacks->ctrl_line_callback) {
        owner.callbacks->ctrl_line_callback(owner.context, (CdcCtrlLine)ctrl_lines);
    }
}

void furi_hal_cdc_set_callbacks(uint8_t if_num, CdcCallbacks* cb, void* context) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);

    pthread_mutex_lock(&cdc_lock);
    const CdcSlot old = cdc.slots[if_num];
    const bool connected = cdc.connected;
    pthread_mutex_unlock(&cdc_lock);
    if(old.callbacks && old.callbacks->state_callback && connected) {
        old.callbacks->state_callback(old.context, CdcStateDisconnected);
    }

    pthread_mutex_lock(&cdc_lock);
    const int8_t before = cdc.port.owner;
    cdc.slots[if_num] = (CdcSlot){.callbacks = cb, .context = context};
    const int8_t owner = usb_serial_claim(&cdc.port, if_num, cb != NULL);
    const uint8_t ctrl_lines = cdc.ctrl_lines;
    pthread_mutex_unlock(&cdc_lock);

    if(before == USB_SERIAL_CONSOLE && owner != USB_SERIAL_CONSOLE) {
        FURI_LOG_I(TAG, "USB CDC taken by an app on interface %d: console muted", owner);
    } else if(before != USB_SERIAL_CONSOLE && owner == USB_SERIAL_CONSOLE) {
        FURI_LOG_I(TAG, "USB CDC back to the console");
    }
    if(cb) {
        if(cb->state_callback && connected) {
            cb->state_callback(context, CdcStateConnected);
        }
        if(cb->ctrl_line_callback) {
            cb->ctrl_line_callback(context, (CdcCtrlLine)ctrl_lines);
        }
    }
}

struct usb_cdc_line_coding* furi_hal_cdc_get_port_settings(uint8_t if_num) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    return &cdc.line_coding;
}

uint8_t furi_hal_cdc_get_ctrl_line_state(uint8_t if_num) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    pthread_mutex_lock(&cdc_lock);
    const uint8_t ctrl_lines = cdc.ctrl_lines;
    pthread_mutex_unlock(&cdc_lock);
    return ctrl_lines;
}

void furi_hal_cdc_send(uint8_t if_num, uint8_t* buf, uint16_t len) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    char text[3 * CDC_LOG_BYTES_MAX + 1];
    size_t length = 0;
    text[0] = '\0';
    for(size_t i = 0; i < len && i < CDC_LOG_BYTES_MAX; i++) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, i ? " %02X" : "%02X", buf[i]);
    }
    if(len > CDC_LOG_BYTES_MAX) {
        FURI_LOG_I(TAG, "USB CDC send %s ... (%u bytes)", text, (unsigned)len);
    } else {
        FURI_LOG_I(TAG, "USB CDC send %s", text);
    }
    const CdcSlot owner = cdc_owner();
    if(owner.callbacks && owner.callbacks->tx_ep_callback) {
        owner.callbacks->tx_ep_callback(owner.context);
    }
}

int32_t furi_hal_cdc_receive(uint8_t if_num, uint8_t* buf, uint16_t max_len) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    UNUSED(buf);
    UNUSED(max_len);
    return 0;
}

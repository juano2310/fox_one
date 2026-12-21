#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_usb.h>
#include <furi_hal_version.h>
#include <hid/hid_report.h>
#include <usb/usb_config.h>

#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "furi_hal_usb_i.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"

/* The USB device: TinyUSB (espressif/esp_tinyusb) on the ESP32-S3's USB-OTG
 * controller, one composite device from boot on. Interfaces:
 *
 *   0, 1  CDC-ACM serial port: the firmware log, or an app (furi_hal_usb_cdc.c)
 *   2     HID keyboard, mouse and media keys, report IDs 1 to 3 (furi_hal_usb_hid.c)
 *
 * Only one serial port: the S3's USB-OTG controller runs at most four IN
 * endpoints next to endpoint 0. A serial port needs two (data and
 * notification) and HID one, so a second serial port does not fit next to
 * HID. */

#define TAG "FuriHalUsb"

#define USB_RECONNECT_DELAY_MS 500

/* Espressif's vendor ID with the product ID esp_tinyusb itself gives a device
 * with one CDC and one HID interface (0x4000 | CDC 0x01 | HID 0x04). Espressif
 * keeps 0x4000 to 0x4007 for TinyUSB devices made with its VID, which is fine
 * for development and personal use; a product sold in numbers needs its own
 * PID (Espressif hands them out, github.com/espressif/usb-pids). Other boards
 * running esp_tinyusb with the same interfaces share this ID, so Windows may
 * reuse the driver it picked for them: same interfaces, same drivers. */
#define USB_VID 0x303A
#define USB_PID 0x4005
#define USB_BCD_DEVICE 0x0100

enum {
    UsbItfCdc,
    UsbItfCdcData,
    UsbItfHid,
    UsbItfCount,
};

enum {
    UsbStrLang,
    UsbStrManufacturer,
    UsbStrProduct,
    UsbStrSerial,
    UsbStrCdc,
    UsbStrHid,
    UsbStrCount,
};

#define USB_EP_CDC_NOTIF 0x81
#define USB_EP_CDC_OUT 0x02
#define USB_EP_CDC_IN 0x82
#define USB_EP_HID_IN 0x83

#define USB_HID_EP_SIZE 16 /* report ID and the largest report (8 bytes) */
#define USB_HID_INTERVAL_MS 2 /* Flipper's */

#define USB_CONFIG_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_HID_DESC_LEN)
/* wDescriptorLength of the HID descriptor: after the configuration and CDC
 * descriptors, the HID interface descriptor (9 bytes), then 7 bytes in. */
#define USB_HID_REPORT_LEN_OFFSET (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + 9 + 7)

static const tusb_desc_device_t device_descriptor = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    /* Several functions, grouped with interface associations. */
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = USB_BCD_DEVICE,
    .iManufacturer = UsbStrManufacturer,
    .iProduct = UsbStrProduct,
    .iSerialNumber = UsbStrSerial,
    .bNumConfigurations = 1,
};

/* Not const: the HID report descriptor's length is filled in at start, as
 * lib/hid only exports it as a variable. */
static uint8_t config_descriptor[USB_CONFIG_LEN] = {
    TUD_CONFIG_DESCRIPTOR(1, UsbItfCount, 0, USB_CONFIG_LEN, 0, 500),
    TUD_CDC_DESCRIPTOR(UsbItfCdc, UsbStrCdc, USB_EP_CDC_NOTIF, 8, USB_EP_CDC_OUT, USB_EP_CDC_IN, 64),
    /* Boot keyboard subclass, as Flipper's: a BIOS can use the keyboard. */
    TUD_HID_DESCRIPTOR(
        UsbItfHid,
        UsbStrHid,
        HID_ITF_PROTOCOL_KEYBOARD,
        0,
        USB_EP_HID_IN,
        USB_HID_EP_SIZE,
        USB_HID_INTERVAL_MS),
};

static char serial_number[13]; /* the chip's MAC, 12 hex digits */

static const char* strings[UsbStrCount] = {
    [UsbStrLang] = (const char[]){0x09, 0x04}, /* English (US) */
    [UsbStrManufacturer] = "Fox One",
    [UsbStrProduct] = "Fox One",
    [UsbStrSerial] = serial_number,
    [UsbStrCdc] = "Fox One Serial",
    [UsbStrHid] = "Fox One HID",
};

FuriHalUsbInterface usb_cdc_single;
FuriHalUsbInterface usb_cdc_dual;
FuriHalUsbInterface usb_hid;
FuriHalUsbInterface usb_hid_u2f;
FuriHalUsbInterface usb_ccid;

typedef enum {
    UsbEventAttached,
    UsbEventDetached,
    UsbEventSuspended,
    UsbEventResumed,
} UsbEvent;

static struct {
    bool started;
    bool enabled;
    FuriMessageQueue* events;
    FuriThread* thread;
    TaskHandle_t usb_task;

    /* Only the service thread writes these. */
    bool mounted;
    bool suspended;
    bool connected;

    UsbConfigState config;
    FuriHalUsbInterface* interface;
    FuriHalUsbStateCallback callback;
    void* callback_context;
} usb;

static portMUX_TYPE usb_lock = portMUX_INITIALIZER_UNLOCKED;

void furi_hal_usb_mark_usb_task(void) {
    usb.usb_task = xTaskGetCurrentTaskHandle();
}

bool furi_hal_usb_in_usb_task(void) {
    return usb.usb_task != NULL && xTaskGetCurrentTaskHandle() == usb.usb_task;
}

static void usb_post(UsbEvent event) {
    const uint8_t message = event;
    /* Never block the USB task; a full queue only happens if the service
     * thread is stuck in an app callback, and then the next event catches up. */
    if(furi_message_queue_put(usb.events, &message, 0) != FuriStatusOk) {
        FURI_LOG_W(TAG, "Event %d dropped", event);
    }
}

/* esp_tinyusb calls this from the USB task. */
static void usb_event_callback(tinyusb_event_t* event, void* arg) {
    UNUSED(arg);
    furi_hal_usb_mark_usb_task();
    switch(event->id) {
    case TINYUSB_EVENT_ATTACHED:
        usb_post(UsbEventAttached);
        break;
    case TINYUSB_EVENT_DETACHED:
        usb_post(UsbEventDetached);
        break;
#ifdef CONFIG_TINYUSB_SUSPEND_CALLBACK
    case TINYUSB_EVENT_SUSPENDED:
        usb_post(UsbEventSuspended);
        break;
#endif
#ifdef CONFIG_TINYUSB_RESUME_CALLBACK
    case TINYUSB_EVENT_RESUMED:
        usb_post(UsbEventResumed);
        break;
#endif
    }
}

/* Runs the app callbacks for connection changes, so they never run in the USB
 * task (where waiting for a report to go out would stall) or an interrupt. */
static int32_t usb_service_thread(void* context) {
    UNUSED(context);
    for(;;) {
        uint8_t event;
        if(furi_message_queue_get(usb.events, &event, FuriWaitForever) != FuriStatusOk) {
            continue;
        }
        switch((UsbEvent)event) {
        case UsbEventAttached:
            usb.mounted = true;
            usb.suspended = false;
            break;
        case UsbEventDetached:
            usb.mounted = false;
            usb.suspended = false;
            break;
        case UsbEventSuspended:
            usb.suspended = true;
            break;
        case UsbEventResumed:
            usb.suspended = false;
            break;
        }
        const bool connected = usb.mounted && !usb.suspended;
        if(connected == usb.connected) {
            continue;
        }
        usb.connected = connected;
        FURI_LOG_I(TAG, "%s", connected ? "Host connected" : "Host gone");

        furi_hal_usb_hid_on_connect(connected);
        furi_hal_usb_cdc_on_connect(connected);

        taskENTER_CRITICAL(&usb_lock);
        const FuriHalUsbStateCallback callback = usb.callback;
        void* const callback_context = usb.callback_context;
        taskEXIT_CRITICAL(&usb_lock);
        if(callback) {
            callback(connected ? FuriHalUsbStateEventWakeup : FuriHalUsbStateEventSuspend, callback_context);
        }
    }
    return 0;
}

void furi_hal_usb_init(void) {
    furi_check(!usb.started);
    usb_config_init(&usb.config);
    usb.interface = &usb_cdc_single;
    usb.events = furi_message_queue_alloc(8, sizeof(uint8_t));

    uint8_t mac[6];
    if(esp_efuse_mac_get_default(mac) == ESP_OK) {
        snprintf(
            serial_number, sizeof(serial_number), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        strlcpy(serial_number, "000000000000", sizeof(serial_number));
    }

    furi_check(hid_report_descriptor_size <= 0xFFFF);
    furi_check(config_descriptor[USB_HID_REPORT_LEN_OFFSET - 1] == HID_DESC_TYPE_REPORT);
    config_descriptor[USB_HID_REPORT_LEN_OFFSET] = hid_report_descriptor_size & 0xFF;
    config_descriptor[USB_HID_REPORT_LEN_OFFSET + 1] = hid_report_descriptor_size >> 8;

    furi_hal_usb_hid_init();

    usb.thread = furi_thread_alloc_ex("UsbSrv", 3072, usb_service_thread, NULL);
    furi_thread_set_priority(usb.thread, FuriThreadPriorityHigh);
    furi_thread_start(usb.thread);

    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG(usb_event_callback, NULL);
    config.descriptor.device = &device_descriptor;
    config.descriptor.string = strings;
    config.descriptor.string_count = UsbStrCount;
    config.descriptor.full_speed_config = config_descriptor;
    const esp_err_t err = tinyusb_driver_install(&config);
    if(err != ESP_OK) {
        /* The log goes over this port, so this line reaches nobody; the board
         * still works over Bluetooth. */
        FURI_LOG_E(TAG, "Start failed: %s", esp_err_to_name(err));
        return;
    }
    furi_hal_usb_cdc_init();

    usb.started = true;
    usb.enabled = true;
    FURI_LOG_I(TAG, "Init OK: %04X:%04X, serial %s", USB_VID, USB_PID, serial_number);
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

bool furi_hal_usb_set_config(FuriHalUsbInterface* new_if, void* ctx) {
    UNUSED(ctx); /* usb_hid's FuriHalUsbHidConfig: the USB identity is fixed */
    taskENTER_CRITICAL(&usb_lock);
    const bool done = usb_config_set(&usb.config, usb_config_of(new_if));
    if(done) {
        usb.interface = new_if;
    }
    const bool locked = usb.config.locked;
    taskEXIT_CRITICAL(&usb_lock);
    if(!done) {
        FURI_LOG_W(TAG, "Mode change refused: %s", locked ? "locked" : "Fox One has no such interface");
    }
    return done;
}

FuriHalUsbInterface* furi_hal_usb_get_config(void) {
    taskENTER_CRITICAL(&usb_lock);
    FuriHalUsbInterface* interface = usb.interface;
    taskEXIT_CRITICAL(&usb_lock);
    return interface;
}

void furi_hal_usb_lock(void) {
    taskENTER_CRITICAL(&usb_lock);
    usb.config.locked = true;
    taskEXIT_CRITICAL(&usb_lock);
}

void furi_hal_usb_unlock(void) {
    taskENTER_CRITICAL(&usb_lock);
    usb.config.locked = false;
    taskEXIT_CRITICAL(&usb_lock);
}

bool furi_hal_usb_is_locked(void) {
    taskENTER_CRITICAL(&usb_lock);
    const bool locked = usb.config.locked;
    taskEXIT_CRITICAL(&usb_lock);
    return locked;
}

/* A soft detach: the pull-up goes, the host sees an unplug. TinyUSB reports
 * no unmount for it, so the service thread is told here. */
static void usb_detach(void) {
    tud_disconnect();
    usb_post(UsbEventDetached);
}

void furi_hal_usb_disable(void) {
    if(!usb.started || !usb.enabled) {
        return;
    }
    FURI_LOG_I(TAG, "USB disable");
    usb.enabled = false;
    usb_detach();
}

void furi_hal_usb_enable(void) {
    if(!usb.started || usb.enabled) {
        return;
    }
    usb.enabled = true;
    tud_connect();
    FURI_LOG_I(TAG, "USB enable");
}

void furi_hal_usb_set_state_callback(FuriHalUsbStateCallback cb, void* ctx) {
    taskENTER_CRITICAL(&usb_lock);
    usb.callback = cb;
    usb.callback_context = ctx;
    taskEXIT_CRITICAL(&usb_lock);
}

void furi_hal_usb_reinit(void) {
    if(!usb.started) {
        return;
    }
    FURI_LOG_I(TAG, "USB reinit");
    usb_detach();
    furi_delay_ms(USB_RECONNECT_DELAY_MS);
    usb.enabled = true;
    tud_connect();
}

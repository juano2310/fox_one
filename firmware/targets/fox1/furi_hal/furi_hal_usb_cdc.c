#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_usb_cdc.h>
#include <usb/usb_config.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "furi_hal_usb_i.h"
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"

/* The serial port. It carries the firmware log (the console) until an app sets
 * callbacks; see furi_hal_usb_cdc.h. Every callback here runs in the USB task. */

#define TAG "FuriHalCdc"

#define CDC_SEND_TIMEOUT_MS 100
#define LOG_LINE_MAX 256
#define LOG_WAIT_MS 20

typedef struct {
    CdcCallbacks* callbacks;
    void* context;
} CdcSlot;

static struct {
    bool ready;
    volatile bool connected;
    volatile uint8_t ctrl_lines;
    struct usb_cdc_line_coding line_coding;
    UsbSerialPort port;
    CdcSlot slots[USB_SERIAL_IF_COUNT];

    SemaphoreHandle_t log_mutex;
    char log_line[LOG_LINE_MAX];
} cdc = {
    .line_coding = {.dwDTERate = 115200, .bCharFormat = USB_CDC_1_STOP_BITS, .bParityType = USB_CDC_NO_PARITY, .bDataBits = 8},
    .port = {.owner = USB_SERIAL_CONSOLE},
};

static portMUX_TYPE cdc_lock = portMUX_INITIALIZER_UNLOCKED;

/** The callbacks of the app that has the port, or NULL while the console has it. */
static CdcSlot cdc_owner(void) {
    CdcSlot owner = {0};
    taskENTER_CRITICAL(&cdc_lock);
    if(cdc.port.owner != USB_SERIAL_CONSOLE) {
        owner = cdc.slots[cdc.port.owner];
    }
    taskEXIT_CRITICAL(&cdc_lock);
    return owner;
}

/* ---- the log on the port ---- */

static void log_write(const char* text, size_t size) {
    /* Terminals want CR LF; the log ends lines with LF only. */
    size_t start = 0;
    for(size_t i = 0; i < size; i++) {
        if(text[i] == '\n') {
            tud_cdc_n_write(USB_CDC_PORT, text + start, i - start);
            tud_cdc_n_write(USB_CDC_PORT, "\r\n", 2);
            start = i + 1;
        }
    }
    if(start < size) {
        tud_cdc_n_write(USB_CDC_PORT, text + start, size - start);
    }
}

/* Every ESP-IDF log line (FURI_LOG_*) comes here. It never waits for the
 * computer: with no terminal open (DTR off) TinyUSB keeps the latest bytes of
 * its transmit buffer (CONFIG_TINYUSB_CDC_TX_BUFSIZE), which a terminal gets
 * when it opens; with a terminal that reads too slowly, the rest is dropped. */
static int cdc_log_vprintf(const char* format, va_list args) {
    if(!cdc.ready || cdc.port.owner != USB_SERIAL_CONSOLE) {
        return 0;
    }
    if(xSemaphoreGetMutexHolder(cdc.log_mutex) == xTaskGetCurrentTaskHandle()) {
        return 0; /* something below logged while a line was being written */
    }
    const TickType_t wait = xTaskGetSchedulerState() == taskSCHEDULER_RUNNING ? pdMS_TO_TICKS(LOG_WAIT_MS) : 0;
    if(xSemaphoreTake(cdc.log_mutex, wait) != pdTRUE) {
        return 0;
    }
    const int length = vsnprintf(cdc.log_line, sizeof(cdc.log_line), format, args);
    if(length > 0) {
        size_t size = (size_t)length;
        if(size >= sizeof(cdc.log_line)) {
            size = sizeof(cdc.log_line) - 1;
            cdc.log_line[size - 1] = '\n'; /* cut, but still a line */
        }
        log_write(cdc.log_line, size);
        tud_cdc_n_write_flush(USB_CDC_PORT);
    }
    xSemaphoreGive(cdc.log_mutex);
    return length;
}

/* ---- TinyUSB callbacks ---- */

static void cdc_rx_callback(int itf, cdcacm_event_t* event) {
    UNUSED(event);
    furi_hal_usb_mark_usb_task();
    const CdcSlot owner = cdc_owner();
    if(owner.callbacks == NULL) {
        tud_cdc_n_read_flush(itf); /* typed at the log: nobody reads it */
    } else if(owner.callbacks->rx_ep_callback) {
        owner.callbacks->rx_ep_callback(owner.context);
    }
}

static void cdc_line_state_callback(int itf, cdcacm_event_t* event) {
    UNUSED(itf);
    furi_hal_usb_mark_usb_task();
    const bool dtr = event->line_state_changed_data.dtr;
    const bool rts = event->line_state_changed_data.rts;
    cdc.ctrl_lines = (dtr ? CdcCtrlLineDTR : 0) | (rts ? CdcCtrlLineRTS : 0);
    const CdcSlot owner = cdc_owner();
    if(owner.callbacks && owner.callbacks->ctrl_line_callback) {
        owner.callbacks->ctrl_line_callback(owner.context, (CdcCtrlLine)cdc.ctrl_lines);
    }
}

static void cdc_line_coding_callback(int itf, cdcacm_event_t* event) {
    UNUSED(itf);
    furi_hal_usb_mark_usb_task();
    const cdc_line_coding_t* coding = event->line_coding_changed_data.p_line_coding;
    cdc.line_coding.dwDTERate = coding->bit_rate;
    cdc.line_coding.bCharFormat = coding->stop_bits;
    cdc.line_coding.bParityType = coding->parity;
    cdc.line_coding.bDataBits = coding->data_bits;
    const CdcSlot owner = cdc_owner();
    if(owner.callbacks && owner.callbacks->config_callback) {
        owner.callbacks->config_callback(owner.context, &cdc.line_coding);
    }
}

/* TinyUSB's weak hook (esp_tinyusb does not use it): a transfer went out. */
void tud_cdc_tx_complete_cb(uint8_t itf) {
    UNUSED(itf);
    furi_hal_usb_mark_usb_task();
    const CdcSlot owner = cdc_owner();
    if(owner.callbacks && owner.callbacks->tx_ep_callback) {
        owner.callbacks->tx_ep_callback(owner.context);
    }
}

void furi_hal_usb_cdc_init(void) {
    cdc.log_mutex = xSemaphoreCreateMutex();
    furi_check(cdc.log_mutex);

    const tinyusb_config_cdcacm_t config = {
        .cdc_port = TINYUSB_CDC_ACM_0,
        .callback_rx = cdc_rx_callback,
        .callback_line_state_changed = cdc_line_state_callback,
        .callback_line_coding_changed = cdc_line_coding_callback,
    };
    if(tinyusb_cdcacm_init(&config) != ESP_OK) {
        FURI_LOG_E(TAG, "Serial port failed to start");
        return;
    }
    cdc.ready = true;
    esp_log_set_vprintf(cdc_log_vprintf);
}

void furi_hal_usb_cdc_on_connect(bool connected) {
    cdc.connected = connected;
    if(!connected) {
        cdc.ctrl_lines = 0;
    }
    CdcSlot slots[USB_SERIAL_IF_COUNT];
    taskENTER_CRITICAL(&cdc_lock);
    memcpy(slots, cdc.slots, sizeof(slots));
    taskEXIT_CRITICAL(&cdc_lock);
    for(size_t i = 0; i < USB_SERIAL_IF_COUNT; i++) {
        if(slots[i].callbacks && slots[i].callbacks->state_callback) {
            slots[i].callbacks->state_callback(slots[i].context, connected ? CdcStateConnected : CdcStateDisconnected);
        }
    }
}

/* ---- API ---- */

void furi_hal_cdc_set_callbacks(uint8_t if_num, CdcCallbacks* cb, void* context) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);

    const CdcSlot old = cdc.slots[if_num];
    if(old.callbacks && old.callbacks->state_callback && cdc.connected) {
        old.callbacks->state_callback(old.context, CdcStateDisconnected);
    }

    if(cb && cdc.port.owner == USB_SERIAL_CONSOLE) {
        FURI_LOG_I(TAG, "An app takes the serial port: the log stops here");
    }
    taskENTER_CRITICAL(&cdc_lock);
    const int8_t before = cdc.port.owner;
    cdc.slots[if_num] = (CdcSlot){.callbacks = cb, .context = context};
    const int8_t owner = usb_serial_claim(&cdc.port, if_num, cb != NULL);
    taskEXIT_CRITICAL(&cdc_lock);

    if(before == USB_SERIAL_CONSOLE && owner != USB_SERIAL_CONSOLE && cdc.ready) {
        tud_cdc_n_read_flush(USB_CDC_PORT); /* what was typed at the log is not for the app */
    }
    if(cb) {
        if(cb->state_callback && cdc.connected) {
            cb->state_callback(context, CdcStateConnected);
        }
        if(cb->ctrl_line_callback) {
            cb->ctrl_line_callback(context, (CdcCtrlLine)cdc.ctrl_lines);
        }
    }
    if(before != USB_SERIAL_CONSOLE && owner == USB_SERIAL_CONSOLE) {
        FURI_LOG_I(TAG, "Serial port back to the log");
    }
}

struct usb_cdc_line_coding* furi_hal_cdc_get_port_settings(uint8_t if_num) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    return &cdc.line_coding;
}

uint8_t furi_hal_cdc_get_ctrl_line_state(uint8_t if_num) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    return cdc.ctrl_lines;
}

void furi_hal_cdc_send(uint8_t if_num, uint8_t* buf, uint16_t len) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    if(!cdc.ready) {
        return;
    }
    /* In the USB task (an app callback), waiting would only stall the transfer
     * that makes room. */
    const bool can_wait = !furi_hal_usb_in_usb_task();
    const uint32_t start = furi_get_tick();
    for(;;) {
        const uint32_t written = tud_cdc_n_write(USB_CDC_PORT, buf, len);
        buf += written;
        len -= written;
        tud_cdc_n_write_flush(USB_CDC_PORT);
        if(len == 0 || !can_wait || !cdc.connected || furi_get_tick() - start >= CDC_SEND_TIMEOUT_MS) {
            break;
        }
        furi_delay_ms(1);
    }
}

int32_t furi_hal_cdc_receive(uint8_t if_num, uint8_t* buf, uint16_t max_len) {
    furi_check(if_num < USB_SERIAL_IF_COUNT);
    if(!cdc.ready) {
        return 0;
    }
    return (int32_t)tud_cdc_n_read(USB_CDC_PORT, buf, max_len);
}

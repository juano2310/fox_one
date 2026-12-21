#pragma once

/* The USB serial port (CDC-ACM). Names, signatures and behaviour follow
 * Flipper's furi_hal_usb_cdc.h, so apps ported from it compile unchanged.
 *
 * Fox One has one serial port. By default it carries the firmware's log (the
 * console). Interface numbers 0 and 1 both name it:
 *
 * - An app that sets callbacks on either number takes the port over: the log
 *   stops reaching it, and what the computer sends goes to the app. Clearing
 *   the callbacks (NULL) gives it back to the console. On Flipper an app does
 *   the same on port 0 after closing the CLI, or uses port 1 of usb_cdc_dual
 *   next to the CLI; here both mean "the port", and the log is muted either way.
 * - Callbacks run in the USB task (on Flipper, in the USB interrupt): keep them
 *   short, set a flag or release a semaphore and do the work in a thread.
 * - furi_hal_cdc_send queues all of `len` (Flipper writes one packet of at most
 *   CDC_DATA_SZ bytes) and waits up to 100 ms for room when the computer reads
 *   slowly; what does not fit by then is dropped. tx_ep_callback follows once
 *   the data has gone out.
 * - furi_hal_cdc_receive returns what has arrived, up to max_len, without
 *   waiting (0 when nothing has).
 * - The line coding starts as 115200 8N1 until the computer sets one (Flipper
 *   starts with zeros). */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CDC_DATA_SZ 64

/* Line coding, as libusb_stm32's usb_cdc.h has it. */
#define USB_CDC_1_STOP_BITS 0x00
#define USB_CDC_1_5_STOP_BITS 0x01
#define USB_CDC_2_STOP_BITS 0x02
#define USB_CDC_NO_PARITY 0x00
#define USB_CDC_ODD_PARITY 0x01
#define USB_CDC_EVEN_PARITY 0x02
#define USB_CDC_MARK_PARITY 0x03
#define USB_CDC_SPACE_PARITY 0x04

struct usb_cdc_line_coding {
    uint32_t dwDTERate; /* bits per second */
    uint8_t bCharFormat; /* USB_CDC_*_STOP_BITS */
    uint8_t bParityType; /* USB_CDC_*_PARITY */
    uint8_t bDataBits; /* 5, 6, 7, 8 or 16 */
} __attribute__((packed));

typedef enum {
    CdcStateDisconnected,
    CdcStateConnected,
} CdcState;

typedef enum {
    CdcCtrlLineDTR = (1 << 0),
    CdcCtrlLineRTS = (1 << 1),
} CdcCtrlLine;

typedef struct {
    void (*tx_ep_callback)(void* context);
    void (*rx_ep_callback)(void* context);
    void (*state_callback)(void* context, CdcState state);
    void (*ctrl_line_callback)(void* context, CdcCtrlLine ctrl_lines);
    void (*config_callback)(void* context, struct usb_cdc_line_coding* config);
} CdcCallbacks;

/** Take the port (cb not NULL) or give it back to the console (NULL). if_num is 0 or 1. */
void furi_hal_cdc_set_callbacks(uint8_t if_num, CdcCallbacks* cb, void* context);

struct usb_cdc_line_coding* furi_hal_cdc_get_port_settings(uint8_t if_num);

/** CdcCtrlLine bits the computer last set. */
uint8_t furi_hal_cdc_get_ctrl_line_state(uint8_t if_num);

void furi_hal_cdc_send(uint8_t if_num, uint8_t* buf, uint16_t len);

int32_t furi_hal_cdc_receive(uint8_t if_num, uint8_t* buf, uint16_t max_len);

#ifdef __cplusplus
}
#endif

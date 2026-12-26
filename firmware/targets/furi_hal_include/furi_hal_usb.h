#pragma once

/* The USB device. Names, signatures and behaviour follow Flipper's
 * furi_hal_usb.h, so apps ported from it compile unchanged.
 *
 * How Fox One differs: it is always one composite USB device, a serial port
 * (CDC-ACM) and a HID keyboard, mouse and media-key interface, from boot on.
 * Flipper switches between whole configurations instead. Here:
 *
 * - furi_hal_usb_set_config succeeds for usb_cdc_single, usb_cdc_dual, usb_hid
 *   and NULL without re-enumerating, because the device already has what they
 *   offer. It only records the choice for furi_hal_usb_get_config. NULL does
 *   not detach the device. It fails for usb_hid_u2f, usb_ccid and interfaces
 *   an app defines itself, which Fox One cannot present. The lock works as on
 *   Flipper: set_config is refused while locked.
 * - The ESP32-S3 has endpoints for one serial port next to the HID interface,
 *   so usb_cdc_dual's second port is the same port as the first: see
 *   furi_hal_usb_cdc.h.
 * - usb_hid's FuriHalUsbHidConfig (custom VID, PID and names) is ignored: the
 *   USB identity is fixed (VID 0x303A, product "Fox One").
 * - The state callback gets Wakeup when a host configures the device or wakes
 *   it, and Suspend when the host suspends it, unplugs it or
 *   furi_hal_usb_disable detaches it. Reset and DescriptorRequest are not
 *   reported. It runs in a thread of its own, never in an interrupt. */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Flipper's USB stack (libusb_stm32) types. Fox One has no such stack; they are
 * declared so an app's own interface still compiles (set_config refuses it). */
typedef struct _usbd_device usbd_device;
struct usb_device_descriptor;

typedef struct FuriHalUsbInterface FuriHalUsbInterface;

struct FuriHalUsbInterface {
    void (*init)(usbd_device* dev, FuriHalUsbInterface* intf, void* ctx);
    void (*deinit)(usbd_device* dev);
    void (*wakeup)(usbd_device* dev);
    void (*suspend)(usbd_device* dev);

    struct usb_device_descriptor* dev_descr;

    void* str_manuf_descr;
    void* str_prod_descr;
    void* str_serial_descr;

    void* cfg_descr;
};

/** USB device interface modes. Only their addresses matter on Fox One. */
extern FuriHalUsbInterface usb_cdc_single;
extern FuriHalUsbInterface usb_cdc_dual;
extern FuriHalUsbInterface usb_hid;
/** Not available on Fox One: furi_hal_usb_set_config refuses them. */
extern FuriHalUsbInterface usb_hid_u2f;
extern FuriHalUsbInterface usb_ccid;

typedef enum {
    FuriHalUsbStateEventReset,
    FuriHalUsbStateEventWakeup,
    FuriHalUsbStateEventSuspend,
    FuriHalUsbStateEventDescriptorRequest,
} FuriHalUsbStateEvent;

typedef void (*FuriHalUsbStateCallback)(FuriHalUsbStateEvent state, void* context);

/** Start the USB device (called by furi_hal_init). */
void furi_hal_usb_init(void);

/**
 * Set USB device configuration.
 *
 * @param      new_if  new USB device mode
 * @param      ctx     context passed to device mode init function (ignored)
 * @return     true: the configuration is in use. false: the switch is locked,
 *             or Fox One has no such configuration.
 */
bool furi_hal_usb_set_config(FuriHalUsbInterface* new_if, void* ctx);

/** The configuration last set (usb_cdc_single at start). */
FuriHalUsbInterface* furi_hal_usb_get_config(void);

/** Lock USB device mode switch. */
void furi_hal_usb_lock(void);

/** Unlock USB device mode switch. */
void furi_hal_usb_unlock(void);

/** Check if USB device mode switch locked. */
bool furi_hal_usb_is_locked(void);

/** Disable USB device: detach from the host (the serial console goes too). */
void furi_hal_usb_disable(void);

/** Enable USB device: attach again after furi_hal_usb_disable. */
void furi_hal_usb_enable(void);

/** Set USB state callback (NULL to stop). */
void furi_hal_usb_set_state_callback(FuriHalUsbStateCallback cb, void* ctx);

/** Restart USB device: detach, wait half a second, attach. */
void furi_hal_usb_reinit(void);

#ifdef __cplusplus
}
#endif

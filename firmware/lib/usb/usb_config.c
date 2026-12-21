#include "usb_config.h"

void usb_config_init(UsbConfigState* state) {
    state->current = UsbConfigCdcSingle;
    state->locked = false;
}

bool usb_config_set(UsbConfigState* state, UsbConfig config) {
    if(state->locked || config == UsbConfigUnsupported) {
        return false;
    }
    state->current = config;
    return true;
}

void usb_serial_init(UsbSerialPort* port) {
    for(int i = 0; i < USB_SERIAL_IF_COUNT; i++) {
        port->claimed[i] = false;
    }
    port->owner = USB_SERIAL_CONSOLE;
}

int8_t usb_serial_claim(UsbSerialPort* port, uint8_t if_num, bool claim) {
    if(if_num >= USB_SERIAL_IF_COUNT) {
        return port->owner;
    }
    port->claimed[if_num] = claim;
    if(claim) {
        port->owner = (int8_t)if_num;
    } else if(port->owner == (int8_t)if_num) {
        const uint8_t other = if_num ^ 1;
        port->owner = port->claimed[other] ? (int8_t)other : USB_SERIAL_CONSOLE;
    }
    return port->owner;
}

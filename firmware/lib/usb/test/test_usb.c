/* Host tests for the USB bookkeeping. Built and run by `make -C targets/host unit`. */
#include <stdio.h>

#include <usb/usb_config.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        checks++;                                                       \
        if(!(condition)) {                                              \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                               \
    } while(0)

static void test_config(void) {
    UsbConfigState state;
    usb_config_init(&state);
    CHECK(state.current == UsbConfigCdcSingle);
    CHECK(!state.locked);

    /* What a ported BadUSB does: switch to HID, then back to what was there. */
    const UsbConfig previous = state.current;
    CHECK(usb_config_set(&state, UsbConfigHid));
    CHECK(state.current == UsbConfigHid);
    CHECK(usb_config_set(&state, previous));
    CHECK(state.current == UsbConfigCdcSingle);

    /* NULL (no interface) and the dual serial configuration are accepted. */
    CHECK(usb_config_set(&state, UsbConfigNone));
    CHECK(state.current == UsbConfigNone);
    CHECK(usb_config_set(&state, UsbConfigCdcDual));
    CHECK(state.current == UsbConfigCdcDual);

    /* U2F, CCID and an app's own interface: refused, nothing changes. */
    CHECK(!usb_config_set(&state, UsbConfigUnsupported));
    CHECK(state.current == UsbConfigCdcDual);

    /* Locked: every change is refused until unlocked (Flipper's rule). */
    state.locked = true;
    CHECK(!usb_config_set(&state, UsbConfigHid));
    CHECK(!usb_config_set(&state, UsbConfigCdcSingle));
    CHECK(state.current == UsbConfigCdcDual);
    state.locked = false;
    CHECK(usb_config_set(&state, UsbConfigHid));
}

static void test_serial(void) {
    UsbSerialPort port;
    usb_serial_init(&port);
    CHECK(port.owner == USB_SERIAL_CONSOLE);

    /* An app on number 0 takes the port from the console and gives it back. */
    CHECK(usb_serial_claim(&port, 0, true) == 0);
    CHECK(usb_serial_claim(&port, 0, false) == USB_SERIAL_CONSOLE);

    /* Number 1 names the same port. */
    CHECK(usb_serial_claim(&port, 1, true) == 1);
    CHECK(usb_serial_claim(&port, 1, false) == USB_SERIAL_CONSOLE);

    /* Both claimed: the latest wins, and the other gets it back when it lets go. */
    CHECK(usb_serial_claim(&port, 1, true) == 1);
    CHECK(usb_serial_claim(&port, 0, true) == 0);
    CHECK(usb_serial_claim(&port, 0, false) == 1);
    CHECK(usb_serial_claim(&port, 1, false) == USB_SERIAL_CONSOLE);

    /* Releasing a number that is not the owner changes nothing. */
    CHECK(usb_serial_claim(&port, 0, true) == 0);
    CHECK(usb_serial_claim(&port, 1, false) == 0);
    /* Claiming twice and releasing once lets go. */
    CHECK(usb_serial_claim(&port, 0, true) == 0);
    CHECK(usb_serial_claim(&port, 0, false) == USB_SERIAL_CONSOLE);

    /* Numbers Flipper does not have are ignored. */
    CHECK(usb_serial_claim(&port, 2, true) == USB_SERIAL_CONSOLE);
}

int main(void) {
    test_config();
    test_serial();
    printf("usb: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

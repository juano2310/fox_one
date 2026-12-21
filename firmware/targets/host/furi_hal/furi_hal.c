#include <furi.h>
#include <furi_hal.h>

/* Host target: every peripheral is simulated, so the services and
 * applications can run and be tested on a PC. See the firmware README. */

void furi_hal_init(void) {
    furi_hal_bus_init();
    furi_hal_usb_init();
    furi_hal_nfc_init();
    FURI_LOG_I("FuriHal", "Host target: simulated hardware");
}

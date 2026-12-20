#include <flipper.h>
#include <furi.h>
#include <furi_hal.h>

/* ESP-IDF calls app_main() once the RTOS is running. From here on the
 * firmware is furi threads: services first, applications when the phone asks. */
void app_main(void) {
    furi_init();
    furi_hal_init();
    flipper_init();
}

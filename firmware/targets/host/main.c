#include <unistd.h>

#include <flipper.h>
#include <furi.h>
#include <furi_hal.h>

/* The same three calls as main/main.c, started by the OS instead of ESP-IDF. */
int main(void) {
    furi_init();
    furi_hal_init();
    flipper_init();
    for(;;) {
        pause(); /* the services run in their own threads */
    }
}

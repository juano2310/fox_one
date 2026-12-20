#include <furi.h>
#include <furi_hal_light.h>

void furi_hal_light_set(bool on) {
    FURI_LOG_D("FuriHalLight", "LED %s", on ? "on" : "off");
    UNUSED(on);
}

#include <furi_hal_power.h>

/* A battery that sits at 87 %. */
bool furi_hal_power_get_info(FuriHalPowerInfo* info) {
    info->gauge_present = true;
    info->percent = 87;
    info->millivolts = 4012;
    info->charging = false;
    return true;
}

#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_h2.h>

/* A pretend radio that hears two networks. There is nothing to flash on a PC,
 * so the bridge reports itself unavailable. */

static bool started;

bool furi_hal_h2_start(void) {
    furi_delay_ms(150);
    started = true;
    return true;
}

void furi_hal_h2_stop(void) {
    started = false;
}

const char* furi_hal_h2_get_version(void) {
    return started ? "fox-h2 0.1.0" : "";
}

bool furi_hal_h2_command(const char* command, FuriHalH2LineCallback callback, void* context, uint32_t timeout_ms) {
    UNUSED(timeout_ms);
    if(!started) {
        return false;
    }
    if(strcmp(command, "ping") == 0) {
        callback("pong fox-h2 0.1.0", context);
        return true;
    }
    if(strcmp(command, "scan") == 0) {
        furi_delay_ms(400);
        callback("beacon ch=15 pan=1A62 addr=0000 rssi=-52 lqi=180 permit=0 proto=zigbee", context);
        callback("beacon ch=25 pan=FACE addr=8E2A5D0C11D3F4A7 rssi=-71 lqi=96 permit=1 proto=thread", context);
        return true;
    }
    if(strcmp(command, "energy") == 0) {
        static const int8_t levels[16] = {-95, -94, -96, -90, -61, -88, -95, -96, -93, -95, -97, -94, -92, -96, -70, -95};
        char line[32];
        for(int i = 0; i < 16; i++) {
            snprintf(line, sizeof(line), "energy ch=%d dbm=%d", 11 + i, levels[i]);
            callback(line, context);
        }
        return true;
    }
    return false;
}

bool furi_hal_h2_bridge_start(void) {
    return false;
}

void furi_hal_h2_bridge_stop(void) {
}

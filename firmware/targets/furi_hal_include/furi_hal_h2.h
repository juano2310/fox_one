#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The 802.15.4 co-processor (an ESP32-H2 running firmware/h2). It is kept in
 * reset until an application starts it, and driven with text commands. */

typedef void (*FuriHalH2LineCallback)(const char* line, void* context);

/** Release the radio from reset and wait until it answers. False if it never does. */
bool furi_hal_h2_start(void);
/** Put the radio back in reset. */
void furi_hal_h2_stop(void);
/** The version text from the radio's answer to the last furi_hal_h2_start(), or "". */
const char* furi_hal_h2_get_version(void);

/**
 * Send one command and hand every answer line (without its '$') to `callback`,
 * until the radio says it is done. False on timeout.
 */
bool furi_hal_h2_command(const char* command, FuriHalH2LineCallback callback, void* context, uint32_t timeout_ms);

/**
 * Flashing bridge: restart the radio into its boot loader and pass bytes
 * between it and the board's USB port, so a computer can load firmware/h2
 * with the usual tools. The board's own log is silent while the bridge is on.
 * False if the target has no such bridge.
 */
bool furi_hal_h2_bridge_start(void);
/** Close the bridge and restart the radio normally. */
void furi_hal_h2_bridge_stop(void);

#ifdef __cplusplus
}
#endif

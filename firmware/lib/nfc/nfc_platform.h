#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <drivers/pn532.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Fox One only (not in Flipper's SDK): how lib/nfc reaches the hardware and
 * the RTOS without depending on either, so the library also builds and runs
 * on a PC. The HAL registers one at start-up (furi_hal_nfc_init); the unit
 * tests register their own, backed by the simulated PN532.
 */
typedef struct NfcPlatformThread NfcPlatformThread;

typedef struct {
    /** Reserve the controller and power it up. NULL if it is busy or does not answer. */
    const Pn532* (*acquire)(void);
    /** Give it back (it may be powered down). */
    void (*release)(void);
    /** Start `body(context)` on a new thread. */
    NfcPlatformThread* (*thread_start)(const char* name, uint32_t stack_size, int32_t (*body)(void* context), void* context);
    /** Wait for the thread to end and free it. */
    void (*thread_join)(NfcPlatformThread* thread);
    void (*delay_ms)(uint32_t milliseconds);
    uint32_t (*get_tick_ms)(void);
} NfcPlatform;

void nfc_platform_set(const NfcPlatform* platform);
/** The registered platform; NULL if none. */
const NfcPlatform* nfc_platform_get(void);

#ifdef __cplusplus
}
#endif

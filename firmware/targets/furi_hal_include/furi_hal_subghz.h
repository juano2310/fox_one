#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Two CC1101 radios: one module tuned for 433 MHz, one for 868/915 MHz. */

typedef enum {
    FuriHalSubGhzRadio433,
    FuriHalSubGhzRadio915,
    FuriHalSubGhzRadioCount,
} FuriHalSubGhzRadio;

/** Reset a radio and read its part number and version. False if it does not answer. */
bool furi_hal_subghz_probe(FuriHalSubGhzRadio radio, uint8_t* partnum, uint8_t* version);

/** True for frequencies one of the two radios can be tuned to. */
bool furi_hal_subghz_is_frequency_valid(uint32_t frequency_hz);

/** Tune the radio that covers `frequency_hz` and put it in receive. The other radio is idled. */
bool furi_hal_subghz_rx(uint32_t frequency_hz);

/** Signal strength at the tuned frequency, in dBm. Valid only while receiving. */
int16_t furi_hal_subghz_get_rssi(void);

/** Idle both radios. */
void furi_hal_subghz_idle(void);

/*
 * Asynchronous on/off-keyed signals: what remotes, sockets and sensors send.
 * Timings are signed microseconds: positive = carrier on, negative = off.
 */

/** Start capturing at a frequency. Replaces furi_hal_subghz_rx(); the RSSI still reads. */
bool furi_hal_subghz_start_async_rx(uint32_t frequency_hz);
/**
 * Fetch captured timings, waiting up to timeout_ms for the first. With no
 * signal a receiver outputs noise, so expect a steady stream. A silence
 * longer than about 30 ms arrives as one negative timing of that length.
 */
size_t furi_hal_subghz_async_rx_read(int32_t* timings, size_t max, uint32_t timeout_ms);
void furi_hal_subghz_stop_async_rx(void);

/** Transmission is limited to the licence-free bands the board's radios cover. */
bool furi_hal_subghz_is_tx_allowed(uint32_t frequency_hz);
/** Send the timings `repeat` times. Blocks until done. Stops any capture. */
bool furi_hal_subghz_tx(uint32_t frequency_hz, const int32_t* timings, size_t count, uint32_t repeat);

#ifdef __cplusplus
}
#endif

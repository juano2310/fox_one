#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <subghz/devices/preset.h>
#include <toolbox/level_duration.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Two CC1101 radios: one for 300-348 and 387-464 MHz ("433"), one for
 * 779-928 MHz ("915"). The first part of this header is Flipper's
 * furi_hal_subghz API, with Flipper's names, signatures and call order
 * (reset, load a preset, set the frequency, then rx/tx or async): both radios
 * sit behind it as one device. Presets and registers are written to both
 * radios; furi_hal_subghz_set_frequency() picks the radio that covers the
 * frequency, idles the other, and every later call goes to that radio.
 *
 * Differences from a Flipper, all documented in docs/hardware/radio.md:
 * - no RF switch (each radio has its own antenna path): set_path does nothing;
 * - no GPIO header: set_async_mirror_pin is ignored and get_data_gpio is NULL;
 * - async RX callbacks run in a thread fed by the RMT capture, not in an
 *   interrupt, a few milliseconds behind the air;
 * - the async TX callback runs in the RMT refill interrupt, like Flipper's
 *   DMA interrupt: keep it short and do not block in it.
 */

/* Opaque here: Fox One has no GPIO header to mirror the signal to. */
typedef struct GpioPin GpioPin;

#define FURI_HAL_SUBGHZ_ASYNC_TX_BUFFER_FULL (256u)
#define FURI_HAL_SUBGHZ_ASYNC_TX_BUFFER_HALF (FURI_HAL_SUBGHZ_ASYNC_TX_BUFFER_FULL / 2)
#define FURI_HAL_SUBGHZ_ASYNC_TX_GUARD_TIME (999u)

/** Flipper's antenna paths. Fox One has none to switch: accepted and ignored. */
typedef enum {
    FuriHalSubGhzPathIsolate,
    FuriHalSubGhzPath433,
    FuriHalSubGhzPath315,
    FuriHalSubGhzPath868,
} FuriHalSubGhzPath;

/** Ignored: no GPIO header. */
void furi_hal_subghz_set_async_mirror_pin(const GpioPin* pin);
/** NULL: the data pins are not reachable. */
const GpioPin* furi_hal_subghz_get_data_gpio(void);

/** Check both radios answer and put them to sleep. Safe to call more than once. */
void furi_hal_subghz_init(void);
/** Idle, then power down both radios. Registers survive; the PATABLE does not. */
void furi_hal_subghz_sleep(void);
/** Part number and version of both radios to the log. */
void furi_hal_subghz_dump_state(void);

/** Reset both radios, then write register/value pairs (ending 0, 0) and the 8-byte PATABLE after them. */
void furi_hal_subghz_load_custom_preset(const uint8_t* preset_data);
/** Reset both radios, then write register/value pairs (ending 0, 0). */
void furi_hal_subghz_load_registers(const uint8_t* data);
void furi_hal_subghz_load_patable(const uint8_t data[8]);

/* Packet mode (the CC1101 FIFO). A variable-length packet: length byte, then data. */
void furi_hal_subghz_write_packet(const uint8_t* data, uint8_t size);
bool furi_hal_subghz_rx_pipe_not_empty(void);
bool furi_hal_subghz_is_rx_data_crc_valid(void);
/** Reads the length byte, then that many bytes (at most 64). */
void furi_hal_subghz_read_packet(uint8_t* data, uint8_t* size);
void furi_hal_subghz_flush_rx(void);
void furi_hal_subghz_flush_tx(void);

/** Power down both radios (SPWD). */
void furi_hal_subghz_shutdown(void);
/** Reset both radios (SRES). Registers and PATABLE go back to their defaults. */
void furi_hal_subghz_reset(void);
/** Idle both radios. */
void furi_hal_subghz_idle(void);
/** Receive on the selected radio. */
void furi_hal_subghz_rx(void);
/** Transmit on the selected radio. False if the frequency set last is outside the bands open to transmit. */
bool furi_hal_subghz_tx(void);
/** Signal strength on the selected radio, dBm. */
float furi_hal_subghz_get_rssi(void);
/** Link quality of the last packet, 0-127 (lower is better). */
uint8_t furi_hal_subghz_get_lqi(void);

/** True for 300-348, 387-464 and 779-928 MHz. */
bool furi_hal_subghz_is_frequency_valid(uint32_t value);
/** As furi_hal_subghz_set_frequency(): there is no path to set. */
uint32_t furi_hal_subghz_set_frequency_and_path(uint32_t value);
/** Select the radio for `value`, tune and calibrate it. Returns the frequency actually set. */
uint32_t furi_hal_subghz_set_frequency(uint32_t value);
/** Ignored: no RF switch. */
void furi_hal_subghz_set_path(FuriHalSubGhzPath path);

/** Called with each level of the demodulated signal and how long it lasted, in microseconds. */
typedef void (*FuriHalSubGhzCaptureCallback)(bool level, uint32_t duration, void* context);
/** Receive on the selected radio and report its GDO0 to `callback` from a capture thread. */
void furi_hal_subghz_start_async_rx(FuriHalSubGhzCaptureCallback callback, void* context);
void furi_hal_subghz_stop_async_rx(void);

/** Asked for the next level of the signal; level_duration_reset() ends it. Runs in an interrupt. */
typedef LevelDuration (*FuriHalSubGhzAsyncTxCallback)(void* context);
/** Transmit on the selected radio, keying GDO0 with what `callback` yields. False if not allowed. */
bool furi_hal_subghz_start_async_tx(FuriHalSubGhzAsyncTxCallback callback, void* context);
/** True once the callback has ended the signal and it has gone out. */
bool furi_hal_subghz_is_async_tx_complete(void);
void furi_hal_subghz_stop_async_tx(void);

/*
 * Fox One additions.
 */

typedef enum {
    FuriHalSubGhzRadio433,
    FuriHalSubGhzRadio915,
    FuriHalSubGhzRadioCount,
} FuriHalSubGhzRadio;

/** Reset a radio and read its part number and version. False if it does not answer. */
bool furi_hal_subghz_probe(FuriHalSubGhzRadio radio, uint8_t* partnum, uint8_t* version);
/** The radio furi_hal_subghz_set_frequency() selected last (433 until then). */
FuriHalSubGhzRadio furi_hal_subghz_get_radio(void);
/** Transmission is limited to licence-free bands the radios cover (Flipper's region check). */
bool furi_hal_subghz_is_tx_allowed(uint32_t frequency_hz);

/*
 * Captures and playback for the built-in app: OOK at 650 kHz, timings as
 * signed microseconds (positive = carrier on, negative = off).
 */

/** Load the OOK 650 kHz preset, tune the radio for the frequency and capture its output. */
bool furi_hal_subghz_capture_start(uint32_t frequency_hz);
/**
 * Fetch captured timings, waiting up to timeout_ms for the first. With no
 * signal a receiver outputs noise, so expect a steady stream. A silence
 * longer than about 30 ms arrives as one negative timing of that length.
 */
size_t furi_hal_subghz_capture_read(int32_t* timings, size_t max, uint32_t timeout_ms);
void furi_hal_subghz_capture_stop(void);
/** Send the timings `repeat` times with OOK. Blocks until done. Stops any capture. */
bool furi_hal_subghz_tx_timings(uint32_t frequency_hz, const int32_t* timings, size_t count, uint32_t repeat);

#ifdef __cplusplus
}
#endif

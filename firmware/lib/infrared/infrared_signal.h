#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Infrared signals: decoding and encoding of the NEC family, raw signals for
 * everything else, and the .ir remote file (a list of named buttons).
 *
 * Timings are signed microseconds: positive = IR on (mark), negative = off.
 */
#define INFRARED_RAW_MAX 512
#define INFRARED_NAME_MAX 21
#define INFRARED_CARRIER_HZ 38000
#define INFRARED_DUTY_PERCENT 33

typedef struct {
    char protocol[12]; /* "NEC", "NECext" or "Samsung32" */
    uint32_t address;
    uint32_t command;
} InfraredMessage;

typedef struct {
    char name[INFRARED_NAME_MAX + 1];
    bool is_raw;
    InfraredMessage message; /* when !is_raw */
    uint32_t frequency; /* when is_raw */
    uint8_t duty_percent;
    size_t timings_count;
    int32_t timings[INFRARED_RAW_MAX];
} InfraredSignal;

/** Recognise one captured signal. False if it is none of the known protocols. */
bool infrared_decode(const int32_t* timings, size_t count, InfraredMessage* message);
/** The timings of one message. Returns the count, 0 if unknown protocol or no room. */
size_t infrared_encode(const InfraredMessage* message, int32_t* timings, size_t max);

/**
 * Fill a signal from a capture: parsed when a protocol is recognised, raw
 * otherwise. False if the capture is too short or too long to be a signal.
 */
bool infrared_signal_from_capture(InfraredSignal* signal, const int32_t* timings, size_t count);
/** What to transmit for a signal: its own timings, or the encoded message. */
size_t infrared_signal_get_timings(const InfraredSignal* signal, int32_t* timings, size_t max);

/** Add a button to a remote file, creating the file if needed. */
bool infrared_file_append(const char* path, const InfraredSignal* signal);
/** The number of buttons in a remote file; names[i] receives each name. -1 if the file is not a remote. */
int infrared_file_list(const char* path, char names[][INFRARED_NAME_MAX + 1], size_t max);
/** Read the button at `index`. */
bool infrared_file_read(const char* path, size_t index, InfraredSignal* signal);

#ifdef __cplusplus
}
#endif

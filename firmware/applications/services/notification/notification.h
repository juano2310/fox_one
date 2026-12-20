#pragma once

#include <furi.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The notification service. A Flipper answers with its LED, vibration motor
 * and speaker. This board has one LED, so a sequence blinks it and is also
 * sent to the phone, which turns it into haptic feedback.
 */
#define RECORD_NOTIFICATION "notification"

typedef struct NotificationApp NotificationApp;

typedef struct {
    const char* name; /* sent to the phone: "success", "error" or "single" */
    uint8_t blinks;
    uint16_t blink_ms;
} NotificationSequence;

extern const NotificationSequence sequence_success;
extern const NotificationSequence sequence_error;
extern const NotificationSequence sequence_single_vibro;

/** Queue a sequence and return at once. */
void notification_message(NotificationApp* app, const NotificationSequence* sequence);

#ifdef __cplusplus
}
#endif

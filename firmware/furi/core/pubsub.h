#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FuriPubSub FuriPubSub;
typedef struct FuriPubSubSubscription FuriPubSubSubscription;

/** Runs in the publisher's thread. */
typedef void (*FuriPubSubCallback)(const void* message, void* context);

FuriPubSub* furi_pubsub_alloc(void);
void furi_pubsub_free(FuriPubSub* pubsub);
FuriPubSubSubscription* furi_pubsub_subscribe(FuriPubSub* pubsub, FuriPubSubCallback callback, void* context);
void furi_pubsub_unsubscribe(FuriPubSub* pubsub, FuriPubSubSubscription* subscription);
void furi_pubsub_publish(FuriPubSub* pubsub, const void* message);

#ifdef __cplusplus
}
#endif

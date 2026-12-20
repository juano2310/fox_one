#include "pubsub.h"

#include <stdlib.h>

#include "check.h"
#include "mutex.h"

struct FuriPubSubSubscription {
    FuriPubSubCallback callback;
    void* context;
    FuriPubSubSubscription* next;
};

struct FuriPubSub {
    FuriPubSubSubscription* head;
    FuriMutex* mutex;
};

FuriPubSub* furi_pubsub_alloc(void) {
    FuriPubSub* pubsub = calloc(1, sizeof(FuriPubSub));
    furi_check(pubsub);
    pubsub->mutex = furi_mutex_alloc(FuriMutexTypeRecursive);
    return pubsub;
}

void furi_pubsub_free(FuriPubSub* pubsub) {
    furi_check(pubsub);
    furi_check(pubsub->head == NULL);
    furi_mutex_free(pubsub->mutex);
    free(pubsub);
}

FuriPubSubSubscription* furi_pubsub_subscribe(FuriPubSub* pubsub, FuriPubSubCallback callback, void* context) {
    furi_check(pubsub && callback);
    FuriPubSubSubscription* subscription = malloc(sizeof(FuriPubSubSubscription));
    furi_check(subscription);
    subscription->callback = callback;
    subscription->context = context;
    furi_check(furi_mutex_acquire(pubsub->mutex, FuriWaitForever) == FuriStatusOk);
    subscription->next = pubsub->head;
    pubsub->head = subscription;
    furi_mutex_release(pubsub->mutex);
    return subscription;
}

void furi_pubsub_unsubscribe(FuriPubSub* pubsub, FuriPubSubSubscription* subscription) {
    furi_check(pubsub && subscription);
    furi_check(furi_mutex_acquire(pubsub->mutex, FuriWaitForever) == FuriStatusOk);
    FuriPubSubSubscription** link = &pubsub->head;
    while(*link && *link != subscription) {
        link = &(*link)->next;
    }
    furi_check(*link == subscription);
    *link = subscription->next;
    furi_mutex_release(pubsub->mutex);
    free(subscription);
}

void furi_pubsub_publish(FuriPubSub* pubsub, const void* message) {
    furi_check(pubsub);
    furi_check(furi_mutex_acquire(pubsub->mutex, FuriWaitForever) == FuriStatusOk);
    for(FuriPubSubSubscription* s = pubsub->head; s; s = s->next) {
        s->callback(message, s->context);
    }
    furi_mutex_release(pubsub->mutex);
}

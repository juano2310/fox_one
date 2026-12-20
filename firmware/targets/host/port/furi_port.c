/* Furi on POSIX threads: the same API as furi/core on FreeRTOS, so services
 * and applications run unmodified on a PC. Used by the host target only. */

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <furi.h>

/* ---- check ---- */

void __furi_crash(const char* file, int line, const char* message) {
    fprintf(stderr, "E furi: CRASH %s:%d: %s\n", file ? file : "?", line, message ? message : "");
    fflush(stderr);
    abort();
}

/* ---- kernel ---- */

static void deadline_after(struct timespec* ts, uint32_t milliseconds) {
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec += milliseconds / 1000;
    ts->tv_nsec += (long)(milliseconds % 1000) * 1000000L;
    if(ts->tv_nsec >= 1000000000L) {
        ts->tv_sec += 1;
        ts->tv_nsec -= 1000000000L;
    }
}

bool furi_kernel_is_irq(void) {
    return false;
}

uint32_t furi_get_tick(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

uint32_t furi_ms_to_ticks(uint32_t milliseconds) {
    return milliseconds;
}

void furi_delay_ms(uint32_t milliseconds) {
    usleep((useconds_t)milliseconds * 1000);
}

void furi_delay_us(uint32_t microseconds) {
    usleep(microseconds);
}

/* ---- mutex ---- */

struct FuriMutex {
    pthread_mutex_t handle;
};

FuriMutex* furi_mutex_alloc(FuriMutexType type) {
    FuriMutex* instance = malloc(sizeof(FuriMutex));
    furi_check(instance);
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, type == FuriMutexTypeRecursive ? PTHREAD_MUTEX_RECURSIVE : PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_init(&instance->handle, &attr);
    pthread_mutexattr_destroy(&attr);
    return instance;
}

void furi_mutex_free(FuriMutex* instance) {
    furi_check(instance);
    pthread_mutex_destroy(&instance->handle);
    free(instance);
}

FuriStatus furi_mutex_acquire(FuriMutex* instance, uint32_t timeout) {
    furi_check(instance);
    int result;
    if(timeout == FuriWaitForever) {
        result = pthread_mutex_lock(&instance->handle);
    } else {
        struct timespec ts;
        deadline_after(&ts, timeout);
        result = pthread_mutex_timedlock(&instance->handle, &ts);
    }
    /* An error-checking mutex reports a second lock by its owner instead of hanging. */
    furi_check(result != EDEADLK);
    return result == 0 ? FuriStatusOk : FuriStatusErrorTimeout;
}

FuriStatus furi_mutex_release(FuriMutex* instance) {
    furi_check(instance);
    return pthread_mutex_unlock(&instance->handle) == 0 ? FuriStatusOk : FuriStatusErrorResource;
}

/* ---- a byte ring shared by the message queue and the stream buffer ---- */

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t readable;
    pthread_cond_t writable;
    uint8_t* data;
    size_t capacity;
    size_t head;
    size_t used;
} Ring;

static Ring* ring_alloc(size_t capacity) {
    Ring* ring = calloc(1, sizeof(Ring));
    furi_check(ring);
    ring->data = malloc(capacity);
    furi_check(ring->data);
    ring->capacity = capacity;
    pthread_mutex_init(&ring->lock, NULL);
    pthread_cond_init(&ring->readable, NULL);
    pthread_cond_init(&ring->writable, NULL);
    return ring;
}

static void ring_free(Ring* ring) {
    pthread_mutex_destroy(&ring->lock);
    pthread_cond_destroy(&ring->readable);
    pthread_cond_destroy(&ring->writable);
    free(ring->data);
    free(ring);
}

static void ring_put(Ring* ring, const uint8_t* data, size_t length) {
    for(size_t i = 0; i < length; i++) {
        ring->data[(ring->head + ring->used + i) % ring->capacity] = data[i];
    }
    ring->used += length;
}

static void ring_take(Ring* ring, uint8_t* data, size_t length) {
    for(size_t i = 0; i < length; i++) {
        data[i] = ring->data[(ring->head + i) % ring->capacity];
    }
    ring->head = (ring->head + length) % ring->capacity;
    ring->used -= length;
}

/* Waits on `cond` until `*ready(ring, need)` or the timeout. Call with the lock held. */
static bool ring_wait(Ring* ring, pthread_cond_t* cond, bool (*ready)(const Ring*, size_t), size_t need, uint32_t timeout) {
    struct timespec ts;
    if(timeout != FuriWaitForever) {
        deadline_after(&ts, timeout);
    }
    while(!ready(ring, need)) {
        if(timeout == 0) {
            return false;
        }
        if(timeout == FuriWaitForever) {
            pthread_cond_wait(cond, &ring->lock);
        } else if(pthread_cond_timedwait(cond, &ring->lock, &ts) == ETIMEDOUT) {
            return ready(ring, need);
        }
    }
    return true;
}

static bool ring_has_room(const Ring* ring, size_t need) {
    return ring->capacity - ring->used >= need;
}

static bool ring_has_data(const Ring* ring, size_t need) {
    return ring->used >= need;
}

/* ---- message queue ---- */

struct FuriMessageQueue {
    Ring* ring;
    size_t msg_size;
};

FuriMessageQueue* furi_message_queue_alloc(uint32_t msg_count, uint32_t msg_size) {
    FuriMessageQueue* instance = malloc(sizeof(FuriMessageQueue));
    furi_check(instance);
    instance->ring = ring_alloc((size_t)msg_count * msg_size);
    instance->msg_size = msg_size;
    return instance;
}

void furi_message_queue_free(FuriMessageQueue* instance) {
    furi_check(instance);
    ring_free(instance->ring);
    free(instance);
}

FuriStatus furi_message_queue_put(FuriMessageQueue* instance, const void* msg, uint32_t timeout) {
    furi_check(instance && msg);
    Ring* ring = instance->ring;
    pthread_mutex_lock(&ring->lock);
    const bool ok = ring_wait(ring, &ring->writable, ring_has_room, instance->msg_size, timeout);
    if(ok) {
        ring_put(ring, msg, instance->msg_size);
        pthread_cond_signal(&ring->readable);
    }
    pthread_mutex_unlock(&ring->lock);
    return ok ? FuriStatusOk : FuriStatusErrorTimeout;
}

FuriStatus furi_message_queue_get(FuriMessageQueue* instance, void* msg, uint32_t timeout) {
    furi_check(instance && msg);
    Ring* ring = instance->ring;
    pthread_mutex_lock(&ring->lock);
    const bool ok = ring_wait(ring, &ring->readable, ring_has_data, instance->msg_size, timeout);
    if(ok) {
        ring_take(ring, msg, instance->msg_size);
        pthread_cond_signal(&ring->writable);
    }
    pthread_mutex_unlock(&ring->lock);
    return ok ? FuriStatusOk : FuriStatusErrorTimeout;
}

uint32_t furi_message_queue_get_count(FuriMessageQueue* instance) {
    furi_check(instance);
    pthread_mutex_lock(&instance->ring->lock);
    const uint32_t count = (uint32_t)(instance->ring->used / instance->msg_size);
    pthread_mutex_unlock(&instance->ring->lock);
    return count;
}

/* ---- stream buffer ---- */

struct FuriStreamBuffer {
    Ring* ring;
};

FuriStreamBuffer* furi_stream_buffer_alloc(size_t size, size_t trigger_level) {
    UNUSED(trigger_level);
    FuriStreamBuffer* instance = malloc(sizeof(FuriStreamBuffer));
    furi_check(instance);
    instance->ring = ring_alloc(size);
    return instance;
}

void furi_stream_buffer_free(FuriStreamBuffer* instance) {
    furi_check(instance);
    ring_free(instance->ring);
    free(instance);
}

size_t furi_stream_buffer_send(FuriStreamBuffer* instance, const void* data, size_t length, uint32_t timeout) {
    furi_check(instance);
    Ring* ring = instance->ring;
    pthread_mutex_lock(&ring->lock);
    ring_wait(ring, &ring->writable, ring_has_room, 1, timeout);
    size_t count = ring->capacity - ring->used;
    if(count > length) {
        count = length;
    }
    if(count > 0) {
        ring_put(ring, data, count);
        pthread_cond_signal(&ring->readable);
    }
    pthread_mutex_unlock(&ring->lock);
    return count;
}

size_t furi_stream_buffer_receive(FuriStreamBuffer* instance, void* data, size_t length, uint32_t timeout) {
    furi_check(instance);
    Ring* ring = instance->ring;
    pthread_mutex_lock(&ring->lock);
    ring_wait(ring, &ring->readable, ring_has_data, 1, timeout);
    size_t count = ring->used < length ? ring->used : length;
    if(count > 0) {
        ring_take(ring, data, count);
        pthread_cond_signal(&ring->writable);
    }
    pthread_mutex_unlock(&ring->lock);
    return count;
}

bool furi_stream_buffer_reset(FuriStreamBuffer* instance) {
    furi_check(instance);
    pthread_mutex_lock(&instance->ring->lock);
    instance->ring->head = 0;
    instance->ring->used = 0;
    pthread_mutex_unlock(&instance->ring->lock);
    return true;
}

/* ---- thread ---- */

struct FuriThread {
    char name[16];
    size_t stack_size;
    FuriThreadCallback callback;
    void* context;
    FuriThreadStateCallback state_callback;
    void* state_context;
    volatile FuriThreadState state;
    int32_t ret;
    pthread_t handle;
    bool started;
    bool joined;
};

static void furi_thread_set_state(FuriThread* thread, FuriThreadState state) {
    thread->state = state;
    if(thread->state_callback) {
        thread->state_callback(state, thread->state_context);
    }
}

static void* furi_thread_body(void* arg) {
    FuriThread* thread = arg;
    furi_thread_set_state(thread, FuriThreadStateRunning);
    thread->ret = thread->callback(thread->context);
    furi_thread_set_state(thread, FuriThreadStateStopped);
    return NULL;
}

FuriThread* furi_thread_alloc(void) {
    FuriThread* thread = calloc(1, sizeof(FuriThread));
    furi_check(thread);
    thread->stack_size = 4096;
    thread->state = FuriThreadStateStopped;
    strlcpy(thread->name, "furi", sizeof(thread->name));
    return thread;
}

FuriThread* furi_thread_alloc_ex(const char* name, uint32_t stack_size, FuriThreadCallback callback, void* context) {
    FuriThread* thread = furi_thread_alloc();
    furi_thread_set_name(thread, name);
    furi_thread_set_stack_size(thread, stack_size);
    furi_thread_set_callback(thread, callback);
    furi_thread_set_context(thread, context);
    return thread;
}

void furi_thread_free(FuriThread* thread) {
    furi_check(thread);
    furi_check(thread->state == FuriThreadStateStopped);
    if(thread->started && !thread->joined) {
        pthread_join(thread->handle, NULL);
    }
    free(thread);
}

void furi_thread_set_name(FuriThread* thread, const char* name) {
    furi_check(thread);
    strlcpy(thread->name, name ? name : "furi", sizeof(thread->name));
}

void furi_thread_set_stack_size(FuriThread* thread, size_t stack_size) {
    furi_check(thread && stack_size >= 2048);
    thread->stack_size = stack_size; /* recorded only: a PC thread gets the default stack */
}

void furi_thread_set_callback(FuriThread* thread, FuriThreadCallback callback) {
    furi_check(thread);
    thread->callback = callback;
}

void furi_thread_set_context(FuriThread* thread, void* context) {
    furi_check(thread);
    thread->context = context;
}

void furi_thread_set_priority(FuriThread* thread, FuriThreadPriority priority) {
    furi_check(thread);
    UNUSED(priority);
}

void furi_thread_set_state_callback(FuriThread* thread, FuriThreadStateCallback callback) {
    furi_check(thread);
    thread->state_callback = callback;
}

void furi_thread_set_state_context(FuriThread* thread, void* context) {
    furi_check(thread);
    thread->state_context = context;
}

FuriThreadState furi_thread_get_state(FuriThread* thread) {
    furi_check(thread);
    return thread->state;
}

void furi_thread_start(FuriThread* thread) {
    furi_check(thread && thread->callback);
    furi_check(thread->state == FuriThreadStateStopped);
    furi_thread_set_state(thread, FuriThreadStateStarting);
    thread->started = true;
    thread->joined = false;
    furi_check(pthread_create(&thread->handle, NULL, furi_thread_body, thread) == 0);
}

bool furi_thread_join(FuriThread* thread) {
    furi_check(thread);
    if(thread->started && !thread->joined) {
        pthread_join(thread->handle, NULL);
        thread->joined = true;
    }
    return true;
}

int32_t furi_thread_get_return_code(FuriThread* thread) {
    furi_check(thread);
    return thread->ret;
}

/* ---- timer: one helper thread per timer ---- */

struct FuriTimer {
    pthread_t handle;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    FuriTimerCallback callback;
    void* context;
    FuriTimerType type;
    uint32_t period_ms;
    uint32_t generation; /* bumped by start and stop so a sleeping timer notices */
    bool armed;
    bool quit;
};

static void* furi_timer_thread(void* arg) {
    FuriTimer* timer = arg;
    pthread_mutex_lock(&timer->lock);
    while(!timer->quit) {
        if(!timer->armed) {
            pthread_cond_wait(&timer->changed, &timer->lock);
            continue;
        }
        const uint32_t generation = timer->generation;
        struct timespec ts;
        deadline_after(&ts, timer->period_ms);
        int result = 0;
        while(!timer->quit && timer->generation == generation && result != ETIMEDOUT) {
            result = pthread_cond_timedwait(&timer->changed, &timer->lock, &ts);
        }
        if(timer->quit || timer->generation != generation) {
            continue; /* restarted or stopped while waiting */
        }
        if(timer->type == FuriTimerTypeOnce) {
            timer->armed = false;
        }
        pthread_mutex_unlock(&timer->lock);
        timer->callback(timer->context);
        pthread_mutex_lock(&timer->lock);
    }
    pthread_mutex_unlock(&timer->lock);
    return NULL;
}

FuriTimer* furi_timer_alloc(FuriTimerCallback callback, FuriTimerType type, void* context) {
    furi_check(callback);
    FuriTimer* timer = calloc(1, sizeof(FuriTimer));
    furi_check(timer);
    timer->callback = callback;
    timer->context = context;
    timer->type = type;
    pthread_mutex_init(&timer->lock, NULL);
    pthread_cond_init(&timer->changed, NULL);
    furi_check(pthread_create(&timer->handle, NULL, furi_timer_thread, timer) == 0);
    return timer;
}

void furi_timer_free(FuriTimer* timer) {
    furi_check(timer);
    pthread_mutex_lock(&timer->lock);
    timer->quit = true;
    pthread_cond_signal(&timer->changed);
    pthread_mutex_unlock(&timer->lock);
    pthread_join(timer->handle, NULL);
    pthread_mutex_destroy(&timer->lock);
    pthread_cond_destroy(&timer->changed);
    free(timer);
}

FuriStatus furi_timer_start(FuriTimer* timer, uint32_t milliseconds) {
    furi_check(timer && milliseconds > 0);
    pthread_mutex_lock(&timer->lock);
    timer->period_ms = milliseconds;
    timer->armed = true;
    timer->generation++;
    pthread_cond_signal(&timer->changed);
    pthread_mutex_unlock(&timer->lock);
    return FuriStatusOk;
}

FuriStatus furi_timer_stop(FuriTimer* timer) {
    furi_check(timer);
    pthread_mutex_lock(&timer->lock);
    timer->armed = false;
    timer->generation++;
    pthread_cond_signal(&timer->changed);
    pthread_mutex_unlock(&timer->lock);
    return FuriStatusOk;
}

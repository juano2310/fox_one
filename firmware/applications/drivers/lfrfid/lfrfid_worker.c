#include <furi.h>
#include <furi_hal_rfid.h>

#include <stdlib.h>
#include <string.h>

#include <lfrfid/lfrfid_worker.h>

/* Flipper's LFRFIDWorker on the EM4095 (see lfrfid_worker.h for what
 * differs). The worker thread waits for a mode; the mode runs until
 * lfrfid_worker_stop. Flipper's read and write loops, timings included. */

#define TAG "LfRfidWorker"

#define READ_MIN_TIME_US 16 /* shorter levels are noise */
#define READ_AVERAGE_COUNT 64
#define READ_SWITCH_TIME_MS 2000
#define WRITE_VERIFY_TIME_MS 2000
#define WRITE_DROP_TIME_MS 50
#define WRITE_TOO_LONG_TIME_MS 10000
#define WRITE_MAX_UNSUCCESSFUL_READS 5
#define CAPTURE_BUFFER_LEVELS 1024

typedef enum {
    LFRFIDWorkerIdle,
    LFRFIDWorkerRead,
    LFRFIDWorkerWrite,
    LFRFIDWorkerEmulate,
    LFRFIDWorkerReadRaw,
    LFRFIDWorkerEmulateRaw,
    LFRFIDWorkerExit,
} LFRFIDWorkerMode;

struct LFRFIDWorker {
    ProtocolDict* protocols;
    FuriThread* thread;
    FuriMessageQueue* modes;
    FuriMessageQueue* capture; /* captured levels: duration | level << 31 */
    volatile bool stop_requested;
    volatile bool busy;

    LFRFIDWorkerReadType read_type;
    LFRFIDProtocol protocol;
    LFRFIDWorkerReadCallback read_cb;
    LFRFIDWorkerWriteCallback write_cb;
    LFRFIDWorkerReadRawCallback read_raw_cb;
    LFRFIDWorkerEmulateRawCallback emulate_raw_cb;
    void* cb_ctx;
};

typedef enum {
    ReadOK,
    ReadExit,
    ReadTimeout,
} ReadState;

/* ---- capture: from the HAL's capture thread into a stream ---- */

typedef struct {
    LFRFIDWorker* worker;
    bool ignore_next;
} CaptureContext;

static void worker_capture(bool level, uint32_t duration, void* context) {
    CaptureContext* capture = context;
    if(capture->ignore_next) {
        capture->ignore_next = false;
        return;
    }
    if(duration <= READ_MIN_TIME_US) {
        /* A spike: drop it, and the level it split in two. */
        capture->ignore_next = level;
        return;
    }
    const uint32_t word = (duration & 0x7FFFFFFFu) | (level ? 0x80000000u : 0);
    furi_message_queue_put(capture->worker->capture, &word, 0); /* full: dropped */
}

static ReadState
    read_internal(LFRFIDWorker* worker, uint32_t feature, uint32_t timeout, ProtocolId* result_protocol) {
    *result_protocol = PROTOCOL_NO;
    ReadState state = ReadTimeout;

    furi_hal_rfid_tim_read_start(125000, 0.5f);
    if(worker->read_cb) {
        worker->read_cb(LFRFIDWorkerReadStartASK, PROTOCOL_NO, worker->cb_ctx);
    }

    const size_t data_size = protocol_dict_get_max_data_size(worker->protocols);
    uint8_t* last_data = malloc(data_size);
    uint8_t* protocol_data = malloc(data_size);
    furi_check(last_data && protocol_data);
    ProtocolId last_protocol = PROTOCOL_NO;
    size_t last_read_count = 0;

    uint32_t average_high = 0;
    uint32_t average_total = 0;
    size_t average_index = 0;
    bool card_detected = false;

    protocol_dict_decoders_start(worker->protocols);
    uint32_t stale;
    while(furi_message_queue_get(worker->capture, &stale, 0) == FuriStatusOk) {
    }
    CaptureContext capture = {.worker = worker};
    furi_hal_rfid_tim_read_capture_start(worker_capture, &capture);

    uint32_t switch_tick = furi_get_tick();
    while(true) {
        if(worker->stop_requested) {
            state = ReadExit;
            break;
        }
        uint32_t words[64];
        size_t received = 0;
        if(furi_message_queue_get(worker->capture, &words[0], 100) == FuriStatusOk) {
            received = 1;
            while(received < COUNT_OF(words) &&
                  furi_message_queue_get(worker->capture, &words[received], 0) == FuriStatusOk) {
                received++;
            }
        }
        for(size_t i = 0; i < received && *result_protocol == PROTOCOL_NO; i++) {
            const bool level = (words[i] & 0x80000000u) != 0;
            const uint32_t duration = words[i] & 0x7FFFFFFFu;

            /* Something modulates the field when the signal is neither
             * stuck high nor stuck low (Flipper's "sense"). */
            average_total += duration;
            average_high += level ? duration : 0;
            if(++average_index >= READ_AVERAGE_COUNT) {
                const float average = average_total ? (float)average_high / (float)average_total : 0.0f;
                average_high = average_total = 0;
                average_index = 0;
                const bool present = average > 0.2f && average < 0.8f;
                if(present != card_detected && worker->read_cb) {
                    worker->read_cb(
                        present ? LFRFIDWorkerReadSenseStart : LFRFIDWorkerReadSenseEnd, PROTOCOL_NO, worker->cb_ctx);
                }
                card_detected = present;
            }

            const ProtocolId protocol = protocol_dict_decoders_feed_by_feature(worker->protocols, feature, level, duration);
            if(protocol == PROTOCOL_NO) {
                continue;
            }
            switch_tick = furi_get_tick();
            const size_t size = protocol_dict_get_data_size(worker->protocols, protocol);
            protocol_dict_get_data(worker->protocols, protocol, protocol_data, size);
            if(protocol == last_protocol && memcmp(last_data, protocol_data, size) == 0) {
                last_read_count++;
                if(last_read_count >= protocol_dict_get_validate_count(worker->protocols, protocol)) {
                    state = ReadOK;
                    *result_protocol = protocol;
                }
            } else {
                if(last_protocol == PROTOCOL_NO && worker->read_cb) {
                    worker->read_cb(LFRFIDWorkerReadSenseCardStart, protocol, worker->cb_ctx);
                }
                last_protocol = protocol;
                memcpy(last_data, protocol_data, size);
                last_read_count = 0;
            }
            FURI_LOG_D(TAG, "%s, %u", protocol_dict_get_name(worker->protocols, protocol), (unsigned)last_read_count);
            protocol_dict_decoders_start(worker->protocols);
        }
        if(*result_protocol != PROTOCOL_NO) {
            break;
        }
        if(furi_get_tick() - switch_tick > timeout) {
            state = ReadTimeout;
            break;
        }
    }

    if(card_detected && last_protocol != PROTOCOL_NO && worker->read_cb) {
        worker->read_cb(LFRFIDWorkerReadSenseCardEnd, last_protocol, worker->cb_ctx);
    }
    if(card_detected && worker->read_cb) {
        worker->read_cb(LFRFIDWorkerReadSenseEnd, last_protocol, worker->cb_ctx);
    }

    furi_hal_rfid_tim_read_capture_stop();
    furi_hal_rfid_tim_read_stop();
    furi_hal_rfid_pins_reset();
    free(last_data);
    free(protocol_data);
    return state;
}

static void wait_or_stop(LFRFIDWorker* worker, uint32_t ms) {
    for(uint32_t waited = 0; waited < ms && !worker->stop_requested; waited += 10) {
        furi_delay_ms(10);
    }
}

static void mode_read(LFRFIDWorker* worker) {
    if(worker->read_type == LFRFIDWorkerReadTypePSKOnly) {
        /* The EM4095 demodulates amplitude only. */
        FURI_LOG_W(TAG, "PSK reading is not possible with the EM4095");
        if(worker->read_cb) {
            worker->read_cb(LFRFIDWorkerReadStartPSK, PROTOCOL_NO, worker->cb_ctx);
        }
        while(!worker->stop_requested) {
            furi_delay_ms(50);
        }
        return;
    }
    /* Auto would switch between ASK and PSK every READ_SWITCH_TIME_MS; with
     * ASK only it keeps reading ASK. */
    ProtocolId protocol = PROTOCOL_NO;
    ReadState state = ReadTimeout;
    while(state == ReadTimeout && !worker->stop_requested) {
        state = read_internal(worker, LFRFIDFeatureASK, READ_SWITCH_TIME_MS, &protocol);
    }
    if(state == ReadOK && worker->read_cb) {
        worker->read_cb(LFRFIDWorkerReadDone, protocol, worker->cb_ctx);
    }
}

static void mode_write(LFRFIDWorker* worker) {
    const LFRFIDProtocol protocol = worker->protocol;
    const size_t data_size = protocol_dict_get_data_size(worker->protocols, protocol);
    LFRFIDWriteRequest* request = malloc(sizeof(LFRFIDWriteRequest));
    uint8_t* verify_data = malloc(data_size);
    uint8_t* read_data = malloc(data_size);
    furi_check(request && verify_data && read_data);
    protocol_dict_get_data(worker->protocols, protocol, verify_data, data_size);

    const uint32_t start = furi_get_tick();
    bool too_long = false;
    size_t unsuccessful_reads = 0;

    while(!worker->stop_requested) {
        size_t skips = 0;
        for(size_t i = 0; i < LFRFIDWriteTypeMax; i++) {
            memset(request, 0, sizeof(*request));
            request->write_type = (LFRFIDWriteType)i;
            protocol_dict_set_data(worker->protocols, protocol, verify_data, data_size);
            if(!protocol_dict_get_write_data(worker->protocols, protocol, request)) {
                skips++;
                continue;
            }
            if(request->write_type == LFRFIDWriteTypeT5577) {
                t5577_write(&request->t5577);
            }
        }
        if(skips == LFRFIDWriteTypeMax) {
            if(worker->write_cb) {
                worker->write_cb(LFRFIDWorkerWriteProtocolCannotBeWritten, worker->cb_ctx);
            }
            break;
        }

        ProtocolId read_result = PROTOCOL_NO;
        const ReadState state = read_internal(
            worker, protocol_dict_get_features(worker->protocols, protocol), WRITE_VERIFY_TIME_MS, &read_result);
        if(state == ReadOK) {
            bool success = false;
            if(read_result == (ProtocolId)protocol) {
                protocol_dict_get_data(worker->protocols, protocol, read_data, data_size);
                success = memcmp(read_data, verify_data, data_size) == 0;
            }
            if(success) {
                if(worker->write_cb) {
                    worker->write_cb(LFRFIDWorkerWriteOK, worker->cb_ctx);
                }
                break;
            }
            if(++unsuccessful_reads == WRITE_MAX_UNSUCCESSFUL_READS && worker->write_cb) {
                worker->write_cb(LFRFIDWorkerWriteFobCannotBeWritten, worker->cb_ctx);
            }
        } else if(state == ReadExit) {
            break;
        }
        if(!too_long && furi_get_tick() - start > WRITE_TOO_LONG_TIME_MS) {
            too_long = true;
            if(worker->write_cb) {
                worker->write_cb(LFRFIDWorkerWriteTooLongToWrite, worker->cb_ctx);
            }
        }
        wait_or_stop(worker, WRITE_DROP_TIME_MS);
    }
    /* What was written stays the dict's data, as on Flipper. */
    protocol_dict_set_data(worker->protocols, protocol, verify_data, data_size);
    free(request);
    free(verify_data);
    free(read_data);
}

static void mode_emulate(LFRFIDWorker* worker) {
    FURI_LOG_W(
        TAG,
        "Emulating %s is not possible: the EM4095 cannot load another reader's field",
        protocol_dict_get_name(worker->protocols, worker->protocol));
    while(!worker->stop_requested) {
        furi_delay_ms(50);
    }
}

static int32_t worker_thread(void* context) {
    LFRFIDWorker* worker = context;
    while(true) {
        LFRFIDWorkerMode mode = LFRFIDWorkerIdle;
        furi_check(furi_message_queue_get(worker->modes, &mode, FuriWaitForever) == FuriStatusOk);
        if(mode == LFRFIDWorkerExit) {
            break;
        }
        worker->busy = true;
        switch(mode) {
        case LFRFIDWorkerRead:
            mode_read(worker);
            break;
        case LFRFIDWorkerWrite:
            mode_write(worker);
            break;
        case LFRFIDWorkerEmulate:
            mode_emulate(worker);
            break;
        case LFRFIDWorkerReadRaw:
            /* Raw .ird recording is not implemented on Fox One. */
            if(worker->read_raw_cb) {
                worker->read_raw_cb(LFRFIDWorkerReadRawFileError, worker->cb_ctx);
            }
            break;
        case LFRFIDWorkerEmulateRaw:
            if(worker->emulate_raw_cb) {
                worker->emulate_raw_cb(LFRFIDWorkerEmulateRawFileError, worker->cb_ctx);
            }
            break;
        default:
            break;
        }
        worker->busy = false;
    }
    return 0;
}

/* ---- API ---- */

LFRFIDWorker* lfrfid_worker_alloc(ProtocolDict* dict) {
    furi_check(dict);
    LFRFIDWorker* worker = calloc(1, sizeof(LFRFIDWorker));
    furi_check(worker);
    worker->protocols = dict;
    worker->modes = furi_message_queue_alloc(4, sizeof(LFRFIDWorkerMode));
    worker->capture = furi_message_queue_alloc(CAPTURE_BUFFER_LEVELS, sizeof(uint32_t));
    worker->thread = furi_thread_alloc_ex("LfRfidWorker", 4 * 1024, worker_thread, worker);
    return worker;
}

void lfrfid_worker_free(LFRFIDWorker* worker) {
    furi_check(worker);
    furi_thread_free(worker->thread);
    furi_message_queue_free(worker->capture);
    furi_message_queue_free(worker->modes);
    free(worker);
}

void lfrfid_worker_start_thread(LFRFIDWorker* worker) {
    furi_check(worker);
    furi_thread_start(worker->thread);
}

void lfrfid_worker_stop_thread(LFRFIDWorker* worker) {
    furi_check(worker);
    lfrfid_worker_stop(worker);
    const LFRFIDWorkerMode mode = LFRFIDWorkerExit;
    furi_message_queue_put(worker->modes, &mode, FuriWaitForever);
    furi_thread_join(worker->thread);
}

static void set_mode(LFRFIDWorker* worker, LFRFIDWorkerMode mode) {
    lfrfid_worker_stop(worker);
    worker->stop_requested = false;
    worker->busy = true; /* until the thread picks the mode up and finishes it */
    furi_message_queue_put(worker->modes, &mode, FuriWaitForever);
}

void lfrfid_worker_read_start(
    LFRFIDWorker* worker,
    LFRFIDWorkerReadType type,
    LFRFIDWorkerReadCallback callback,
    void* context) {
    furi_check(worker);
    lfrfid_worker_stop(worker);
    worker->read_type = type;
    worker->read_cb = callback;
    worker->cb_ctx = context;
    set_mode(worker, LFRFIDWorkerRead);
}

void lfrfid_worker_write_start(
    LFRFIDWorker* worker,
    LFRFIDProtocol protocol,
    LFRFIDWorkerWriteCallback callback,
    void* context) {
    furi_check(worker && protocol < LFRFIDProtocolMax);
    lfrfid_worker_stop(worker);
    worker->protocol = protocol;
    worker->write_cb = callback;
    worker->cb_ctx = context;
    set_mode(worker, LFRFIDWorkerWrite);
}

void lfrfid_worker_emulate_start(LFRFIDWorker* worker, LFRFIDProtocol protocol) {
    furi_check(worker && protocol < LFRFIDProtocolMax);
    lfrfid_worker_stop(worker);
    worker->protocol = protocol;
    set_mode(worker, LFRFIDWorkerEmulate);
}

void lfrfid_worker_read_raw_start(
    LFRFIDWorker* worker,
    const char* filename,
    LFRFIDWorkerReadType type,
    LFRFIDWorkerReadRawCallback callback,
    void* context) {
    furi_check(worker);
    UNUSED(filename);
    lfrfid_worker_stop(worker);
    worker->read_type = type;
    worker->read_raw_cb = callback;
    worker->cb_ctx = context;
    set_mode(worker, LFRFIDWorkerReadRaw);
}

void lfrfid_worker_emulate_raw_start(
    LFRFIDWorker* worker,
    const char* filename,
    LFRFIDWorkerEmulateRawCallback callback,
    void* context) {
    furi_check(worker);
    UNUSED(filename);
    lfrfid_worker_stop(worker);
    worker->emulate_raw_cb = callback;
    worker->cb_ctx = context;
    set_mode(worker, LFRFIDWorkerEmulateRaw);
}

void lfrfid_worker_stop(LFRFIDWorker* worker) {
    furi_check(worker);
    worker->stop_requested = true;
    /* Wait for the mode to end (field off). Bounded: a write in progress
     * finishes its sequence first (well under a second). */
    for(int i = 0; i < 300 && worker->busy; i++) {
        furi_delay_ms(10);
    }
}

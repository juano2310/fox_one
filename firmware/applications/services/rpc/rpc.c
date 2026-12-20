#include "rpc_i.h"

#include <string.h>

#include <bt/bt.h>
#include <toolbox/frame_codec.h>

#define TAG "RpcSrv"

#define RPC_RX_PAYLOAD_MAX 2048 /* largest request accepted from the phone */
#define RPC_TX_PAYLOAD_MAX 8192 /* largest message ever sent to it */
#define RPC_RX_STREAM_SIZE 4096 /* room for two of the largest requests while a handler runs */
#define RPC_RX_FRAME_GAP_MS 1000 /* half a frame and then this long with nothing: the rest was lost */
#define RPC_HANDLERS_MAX 24

typedef struct {
    const char* command;
    RpcHandler handler;
    void* context;
} RpcHandlerEntry;

struct Rpc {
    Bt* bt;
    FuriStreamBuffer* rx_stream;
    FrameDecoder decoder;
    char* rx_payload;
    volatile bool link_changed;
    volatile uint32_t rx_tick; /* when bytes last came in */
    volatile uint32_t link_epoch; /* counts links, so nothing counts as "already sent" to a new one */

    FuriMutex* handlers_mutex;
    RpcHandlerEntry handlers[RPC_HANDLERS_MAX];
    size_t handler_count;

    FuriMutex* tx_mutex;
    JsonWriter tx_json;
    bool tx_is_response; /* tx_json answers request tx_id */
    int32_t tx_id;
};

void rpc_add_handler(Rpc* rpc, const char* command, RpcHandler handler, void* context) {
    furi_check(rpc && command && handler);
    furi_mutex_acquire(rpc->handlers_mutex, FuriWaitForever);
    furi_check(rpc->handler_count < RPC_HANDLERS_MAX);
    RpcHandlerEntry* entry = &rpc->handlers[rpc->handler_count];
    entry->command = command;
    entry->handler = handler;
    entry->context = context;
    rpc->handler_count++;
    furi_mutex_release(rpc->handlers_mutex);
}

bool rpc_is_connected(Rpc* rpc) {
    furi_check(rpc);
    return bt_is_connected(rpc->bt);
}

/* ---- transmit ---- */

/* FNV-1a over a message and the link it goes to. Never 0: that means "nothing sent". */
static uint32_t rpc_tx_hash(Rpc* rpc, const char* data, size_t length) {
    uint32_t hash = 2166136261u ^ rpc->link_epoch;
    for(size_t i = 0; i < length; i++) {
        hash = (hash ^ (uint8_t)data[i]) * 16777619u;
    }
    return hash ? hash : 1;
}

/* One frame with whatever is in tx_json, if a phone is there to get it. */
static bool rpc_tx_send(Rpc* rpc, const uint8_t header[FRAME_HEADER_SIZE]) {
    if(!bt_is_connected(rpc->bt)) {
        return false;
    }
    if(!bt_serial_tx(rpc->bt, header, FRAME_HEADER_SIZE) ||
       !bt_serial_tx(rpc->bt, (const uint8_t*)json_writer_cstr(&rpc->tx_json), json_writer_size(&rpc->tx_json))) {
        FURI_LOG_W(TAG, "Send failed (link lost?)");
        return false;
    }
    return true;
}

/* Sends whatever is in tx_json as one frame and releases the transmit lock.
 * With `last_sent`, a message identical to the one sent last under the same
 * hash is skipped. Returns false when the message could not be built or is
 * over the limit; a request then still gets an answer, an error. */
static bool rpc_tx_finish(Rpc* rpc, uint32_t* last_sent) {
    const size_t length = json_writer_size(&rpc->tx_json);
    uint8_t header[FRAME_HEADER_SIZE];
    bool fits = true;
    if(!json_writer_ok(&rpc->tx_json)) {
        FURI_LOG_E(TAG, "Message not sent: malformed or out of memory");
        fits = false;
    } else if(length > RPC_TX_PAYLOAD_MAX || !frame_encode_header(header, length)) {
        FURI_LOG_E(TAG, "Message not sent: %u bytes is over the limit", (unsigned)length);
        fits = false;
    } else if(last_sent) {
        const uint32_t hash = rpc_tx_hash(rpc, json_writer_cstr(&rpc->tx_json), length);
        if(hash != *last_sent) {
            /* After a failed send the phone may hold half of it: send the next one whatever it is. */
            *last_sent = rpc_tx_send(rpc, header) ? hash : 0;
        }
    } else {
        rpc_tx_send(rpc, header);
    }

    if(!fits && rpc->tx_is_response) {
        /* Every request is answered: an error now beats a timeout on the phone. */
        json_writer_reset(&rpc->tx_json);
        json_object_begin(&rpc->tx_json);
        json_kv_int(&rpc->tx_json, "id", rpc->tx_id);
        json_kv_bool(&rpc->tx_json, "ok", false);
        json_kv_string(&rpc->tx_json, "err", "reply too large");
        json_object_end(&rpc->tx_json);
        if(frame_encode_header(header, json_writer_size(&rpc->tx_json))) {
            rpc_tx_send(rpc, header);
        }
    }
    furi_mutex_release(rpc->tx_mutex);
    return fits;
}

static JsonWriter* rpc_tx_begin(Rpc* rpc) {
    furi_mutex_acquire(rpc->tx_mutex, FuriWaitForever);
    rpc->tx_is_response = false;
    json_writer_reset(&rpc->tx_json);
    json_object_begin(&rpc->tx_json);
    return &rpc->tx_json;
}

JsonWriter* rpc_response_begin(Rpc* rpc, const RpcRequest* request) {
    furi_check(rpc && request);
    JsonWriter* json = rpc_tx_begin(rpc);
    rpc->tx_is_response = true;
    rpc->tx_id = request->id;
    json_kv_int(json, "id", request->id);
    json_kv_bool(json, "ok", true);
    return json;
}

void rpc_response_end(Rpc* rpc) {
    furi_check(rpc);
    json_object_end(&rpc->tx_json);
    rpc_tx_finish(rpc, NULL);
}

void rpc_send_ok(Rpc* rpc, const RpcRequest* request) {
    rpc_response_begin(rpc, request);
    rpc_response_end(rpc);
}

void rpc_send_error(Rpc* rpc, const RpcRequest* request, const char* reason) {
    furi_check(rpc && request);
    JsonWriter* json = rpc_tx_begin(rpc);
    json_kv_int(json, "id", request->id);
    json_kv_bool(json, "ok", false);
    json_kv_string(json, "err", reason ? reason : "failed");
    json_object_end(json);
    rpc_tx_finish(rpc, NULL);
}

JsonWriter* rpc_event_begin(Rpc* rpc, const char* name) {
    furi_check(rpc && name);
    JsonWriter* json = rpc_tx_begin(rpc);
    json_kv_string(json, "evt", name);
    return json;
}

bool rpc_event_end(Rpc* rpc) {
    furi_check(rpc);
    json_object_end(&rpc->tx_json);
    return rpc_tx_finish(rpc, NULL);
}

bool rpc_event_end_if_changed(Rpc* rpc, uint32_t* last_sent) {
    furi_check(rpc && last_sent);
    json_object_end(&rpc->tx_json);
    return rpc_tx_finish(rpc, last_sent);
}

/* ---- receive ---- */

/* Bluetooth host task: hand the bytes to the rpc thread and return. */
static void rpc_bt_rx(const uint8_t* data, size_t length, void* context) {
    Rpc* rpc = context;
    rpc->rx_tick = furi_get_tick();
    const size_t queued = furi_stream_buffer_send(rpc->rx_stream, data, length, 0);
    if(queued != length) {
        FURI_LOG_W(TAG, "Receive buffer full, %u bytes dropped", (unsigned)(length - queued));
    }
}

static void rpc_bt_status(bool connected, void* context) {
    Rpc* rpc = context;
    UNUSED(connected);
    rpc->link_epoch++;
    rpc->link_changed = true;
}

static void rpc_on_frame(char* payload, size_t length, void* context) {
    Rpc* rpc = context;
    UNUSED(length);
    JsonObject args;
    if(!json_parse_object(payload, &args)) {
        FURI_LOG_W(TAG, "Request is not valid JSON, ignored");
        return;
    }
    RpcRequest request = {.id = 0, .command = json_get_string(&args, "cmd", NULL), .args = &args};
    if(!json_get_int(&args, "id", &request.id) || !request.command) {
        FURI_LOG_W(TAG, "Request without id or cmd, ignored");
        return;
    }

    RpcHandler handler = NULL;
    void* handler_context = NULL;
    furi_mutex_acquire(rpc->handlers_mutex, FuriWaitForever);
    for(size_t i = 0; i < rpc->handler_count; i++) {
        if(strcmp(rpc->handlers[i].command, request.command) == 0) {
            handler = rpc->handlers[i].handler;
            handler_context = rpc->handlers[i].context;
            break;
        }
    }
    furi_mutex_release(rpc->handlers_mutex);

    if(handler) {
        handler(rpc, &request, handler_context);
    } else {
        rpc_send_error(rpc, &request, "unknown command");
    }
}

int32_t rpc_srv(void* p) {
    UNUSED(p);
    Rpc* rpc = calloc(1, sizeof(Rpc));
    furi_check(rpc);
    rpc->handlers_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    rpc->tx_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    json_writer_init(&rpc->tx_json);
    rpc->rx_stream = furi_stream_buffer_alloc(RPC_RX_STREAM_SIZE, 1);
    rpc->rx_payload = malloc(RPC_RX_PAYLOAD_MAX + 1);
    furi_check(rpc->rx_payload);
    frame_decoder_init(&rpc->decoder, rpc->rx_payload, RPC_RX_PAYLOAD_MAX);

    rpc_system_register(rpc);

    rpc->bt = furi_record_open(RECORD_BT);
    bt_set_serial_callbacks(rpc->bt, rpc_bt_rx, rpc_bt_status, rpc);
    furi_record_create(RECORD_RPC, rpc);
    FURI_LOG_I(TAG, "Started");

    uint8_t chunk[256];
    for(;;) {
        const size_t received = furi_stream_buffer_receive(rpc->rx_stream, chunk, sizeof(chunk), 250);
        if(rpc->link_changed) {
            /* A new link starts with a clean decoder: half a frame from the old one means nothing. */
            rpc->link_changed = false;
            frame_decoder_reset(&rpc->decoder);
        }
        if(received > 0) {
            frame_decoder_feed(&rpc->decoder, chunk, received, rpc_on_frame, rpc);
        } else if(frame_decoder_busy(&rpc->decoder) && furi_get_tick() - rpc->rx_tick > RPC_RX_FRAME_GAP_MS) {
            /* Everything that came in has been read and a frame is still unfinished:
             * its end was lost. Left alone, it would swallow the next request. */
            FURI_LOG_W(TAG, "Incomplete request dropped");
            frame_decoder_reset(&rpc->decoder);
        }
    }
    return 0;
}

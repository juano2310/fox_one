#include "rpc_i.h"

#include <string.h>

#include <bt/bt.h>
#include <toolbox/frame_codec.h>

#define TAG "RpcSrv"

#define RPC_RX_PAYLOAD_MAX 2048 /* largest request accepted from the phone */
#define RPC_TX_PAYLOAD_MAX 8192 /* largest message ever sent to it */
#define RPC_RX_STREAM_SIZE 1024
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

    FuriMutex* handlers_mutex;
    RpcHandlerEntry handlers[RPC_HANDLERS_MAX];
    size_t handler_count;

    FuriMutex* tx_mutex;
    JsonWriter tx_json;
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

/* Sends whatever is in tx_json as one frame and releases the transmit lock. */
static void rpc_tx_finish(Rpc* rpc) {
    const char* payload = json_writer_cstr(&rpc->tx_json);
    const size_t length = json_writer_size(&rpc->tx_json);
    uint8_t header[FRAME_HEADER_SIZE];
    if(!json_writer_ok(&rpc->tx_json)) {
        FURI_LOG_E(TAG, "Message not sent: malformed or out of memory");
    } else if(length > RPC_TX_PAYLOAD_MAX || !frame_encode_header(header, length)) {
        FURI_LOG_E(TAG, "Message not sent: %u bytes is over the limit", (unsigned)length);
    } else if(bt_is_connected(rpc->bt)) {
        if(!bt_serial_tx(rpc->bt, header, sizeof(header)) ||
           !bt_serial_tx(rpc->bt, (const uint8_t*)payload, length)) {
            FURI_LOG_W(TAG, "Send failed (link lost?)");
        }
    }
    furi_mutex_release(rpc->tx_mutex);
}

static JsonWriter* rpc_tx_begin(Rpc* rpc) {
    furi_mutex_acquire(rpc->tx_mutex, FuriWaitForever);
    json_writer_reset(&rpc->tx_json);
    json_object_begin(&rpc->tx_json);
    return &rpc->tx_json;
}

JsonWriter* rpc_response_begin(Rpc* rpc, const RpcRequest* request) {
    furi_check(rpc && request);
    JsonWriter* json = rpc_tx_begin(rpc);
    json_kv_int(json, "id", request->id);
    json_kv_bool(json, "ok", true);
    return json;
}

void rpc_response_end(Rpc* rpc) {
    furi_check(rpc);
    json_object_end(&rpc->tx_json);
    rpc_tx_finish(rpc);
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
    rpc_tx_finish(rpc);
}

JsonWriter* rpc_event_begin(Rpc* rpc, const char* name) {
    furi_check(rpc && name);
    JsonWriter* json = rpc_tx_begin(rpc);
    json_kv_string(json, "evt", name);
    return json;
}

void rpc_event_end(Rpc* rpc) {
    furi_check(rpc);
    json_object_end(&rpc->tx_json);
    rpc_tx_finish(rpc);
}

/* ---- receive ---- */

/* Bluetooth host task: hand the bytes to the rpc thread and return. */
static void rpc_bt_rx(const uint8_t* data, size_t length, void* context) {
    Rpc* rpc = context;
    const size_t queued = furi_stream_buffer_send(rpc->rx_stream, data, length, 0);
    if(queued != length) {
        FURI_LOG_W(TAG, "Receive buffer full, %u bytes dropped", (unsigned)(length - queued));
    }
}

static void rpc_bt_status(bool connected, void* context) {
    Rpc* rpc = context;
    UNUSED(connected);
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
        }
    }
    return 0;
}

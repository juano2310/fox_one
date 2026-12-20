#pragma once

#include <furi.h>
#include <toolbox/json_reader.h>
#include <toolbox/json_writer.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The RPC service: the link to the phone app (docs/PROTOCOL.md at the
 * repository root).
 *
 * Other services register command handlers here and send events through it.
 * On a Flipper the same service speaks protobuf to the mobile app; here it
 * speaks framed JSON, and it also carries the whole user interface.
 */
#define RECORD_RPC "rpc"

typedef struct Rpc Rpc;

typedef struct {
    int32_t id;
    const char* command;
    const JsonObject* args;
} RpcRequest;

/**
 * Handle one request. Runs in the rpc thread. Every request must be answered
 * exactly once, with rpc_send_ok, rpc_send_error or a response built with
 * rpc_response_begin/end. Send events only after the response.
 */
typedef void (*RpcHandler)(Rpc* rpc, const RpcRequest* request, void* context);

/** `command` must stay valid forever (a string literal). */
void rpc_add_handler(Rpc* rpc, const char* command, RpcHandler handler, void* context);

bool rpc_is_connected(Rpc* rpc);

void rpc_send_ok(Rpc* rpc, const RpcRequest* request);
void rpc_send_error(Rpc* rpc, const RpcRequest* request, const char* reason);

/**
 * Start a successful response with extra fields. Returns a writer positioned
 * inside the response object: add keys, then call rpc_response_end(). The
 * transmit side stays locked in between, so do not nest these calls.
 */
JsonWriter* rpc_response_begin(Rpc* rpc, const RpcRequest* request);
void rpc_response_end(Rpc* rpc);

/**
 * Same for an event: {"evt": name, ...}. Callable from any thread. If the
 * response or event cannot be sent (it is over the size limit, or the writer
 * ran out of memory) the end call returns false; a response is then replaced
 * by an error answer, an event is dropped.
 */
JsonWriter* rpc_event_begin(Rpc* rpc, const char* name);
bool rpc_event_end(Rpc* rpc);

/**
 * End an event, but send it only if it differs from the last one sent with the
 * same `last_sent` (a hash the caller keeps, updated here). A new link always
 * gets it. Set `*last_sent` to 0, between begin and end, to send it whatever it is.
 */
bool rpc_event_end_if_changed(Rpc* rpc, uint32_t* last_sent);

#ifdef __cplusplus
}
#endif

#include "rpc_i.h"

#include <furi_hal.h>
#include <power/power.h>
#include <storage/storage.h>

static void rpc_system_ping(Rpc* rpc, const RpcRequest* request, void* context) {
    UNUSED(context);
    rpc_send_ok(rpc, request);
}

static void rpc_system_info(Rpc* rpc, const RpcRequest* request, void* context) {
    UNUSED(context);
    PowerInfo power = {0};
    bool sd_present = false;
    /* The link can come up before every service has started, so look before opening. */
    if(furi_record_exists(RECORD_POWER)) {
        power_get_info(furi_record_open(RECORD_POWER), &power);
        furi_record_close(RECORD_POWER);
    }
    if(furi_record_exists(RECORD_STORAGE)) {
        sd_present = storage_sd_is_present(furi_record_open(RECORD_STORAGE));
        furi_record_close(RECORD_STORAGE);
    }

    JsonWriter* json = rpc_response_begin(rpc, request);
    json_kv_string(json, "name", furi_hal_version_get_name());
    json_kv_string(json, "target", furi_hal_version_get_target());
    json_kv_string(json, "fw", furi_hal_version_get_firmware_version());
    json_kv_int(json, "api", furi_hal_version_get_api());
    json_kv_bool(json, "sd", sd_present);
    json_key(json, "batt");
    json_object_begin(json);
    json_kv_int(json, "pct", power.gauge_present ? power.percent : -1);
    json_kv_int(json, "mv", power.millivolts);
    json_kv_bool(json, "chg", power.charging);
    json_object_end(json);
    rpc_response_end(rpc);
}

void rpc_system_register(Rpc* rpc) {
    rpc_add_handler(rpc, "sys.ping", rpc_system_ping, NULL);
    rpc_add_handler(rpc, "sys.info", rpc_system_info, NULL);
}

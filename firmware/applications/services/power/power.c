#include "power.h"

#include <rpc/rpc.h>

#define TAG "PowerSrv"
#define POWER_POLL_MS 10000

struct Power {
    FuriMutex* mutex;
    PowerInfo info;
};

void power_get_info(Power* power, PowerInfo* info) {
    furi_check(power && info);
    furi_mutex_acquire(power->mutex, FuriWaitForever);
    *info = power->info;
    furi_mutex_release(power->mutex);
}

int32_t power_srv(void* p) {
    UNUSED(p);
    Power* power = calloc(1, sizeof(Power));
    furi_check(power);
    power->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    furi_hal_power_get_info(&power->info);
    if(!power->info.gauge_present) {
        FURI_LOG_W(TAG, "Fuel gauge not answering");
    }
    furi_record_create(RECORD_POWER, power);
    Rpc* rpc = furi_record_open(RECORD_RPC);
    FURI_LOG_I(TAG, "Started");

    for(;;) {
        furi_delay_ms(POWER_POLL_MS);
        PowerInfo now;
        furi_hal_power_get_info(&now);
        furi_mutex_acquire(power->mutex, FuriWaitForever);
        const bool changed = now.gauge_present != power->info.gauge_present ||
                             now.percent != power->info.percent || now.charging != power->info.charging;
        power->info = now;
        furi_mutex_release(power->mutex);

        if(changed && now.gauge_present && rpc_is_connected(rpc)) {
            JsonWriter* json = rpc_event_begin(rpc, "power");
            json_kv_int(json, "pct", now.percent);
            json_kv_int(json, "mv", now.millivolts);
            json_kv_bool(json, "chg", now.charging);
            rpc_event_end(rpc);
        }
    }
    return 0;
}

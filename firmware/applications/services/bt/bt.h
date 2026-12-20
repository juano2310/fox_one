#pragma once

#include <furi.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The Bluetooth service: owns the radio and offers one serial pipe to the
 * phone. The rpc service is its only user.
 */
#define RECORD_BT "bt"

typedef struct Bt Bt;

/** Both run in the Bluetooth host task: copy what you need and return. */
typedef void (*BtSerialRxCallback)(const uint8_t* data, size_t length, void* context);
typedef void (*BtStatusCallback)(bool connected, void* context);

void bt_set_serial_callbacks(Bt* bt, BtSerialRxCallback rx, BtStatusCallback status, void* context);
bool bt_is_connected(Bt* bt);
bool bt_serial_tx(Bt* bt, const uint8_t* data, size_t length);

#ifdef __cplusplus
}
#endif

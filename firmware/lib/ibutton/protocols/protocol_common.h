#pragma once

#include <stddef.h>
#include <stdint.h>

/* Flipper's lib/ibutton/protocols/protocol_common.h */

typedef int32_t iButtonProtocolId;

enum {
    iButtonProtocolIdInvalid = -1,
};

typedef enum {
    iButtonProtocolFeatureExtData = (1U << 0),
    iButtonProtocolFeatureWriteId = (1U << 1),
    iButtonProtocolFeatureWriteCopy = (1U << 2),
} iButtonProtocolFeature;

typedef struct {
    uint8_t* ptr;
    size_t size;
} iButtonEditableData;

/** A protocol's data, inside an iButtonKey. */
typedef void iButtonProtocolData;

#pragma once

/* Flipper's 125 kHz protocol list (lib/lfrfid/protocols/lfrfid_protocols.h),
 * in Flipper's order so the ids match. On Fox One the EM4100 family (RF/64,
 * RF/32, RF/16) reads and writes; every other protocol is known by name and
 * data size only, so its .rfid files load, save and display, but it neither
 * decodes nor writes. The table is defined with the applications
 * (applications/drivers/lfrfid/lfrfid_protocols.c): it renders into
 * FuriStrings, which this library does not link. */

#include <toolbox/protocols/protocol.h>

#include "../tools/em4305.h"
#include "../tools/t5577.h"

typedef enum {
    LFRFIDFeatureASK = 1 << 0, /** ASK demodulation */
    LFRFIDFeaturePSK = 1 << 1, /** PSK demodulation */
} LFRFIDFeature;

typedef enum {
    LFRFIDProtocolEM4100,
    LFRFIDProtocolEM410032,
    LFRFIDProtocolEM410016,
    LFRFIDProtocolElectra,
    LFRFIDProtocolH10301,
    LFRFIDProtocolIdteck,
    LFRFIDProtocolIndala26,
    LFRFIDProtocolIOProxXSF,
    LFRFIDProtocolAwid,
    LFRFIDProtocolFDXA,
    LFRFIDProtocolFDXB,
    LFRFIDProtocolHidGeneric,
    LFRFIDProtocolHidExGeneric,
    LFRFIDProtocolPyramid,
    LFRFIDProtocolViking,
    LFRFIDProtocolJablotron,
    LFRFIDProtocolParadox,
    LFRFIDProtocolPACStanley,
    LFRFIDProtocolKeri,
    LFRFIDProtocolGallagher,
    LFRFIDProtocolNexwatch,
    LFRFIDProtocolSecurakey,
    LFRFIDProtocolGProxII,
    LFRFIDProtocolNoralsy,
    LFRFIDProtocolIndala224,
    LFRFIDProtocolPyramidExt,

    LFRFIDProtocolMax,
} LFRFIDProtocol;

extern const ProtocolBase* const lfrfid_protocols[];

typedef enum {
    LFRFIDWriteTypeT5577,
    LFRFIDWriteTypeEM4305,

    LFRFIDWriteTypeMax,
} LFRFIDWriteType;

typedef struct {
    LFRFIDWriteType write_type;
    union {
        LFRFIDT5577 t5577;
        LFRFIDEM4305 em4305;
    };
} LFRFIDWriteRequest;

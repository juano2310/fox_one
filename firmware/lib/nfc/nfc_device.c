#include "nfc_device.h"
#include "nfc_common.h"

#include <furi.h>
#include <flipper_format/flipper_format.h>
#include <core/string.h>
#include <stdlib.h>
#include <string.h>

#include "protocols/iso14443_3a/iso14443_3a.h"
#include "protocols/iso14443_4a/iso14443_4a.h"
#include "protocols/iso14443_3b/iso14443_3b.h"
#include "protocols/iso14443_4b/iso14443_4b.h"
#include "protocols/felica/felica.h"
#include "protocols/mf_ultralight/mf_ultralight.h"
#include "protocols/mf_classic/mf_classic.h"

/* Per-protocol operations, so nfc_device can treat every protocol the same. */
typedef struct {
    const char* name; /* protocol and file "Device type" name */
    void* (*alloc)(void);
    void (*free)(void* data);
    void (*reset)(void* data);
    void (*copy)(void* data, const void* other);
    bool (*verify)(void* data, const FuriString* device_type);
    bool (*load)(void* data, FlipperFormat* ff, uint32_t version);
    bool (*save)(const void* data, FlipperFormat* ff);
    bool (*is_equal)(const void* data, const void* other);
    const char* (*get_name)(const void* data, NfcDeviceNameType type);
    const uint8_t* (*get_uid)(const void* data, size_t* uid_len);
    bool (*set_uid)(void* data, const uint8_t* uid, size_t uid_len);
} NfcDeviceProtocol;

#define PROTOCOL_OPS(prefix)                                                  \
    .alloc = (void* (*)(void))prefix##_alloc,                                \
    .free = (void (*)(void*))prefix##_free,                                  \
    .reset = (void (*)(void*))prefix##_reset,                                \
    .copy = (void (*)(void*, const void*))prefix##_copy,                     \
    .verify = (bool (*)(void*, const FuriString*))prefix##_verify,           \
    .load = (bool (*)(void*, FlipperFormat*, uint32_t))prefix##_load,        \
    .save = (bool (*)(const void*, FlipperFormat*))prefix##_save,            \
    .is_equal = (bool (*)(const void*, const void*))prefix##_is_equal,       \
    .get_name = (const char* (*)(const void*, NfcDeviceNameType))prefix##_get_device_name, \
    .get_uid = (const uint8_t* (*)(const void*, size_t*))prefix##_get_uid,   \
    .set_uid = (bool (*)(void*, const uint8_t*, size_t))prefix##_set_uid

static const NfcDeviceProtocol nfc_device_protocols[NfcProtocolNum] = {
    [NfcProtocolIso14443_3a] = {.name = "ISO14443-3A", PROTOCOL_OPS(iso14443_3a)},
    [NfcProtocolIso14443_4a] = {.name = "ISO14443-4A", PROTOCOL_OPS(iso14443_4a)},
    [NfcProtocolIso14443_3b] = {.name = "ISO14443-3B", PROTOCOL_OPS(iso14443_3b)},
    [NfcProtocolIso14443_4b] = {.name = "ISO14443-4B", PROTOCOL_OPS(iso14443_4b)},
    [NfcProtocolFelica] = {.name = "FeliCa", PROTOCOL_OPS(felica)},
    [NfcProtocolMfUltralight] = {.name = "Mifare Ultralight", PROTOCOL_OPS(mf_ultralight)},
    [NfcProtocolMfClassic] = {.name = "Mifare Classic", PROTOCOL_OPS(mf_classic)},
};

struct NfcDevice {
    NfcProtocol protocol;
    void* protocol_data[NfcProtocolNum];
    NfcLoadingCallback loading_callback;
    void* loading_context;
};

static bool nfc_device_protocol_supported(NfcProtocol protocol) {
    return protocol < NfcProtocolNum && nfc_device_protocols[protocol].alloc != NULL;
}

static void* nfc_device_get_or_alloc(NfcDevice* instance, NfcProtocol protocol) {
    if(!instance->protocol_data[protocol]) {
        instance->protocol_data[protocol] = nfc_device_protocols[protocol].alloc();
    }
    return instance->protocol_data[protocol];
}

NfcDevice* nfc_device_alloc(void) {
    NfcDevice* instance = calloc(1, sizeof(NfcDevice));
    instance->protocol = NfcProtocolInvalid;
    return instance;
}

void nfc_device_free(NfcDevice* instance) {
    if(!instance) return;
    nfc_device_clear(instance);
    free(instance);
}

void nfc_device_clear(NfcDevice* instance) {
    for(NfcProtocol i = 0; i < NfcProtocolNum; i++) {
        if(instance->protocol_data[i]) {
            nfc_device_protocols[i].free(instance->protocol_data[i]);
            instance->protocol_data[i] = NULL;
        }
    }
    instance->protocol = NfcProtocolInvalid;
}

void nfc_device_reset(NfcDevice* instance) {
    for(NfcProtocol i = 0; i < NfcProtocolNum; i++) {
        if(instance->protocol_data[i]) {
            nfc_device_protocols[i].reset(instance->protocol_data[i]);
        }
    }
    instance->protocol = NfcProtocolInvalid;
}

NfcProtocol nfc_device_get_protocol(const NfcDevice* instance) {
    return instance->protocol;
}

const NfcDeviceData* nfc_device_get_data(const NfcDevice* instance, NfcProtocol protocol) {
    furi_check(nfc_device_protocol_supported(protocol));
    furi_check(instance->protocol_data[protocol]);
    return instance->protocol_data[protocol];
}

const char* nfc_device_get_protocol_name(NfcProtocol protocol) {
    if(!nfc_device_protocol_supported(protocol)) return "Unknown";
    return nfc_device_protocols[protocol].name;
}

const char* nfc_device_get_name(const NfcDevice* instance, NfcDeviceNameType name_type) {
    if(!nfc_device_protocol_supported(instance->protocol)) return "Unknown";
    return nfc_device_protocols[instance->protocol].get_name(
        instance->protocol_data[instance->protocol], name_type);
}

const uint8_t* nfc_device_get_uid(const NfcDevice* instance, size_t* uid_len) {
    if(!nfc_device_protocol_supported(instance->protocol)) {
        if(uid_len) *uid_len = 0;
        return NULL;
    }
    return nfc_device_protocols[instance->protocol].get_uid(
        instance->protocol_data[instance->protocol], uid_len);
}

bool nfc_device_set_uid(NfcDevice* instance, const uint8_t* uid, size_t uid_len) {
    if(!nfc_device_protocol_supported(instance->protocol)) return false;
    return nfc_device_protocols[instance->protocol].set_uid(
        instance->protocol_data[instance->protocol], uid, uid_len);
}

void nfc_device_set_data(NfcDevice* instance, NfcProtocol protocol, const NfcDeviceData* protocol_data) {
    furi_check(nfc_device_protocol_supported(protocol));
    void* data = nfc_device_get_or_alloc(instance, protocol);
    nfc_device_protocols[protocol].copy(data, protocol_data);
    instance->protocol = protocol;
}

void nfc_device_copy_data(const NfcDevice* instance, NfcProtocol protocol, NfcDeviceData* protocol_data) {
    furi_check(nfc_device_protocol_supported(protocol));
    furi_check(instance->protocol_data[protocol]);
    nfc_device_protocols[protocol].copy(protocol_data, instance->protocol_data[protocol]);
}

bool nfc_device_is_equal_data(const NfcDevice* instance, NfcProtocol protocol, const NfcDeviceData* protocol_data) {
    if(!nfc_device_protocol_supported(protocol) || !instance->protocol_data[protocol]) return false;
    return nfc_device_protocols[protocol].is_equal(instance->protocol_data[protocol], protocol_data);
}

bool nfc_device_is_equal(const NfcDevice* instance, const NfcDevice* other) {
    if(instance->protocol != other->protocol) return false;
    if(!nfc_device_protocol_supported(instance->protocol)) return true;
    return nfc_device_protocols[instance->protocol].is_equal(
        instance->protocol_data[instance->protocol], other->protocol_data[instance->protocol]);
}

void nfc_device_set_loading_callback(NfcDevice* instance, NfcLoadingCallback callback, void* context) {
    instance->loading_callback = callback;
    instance->loading_context = context;
}

/* ---- file format ---- */

#define NFC_FILE_HEADER "Flipper NFC device"

static const uint8_t* nfc_device_protocol_uid(const NfcDevice* instance, NfcProtocol protocol, size_t* len) {
    return nfc_device_protocols[protocol].get_uid(instance->protocol_data[protocol], len);
}

bool nfc_device_save(NfcDevice* instance, const char* path) {
    if(!nfc_device_protocol_supported(instance->protocol)) return false;
    if(instance->loading_callback) instance->loading_callback(instance->loading_context, true);

    FlipperFormat* ff = flipper_format_alloc();
    bool saved = false;
    do {
        if(!flipper_format_write_header(ff, NFC_FILE_HEADER, NFC_CURRENT_FORMAT_VERSION)) break;
        if(!flipper_format_write_comment(
               ff, "Nfc device type can be UID, Mifare Ultralight, Mifare Classic, ISO14443-4A..."))
            break;
        if(!flipper_format_write_string(
               ff, "Device type", nfc_device_protocols[instance->protocol].name))
            break;
        if(!flipper_format_write_comment(ff, "UID is common for all formats")) break;
        size_t uid_len = 0;
        const uint8_t* uid = nfc_device_protocol_uid(instance, instance->protocol, &uid_len);
        if(!flipper_format_write_hex(ff, "UID", uid, uid_len)) break;
        if(!nfc_device_protocols[instance->protocol].save(
               instance->protocol_data[instance->protocol], ff))
            break;
        saved = flipper_format_save(ff, path);
    } while(false);
    flipper_format_free(ff);

    if(instance->loading_callback) instance->loading_callback(instance->loading_context, false);
    return saved;
}

bool nfc_device_load(NfcDevice* instance, const char* path) {
    if(instance->loading_callback) instance->loading_callback(instance->loading_context, true);
    nfc_device_clear(instance);

    FlipperFormat* ff = flipper_format_alloc();
    FuriString* device_type = furi_string_alloc();
    bool loaded = false;
    do {
        if(!flipper_format_load(ff, path)) break;
        char header[32] = {0};
        uint32_t version = 0;
        if(!flipper_format_read_header(ff, header, sizeof(header), &version)) break;
        if(strcmp(header, NFC_FILE_HEADER) != 0) break;
        if(version < NFC_MINIMUM_SUPPORTED_FORMAT_VERSION) break;

        char type_name[48] = {0};
        if(!flipper_format_read_string(ff, "Device type", type_name, sizeof(type_name))) break;
        furi_string_set(device_type, type_name);

        /* Find the protocol whose verify accepts this device type. */
        NfcProtocol protocol = NfcProtocolInvalid;
        for(NfcProtocol i = 0; i < NfcProtocolNum; i++) {
            if(!nfc_device_protocol_supported(i)) continue;
            void* probe = nfc_device_protocols[i].alloc();
            const bool match = nfc_device_protocols[i].verify(probe, device_type);
            nfc_device_protocols[i].free(probe);
            if(match) {
                protocol = i;
                break;
            }
        }
        if(protocol == NfcProtocolInvalid) break;

        void* data = nfc_device_get_or_alloc(instance, protocol);
        /* UID is written before the protocol block; set it on the base data. */
        uint8_t uid[10];
        for(size_t uid_len = 10; uid_len >= 4; uid_len--) {
            flipper_format_rewind(ff);
            if(flipper_format_read_hex(ff, "UID", uid, uid_len)) {
                nfc_device_protocols[protocol].set_uid(data, uid, uid_len);
                break;
            }
        }
        flipper_format_rewind(ff);
        if(!nfc_device_protocols[protocol].load(data, ff, version)) break;
        instance->protocol = protocol;
        loaded = true;
    } while(false);

    furi_string_free(device_type);
    flipper_format_free(ff);
    if(!loaded) nfc_device_clear(instance);
    if(instance->loading_callback) instance->loading_callback(instance->loading_context, false);
    return loaded;
}

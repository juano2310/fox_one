#include <furi.h>

#include <stdlib.h>
#include <string.h>

#include <lfrfid/em4100.h>
#include <lfrfid/protocols/lfrfid_protocols.h>

/* Flipper's 125 kHz protocol table. The EM4100 family is complete: decode,
 * encode, render and T5577 write data. The other protocols are names, makers
 * and data sizes only, so their .rfid files load, save and show as hex. */

/* ---- EM4100, EM4100/32, EM4100/16 ---- */

typedef struct {
    uint8_t data[EM4100_DATA_SIZE];
    uint8_t clock_per_bit;
    Em4100Decoder decoder;
    uint64_t frame; /* encoder */
    uint8_t half;
} ProtocolEm4100;

static void* em4100_alloc_clocked(uint8_t clock_per_bit) {
    ProtocolEm4100* protocol = calloc(1, sizeof(ProtocolEm4100));
    furi_check(protocol);
    protocol->clock_per_bit = clock_per_bit;
    return protocol;
}

static void* protocol_em4100_alloc(void) {
    return em4100_alloc_clocked(64);
}

static void* protocol_em4100_32_alloc(void) {
    return em4100_alloc_clocked(32);
}

static void* protocol_em4100_16_alloc(void) {
    return em4100_alloc_clocked(16);
}

static void protocol_em4100_free(void* protocol) {
    free(protocol);
}

static uint8_t* protocol_em4100_get_data(void* context) {
    return ((ProtocolEm4100*)context)->data;
}

static void protocol_em4100_decoder_start(void* context) {
    ProtocolEm4100* protocol = context;
    em4100_decoder_reset(&protocol->decoder);
}

static bool protocol_em4100_decoder_feed(void* context, bool level, uint32_t duration) {
    ProtocolEm4100* protocol = context;
    uint8_t data[EM4100_DATA_SIZE];
    if(em4100_decoder_feed_clocked(&protocol->decoder, protocol->clock_per_bit, level, duration, data)) {
        memcpy(protocol->data, data, sizeof(data));
        return true;
    }
    return false;
}

static bool protocol_em4100_encoder_start(void* context) {
    ProtocolEm4100* protocol = context;
    protocol->frame = em4100_encode(protocol->data);
    protocol->half = 0;
    return true;
}

/* One half bit at a time, as Flipper's encoder: the duration is in carrier
 * cycles (clock_per_bit / 2), a 1 is high then low. */
static LevelDuration protocol_em4100_encoder_yield(void* context) {
    ProtocolEm4100* protocol = context;
    const bool bit = (protocol->frame >> (63 - protocol->half / 2)) & 1;
    const bool level = (protocol->half % 2 == 0) ? bit : !bit;
    protocol->half = (uint8_t)((protocol->half + 1) % 128);
    return level_duration_make(level, protocol->clock_per_bit / 2);
}

static void protocol_em4100_render_data(void* context, FuriString* result) {
    ProtocolEm4100* protocol = context;
    const uint8_t* data = protocol->data;
    furi_string_printf(
        result,
        "FC: %03u\nCard: %05hu (RF/%hhu)",
        data[2],
        (uint16_t)((data[3] << 8) | data[4]),
        protocol->clock_per_bit);
}

static bool protocol_em4100_write_data(void* context, void* data) {
    ProtocolEm4100* protocol = context;
    LFRFIDWriteRequest* request = data;
    if(request->write_type != LFRFIDWriteTypeT5577) {
        return false; /* EM4305: not written by Fox One */
    }
    em4100_to_t5577(protocol->data, protocol->clock_per_bit, &request->t5577);
    return true;
}

#define EM4100_BASE(protocol_name, alloc_function)                                     \
    {                                                                                  \
        .name = protocol_name,                                                         \
        .manufacturer = "EM-Micro",                                                    \
        .data_size = EM4100_DATA_SIZE,                                                 \
        .features = LFRFIDFeatureASK | LFRFIDFeaturePSK,                               \
        .validate_count = 3,                                                           \
        .alloc = alloc_function,                                                       \
        .free = protocol_em4100_free,                                                  \
        .get_data = protocol_em4100_get_data,                                          \
        .decoder = {.start = protocol_em4100_decoder_start, .feed = protocol_em4100_decoder_feed}, \
        .encoder = {.start = protocol_em4100_encoder_start, .yield = protocol_em4100_encoder_yield}, \
        .render_data = protocol_em4100_render_data,                                    \
        .render_brief_data = protocol_em4100_render_data,                              \
        .write_data = protocol_em4100_write_data,                                      \
    }

static const ProtocolBase protocol_em4100 = EM4100_BASE("EM4100", protocol_em4100_alloc);
static const ProtocolBase protocol_em4100_32 = EM4100_BASE("EM4100/32", protocol_em4100_32_alloc);
static const ProtocolBase protocol_em4100_16 = EM4100_BASE("EM4100/16", protocol_em4100_16_alloc);

/* ---- The others: known by name and size ---- */

#define KNOWN_MAX_DATA_SIZE 28 /* Indala224 */

static void* protocol_known_alloc(void) {
    uint8_t* data = calloc(1, KNOWN_MAX_DATA_SIZE);
    furi_check(data);
    return data;
}

static void protocol_known_free(void* protocol) {
    free(protocol);
}

static uint8_t* protocol_known_get_data(void* protocol) {
    return protocol;
}

#define KNOWN_BASE(protocol_name, maker, size, feature) \
    {                                                   \
        .name = protocol_name,                          \
        .manufacturer = maker,                          \
        .data_size = size,                              \
        .features = feature,                            \
        .validate_count = 3,                            \
        .alloc = protocol_known_alloc,                  \
        .free = protocol_known_free,                    \
        .get_data = protocol_known_get_data,            \
    }

#define ASK LFRFIDFeatureASK
#define PSK LFRFIDFeaturePSK

static const ProtocolBase protocol_electra = KNOWN_BASE("Electra", "Electra Group", 8, ASK | PSK);
static const ProtocolBase protocol_h10301 = KNOWN_BASE("H10301", "HID", 3, ASK);
static const ProtocolBase protocol_idteck = KNOWN_BASE("Idteck", "IDTECK", 8, PSK);
static const ProtocolBase protocol_indala26 = KNOWN_BASE("Indala26", "Motorola", 4, PSK);
static const ProtocolBase protocol_io_prox_xsf = KNOWN_BASE("IoProxXSF", "Kantech", 4, ASK);
static const ProtocolBase protocol_awid = KNOWN_BASE("AWID", "AWID", 9, ASK);
static const ProtocolBase protocol_fdx_a = KNOWN_BASE("FDX-A", "FECAVA", 5, ASK);
static const ProtocolBase protocol_fdx_b = KNOWN_BASE("FDX-B", "ISO", 11, ASK);
static const ProtocolBase protocol_hid_generic = KNOWN_BASE("HIDProx", "Generic", 6, ASK);
static const ProtocolBase protocol_hid_ex_generic = KNOWN_BASE("HIDExt", "Generic", 12, ASK);
static const ProtocolBase protocol_pyramid = KNOWN_BASE("Pyramid", "Farpointe", 4, ASK);
static const ProtocolBase protocol_viking = KNOWN_BASE("Viking", "Viking", 4, ASK);
static const ProtocolBase protocol_jablotron = KNOWN_BASE("Jablotron", "Jablotron", 5, ASK);
static const ProtocolBase protocol_paradox = KNOWN_BASE("Paradox", "Paradox", 6, ASK);
static const ProtocolBase protocol_pac_stanley = KNOWN_BASE("PAC/Stanley", "N/A", 4, ASK);
static const ProtocolBase protocol_keri = KNOWN_BASE("Keri", "Keri", 4, PSK);
static const ProtocolBase protocol_gallagher = KNOWN_BASE("Gallagher", "Gallagher", 8, ASK);
static const ProtocolBase protocol_nexwatch = KNOWN_BASE("Nexwatch", "Honeywell", 8, PSK);
static const ProtocolBase protocol_securakey = KNOWN_BASE("Radio Key", "Securakey", 6, ASK);
static const ProtocolBase protocol_gproxii = KNOWN_BASE("GProxII", "Guardall", 12, ASK);
static const ProtocolBase protocol_noralsy = KNOWN_BASE("Noralsy", "Noralsy", 12, ASK);
static const ProtocolBase protocol_indala224 = KNOWN_BASE("Indala224", "Motorola", 28, PSK);
static const ProtocolBase protocol_pyramid_ext = KNOWN_BASE("PyramidExt", "Farpointe", 13, ASK);

const ProtocolBase* const lfrfid_protocols[] = {
    [LFRFIDProtocolEM4100] = &protocol_em4100,
    [LFRFIDProtocolEM410032] = &protocol_em4100_32,
    [LFRFIDProtocolEM410016] = &protocol_em4100_16,
    [LFRFIDProtocolElectra] = &protocol_electra,
    [LFRFIDProtocolH10301] = &protocol_h10301,
    [LFRFIDProtocolIdteck] = &protocol_idteck,
    [LFRFIDProtocolIndala26] = &protocol_indala26,
    [LFRFIDProtocolIOProxXSF] = &protocol_io_prox_xsf,
    [LFRFIDProtocolAwid] = &protocol_awid,
    [LFRFIDProtocolFDXA] = &protocol_fdx_a,
    [LFRFIDProtocolFDXB] = &protocol_fdx_b,
    [LFRFIDProtocolHidGeneric] = &protocol_hid_generic,
    [LFRFIDProtocolHidExGeneric] = &protocol_hid_ex_generic,
    [LFRFIDProtocolPyramid] = &protocol_pyramid,
    [LFRFIDProtocolViking] = &protocol_viking,
    [LFRFIDProtocolJablotron] = &protocol_jablotron,
    [LFRFIDProtocolParadox] = &protocol_paradox,
    [LFRFIDProtocolPACStanley] = &protocol_pac_stanley,
    [LFRFIDProtocolKeri] = &protocol_keri,
    [LFRFIDProtocolGallagher] = &protocol_gallagher,
    [LFRFIDProtocolNexwatch] = &protocol_nexwatch,
    [LFRFIDProtocolSecurakey] = &protocol_securakey,
    [LFRFIDProtocolGProxII] = &protocol_gproxii,
    [LFRFIDProtocolNoralsy] = &protocol_noralsy,
    [LFRFIDProtocolIndala224] = &protocol_indala224,
    [LFRFIDProtocolPyramidExt] = &protocol_pyramid_ext,
};

_Static_assert(COUNT_OF(lfrfid_protocols) == LFRFIDProtocolMax, "one entry per LFRFIDProtocol");

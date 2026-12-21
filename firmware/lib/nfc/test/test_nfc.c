/* Host tests for the Flipper-compatible NFC library, run against the simulated
 * PN532 (lib/drivers/pn532_sim). Built and run by `make -C targets/host unit`. */
#include <stdio.h>
#include <string.h>

#include <furi.h>

#include <drivers/pn532.h>
#include <drivers/pn532_sim.h>

#include <nfc/nfc.h>
#include <nfc/nfc_platform.h>
#include <nfc/nfc_poller.h>
#include <nfc/nfc_scanner.h>
#include <nfc/nfc_listener.h>
#include <nfc/nfc_device.h>
#include <nfc/helpers/iso14443_crc.h>
#include <nfc/helpers/nfc_util.h>
#include <nfc/helpers/nfc_data_generator.h>
#include <nfc/protocols/mf_ultralight/mf_ultralight.h>
#include <nfc/protocols/mf_ultralight/mf_ultralight_poller.h>
#include <nfc/protocols/mf_ultralight/mf_ultralight_poller_sync.h>
#include <nfc/protocols/mf_classic/mf_classic.h>
#include <nfc/protocols/mf_classic/mf_classic_poller.h>
#include <nfc/protocols/mf_classic/mf_classic_poller_sync.h>
#include <nfc/protocols/iso14443_4a/iso14443_4a.h>
#include <nfc/protocols/iso14443_4a/iso14443_4a_poller.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        checks++;                                                       \
        if(!(condition)) {                                              \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                               \
    } while(0)

/* ---- a platform over a simulated PN532 ---- */

static Pn532Sim* g_sim;
static Pn532 g_pn532;

static const Pn532* test_acquire(void) {
    return &g_pn532;
}
static void test_release(void) {
}
static NfcPlatformThread* test_thread_start(const char* name, uint32_t stack, int32_t (*body)(void*), void* ctx) {
    FuriThread* thread = furi_thread_alloc_ex(name, stack, body, ctx);
    furi_thread_start(thread);
    return (NfcPlatformThread*)thread;
}
static void test_thread_join(NfcPlatformThread* thread) {
    furi_thread_join((FuriThread*)thread);
    furi_thread_free((FuriThread*)thread);
}

static const NfcPlatform test_platform = {
    .acquire = test_acquire,
    .release = test_release,
    .thread_start = test_thread_start,
    .thread_join = test_thread_join,
    .delay_ms = furi_delay_ms,
    .get_tick_ms = furi_get_tick,
};

static void test_set_card(const Pn532SimCard* card) {
    pn532_sim_set_card(g_sim, card);
}

/* ---- helpers ---- */

static void test_crc_and_parity(void) {
    /* The CRC of "12 34" is well known for ISO 14443-A (0x2697 -> 97 26). */
    BitBuffer* buf = bit_buffer_alloc(8);
    const uint8_t data[] = {0x12, 0x34};
    bit_buffer_copy_bytes(buf, data, sizeof(data));
    iso14443_crc_append(Iso14443CrcTypeA, buf);
    CHECK(bit_buffer_get_size_bytes(buf) == 4);
    CHECK(iso14443_crc_check(Iso14443CrcTypeA, buf));
    iso14443_crc_trim(buf);
    CHECK(bit_buffer_get_size_bytes(buf) == 2);
    bit_buffer_free(buf);

    CHECK(nfc_util_even_parity8(0x00) == 0);
    CHECK(nfc_util_even_parity8(0x01) == 1);
    CHECK(nfc_util_odd_parity8(0x00) == 1);
    CHECK(nfc_util_odd_parity8(0xFF) == 1);
}

static void test_bit_buffer(void) {
    BitBuffer* a = bit_buffer_alloc(16);
    bit_buffer_append_byte(a, 0xAB);
    bit_buffer_append_byte(a, 0xCD);
    CHECK(bit_buffer_get_size_bytes(a) == 2);
    CHECK(bit_buffer_get_byte(a, 1) == 0xCD);
    /* a 7-bit short frame */
    bit_buffer_reset(a);
    for(int i = 0; i < 7; i++) bit_buffer_append_bit(a, (0x26 >> i) & 1);
    CHECK(bit_buffer_get_size(a) == 7);
    CHECK(bit_buffer_has_partial_byte(a));
    CHECK(bit_buffer_get_byte(a, 0) == 0x26);
    bit_buffer_free(a);
}

/* ---- MfUltralight ---- */

typedef struct {
    bool read_success;
    volatile bool done;
    MfUltralightData* data;
} MfuReadCtx;

static NfcCommand mfu_read_callback(NfcGenericEvent event, void* context) {
    MfuReadCtx* ctx = context;
    const MfUltralightPollerEvent* mfu_event = event.event_data;
    if(mfu_event->type == MfUltralightPollerEventTypeAuthRequest) {
        mfu_event->data->auth_context.skip_auth = true;
        return NfcCommandContinue;
    }
    if(mfu_event->type == MfUltralightPollerEventTypeReadSuccess) {
        mf_ultralight_copy(ctx->data, mf_ultralight_poller_get_data(event.instance));
        ctx->read_success = true;
        ctx->done = true;
        return NfcCommandStop;
    }
    if(mfu_event->type == MfUltralightPollerEventTypeReadFailed) {
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

static void test_mf_ultralight(void) {
    const uint8_t uid[7] = {0x04, 0xA2, 0x5B, 0x1C, 0x7F, 0x61, 0x80};
    Pn532SimCard card;
    pn532_sim_card_ntag215(&card, uid);
    test_set_card(&card);

    Nfc* nfc = nfc_alloc();
    CHECK(nfc != NULL);
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolMfUltralight);
    CHECK(poller != NULL);
    CHECK(nfc_poller_get_protocol(poller) == NfcProtocolMfUltralight);

    MfUltralightData* data = mf_ultralight_alloc();
    MfuReadCtx ctx = {.data = data, .done = false};
    nfc_poller_start(poller, mfu_read_callback, &ctx);
    while(!ctx.done) furi_delay_ms(10);
    nfc_poller_stop(poller);

    CHECK(ctx.read_success);
    CHECK(data->type == MfUltralightTypeNTAG215);
    CHECK(data->pages_total == 135);
    CHECK(data->pages_read == 135);
    /* page 3 is the capability container of an NTAG215 */
    CHECK(data->page[3].data[0] == 0xE1 && data->page[3].data[1] == 0x10);
    size_t uid_len = 0;
    const uint8_t* read_uid = mf_ultralight_get_uid(data, &uid_len);
    CHECK(uid_len == 7 && memcmp(read_uid, uid, 7) == 0);

    mf_ultralight_free(data);
    nfc_poller_free(poller);
    nfc_free(nfc);

    /* sync single-page read */
    nfc = nfc_alloc();
    MfUltralightPage page;
    CHECK(mf_ultralight_poller_sync_read_page(nfc, 3, &page) == MfUltralightErrorNone);
    CHECK(page.data[0] == 0xE1);
    MfUltralightVersion version;
    CHECK(mf_ultralight_poller_sync_read_version(nfc, &version) == MfUltralightErrorNone);
    CHECK(version.storage_size == 0x11);
    nfc_free(nfc);
}

/* ---- MfClassic ---- */

typedef struct {
    volatile bool done;
    bool success;
    MfClassicData* data;
} MfcReadCtx;

static NfcCommand mfc_read_callback(NfcGenericEvent event, void* context) {
    MfcReadCtx* ctx = context;
    const MfClassicPollerEvent* mfc_event = event.event_data;
    if(mfc_event->type == MfClassicPollerEventTypeRequestMode) {
        mfc_event->data->poller_mode.mode = MfClassicPollerModeRead;
    } else if(mfc_event->type == MfClassicPollerEventTypeRequestReadSector) {
        /* default transport key for every sector */
        memset(mfc_event->data->read_sector_request_data.key.data, 0xFF, 6);
        mfc_event->data->read_sector_request_data.key_type = MfClassicKeyTypeA;
        mfc_event->data->read_sector_request_data.key_provided = true;
    } else if(mfc_event->type == MfClassicPollerEventTypeSuccess) {
        mf_classic_copy(ctx->data, mf_classic_poller_get_data(event.instance));
        ctx->success = true;
        ctx->done = true;
        return NfcCommandStop;
    } else if(mfc_event->type == MfClassicPollerEventTypeFail) {
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

static void test_mf_classic(void) {
    const uint8_t uid[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    Pn532SimCard card;
    pn532_sim_card_classic_1k(&card, uid);
    test_set_card(&card);

    Nfc* nfc = nfc_alloc();
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolMfClassic);
    MfClassicData* data = mf_classic_alloc();
    MfcReadCtx ctx = {.data = data, .done = false};
    nfc_poller_start(poller, mfc_read_callback, &ctx);
    while(!ctx.done) furi_delay_ms(10);
    nfc_poller_stop(poller);

    CHECK(ctx.success);
    CHECK(data->type == MfClassicType1k);
    CHECK(mf_classic_get_total_sectors_num(data->type) == 16);
    CHECK(mf_classic_is_key_found(data, 0, MfClassicKeyTypeA));
    CHECK(mf_classic_is_block_read(data, 1));
    uint8_t sectors_read = 0, keys_found = 0;
    mf_classic_get_read_sectors_and_keys(data, &sectors_read, &keys_found);
    CHECK(sectors_read == 16);
    /* block 0 holds the UID */
    CHECK(memcmp(data->block[0].data, uid, 4) == 0);

    mf_classic_free(data);
    nfc_poller_free(poller);
    nfc_free(nfc);

    /* block helpers */
    CHECK(mf_classic_get_first_block_num_of_sector(1) == 4);
    CHECK(mf_classic_get_sector_trailer_num_by_sector(0) == 3);
    CHECK(mf_classic_get_sector_by_block(5) == 1);
    CHECK(mf_classic_is_sector_trailer(7));
    CHECK(!mf_classic_is_sector_trailer(6));

    /* sync auth / read / write */
    nfc = nfc_alloc();
    MfClassicType type;
    CHECK(mf_classic_poller_sync_detect_type(nfc, &type) == MfClassicErrorNone);
    CHECK(type == MfClassicType1k);
    nfc_free(nfc);

    nfc = nfc_alloc();
    MfClassicKey key;
    memset(key.data, 0xFF, 6);
    MfClassicBlock block;
    CHECK(mf_classic_poller_sync_read_block(nfc, 1, &key, MfClassicKeyTypeA, &block) == MfClassicErrorNone);
    MfClassicKey wrong;
    memset(wrong.data, 0xA5, 6);
    CHECK(
        mf_classic_poller_sync_read_block(nfc, 1, &wrong, MfClassicKeyTypeA, &block) == MfClassicErrorAuth);
    nfc_free(nfc);

    nfc = nfc_alloc();
    MfClassicBlock write_block;
    for(int i = 0; i < 16; i++) write_block.data[i] = (uint8_t)(0x30 + i);
    CHECK(
        mf_classic_poller_sync_write_block(nfc, 5, &key, MfClassicKeyTypeA, &write_block) ==
        MfClassicErrorNone);
    MfClassicBlock read_back;
    CHECK(
        mf_classic_poller_sync_read_block(nfc, 5, &key, MfClassicKeyTypeA, &read_back) ==
        MfClassicErrorNone);
    CHECK(memcmp(read_back.data, write_block.data, 16) == 0);
    nfc_free(nfc);
}

/* ---- Iso14443_4a ---- */

typedef struct {
    volatile bool done;
    bool ready;
    uint8_t sw1;
    uint8_t sw2;
} Iso4aCtx;

static NfcCommand iso4a_callback(NfcGenericEvent event, void* context) {
    Iso4aCtx* ctx = context;
    const Iso14443_4aPollerEvent* iso_event = event.event_data;
    if(iso_event->type == Iso14443_4aPollerEventTypeReady) {
        Iso14443_4aPoller* poller = event.instance;
        BitBuffer* tx = bit_buffer_alloc(32);
        BitBuffer* rx = bit_buffer_alloc(32);
        const uint8_t select[] = {
            0x00, 0xA4, 0x04, 0x00, 0x07, 0xF0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x00};
        bit_buffer_copy_bytes(tx, select, sizeof(select));
        const Iso14443_4aError error = iso14443_4a_poller_send_block(poller, tx, rx);
        if(error == Iso14443_4aErrorNone && bit_buffer_get_size_bytes(rx) == 2) {
            ctx->ready = true;
            ctx->sw1 = bit_buffer_get_byte(rx, 0);
            ctx->sw2 = bit_buffer_get_byte(rx, 1);
        }
        bit_buffer_free(tx);
        bit_buffer_free(rx);
        ctx->done = true;
        return NfcCommandStop;
    } else if(iso_event->type == Iso14443_4aPollerEventTypeError) {
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

static void test_iso14443_4a(void) {
    const uint8_t uid[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    Pn532SimCard card;
    pn532_sim_card_iso14443_4a(&card, uid);
    test_set_card(&card);

    Nfc* nfc = nfc_alloc();
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolIso14443_4a);
    Iso4aCtx ctx = {.done = false};
    nfc_poller_start(poller, iso4a_callback, &ctx);
    while(!ctx.done) furi_delay_ms(10);
    nfc_poller_stop(poller);
    CHECK(ctx.ready);
    CHECK(ctx.sw1 == 0x90 && ctx.sw2 == 0x00);

    const Iso14443_4aData* data = nfc_poller_get_data(poller);
    CHECK(data != NULL);
    uint32_t historical_count = 0;
    const uint8_t* historical = iso14443_4a_get_historical_bytes(data, &historical_count);
    CHECK(historical_count == 3 && historical[0] == 'F');

    nfc_poller_free(poller);
    nfc_free(nfc);
}

/* ---- scanner ---- */

typedef struct {
    volatile bool done;
    size_t protocol_num;
    NfcProtocol protocols[8];
} ScanCtx;

static void scan_callback(NfcScannerEvent event, void* context) {
    ScanCtx* ctx = context;
    if(event.type == NfcScannerEventTypeDetected) {
        ctx->protocol_num = event.data.protocol_num;
        for(size_t i = 0; i < event.data.protocol_num && i < 8; i++) {
            ctx->protocols[i] = event.data.protocols[i];
        }
        ctx->done = true;
    }
}

static bool scan_has(const ScanCtx* ctx, NfcProtocol protocol) {
    for(size_t i = 0; i < ctx->protocol_num; i++) {
        if(ctx->protocols[i] == protocol) return true;
    }
    return false;
}

static void test_scanner(void) {
    const uint8_t uid[7] = {0x04, 0xA2, 0x5B, 0x1C, 0x7F, 0x61, 0x80};
    Pn532SimCard card;
    pn532_sim_card_ntag215(&card, uid);
    test_set_card(&card);

    Nfc* nfc = nfc_alloc();
    NfcScanner* scanner = nfc_scanner_alloc(nfc);
    ScanCtx ctx = {.done = false};
    nfc_scanner_start(scanner, scan_callback, &ctx);
    while(!ctx.done) furi_delay_ms(10);
    nfc_scanner_stop(scanner);
    CHECK(scan_has(&ctx, NfcProtocolIso14443_3a));
    CHECK(scan_has(&ctx, NfcProtocolMfUltralight));
    nfc_scanner_free(scanner);
    nfc_free(nfc);
}

/* ---- nfc_device save / load ---- */

static void test_device_save_load(void) {
    NfcDevice* device = nfc_device_alloc();
    nfc_data_generator_fill_data(NfcDataGeneratorTypeNTAG215, device);
    CHECK(nfc_device_get_protocol(device) == NfcProtocolMfUltralight);
    size_t uid_len = 0;
    const uint8_t* uid = nfc_device_get_uid(device, &uid_len);
    CHECK(uid_len == 7);
    uint8_t saved_uid[7];
    memcpy(saved_uid, uid, 7);

    const char* path = "/tmp/fox_nfc_test.nfc";
    CHECK(nfc_device_save(device, path));

    NfcDevice* loaded = nfc_device_alloc();
    CHECK(nfc_device_load(loaded, path));
    CHECK(nfc_device_get_protocol(loaded) == NfcProtocolMfUltralight);
    const uint8_t* loaded_uid = nfc_device_get_uid(loaded, &uid_len);
    CHECK(uid_len == 7 && memcmp(loaded_uid, saved_uid, 7) == 0);
    CHECK(nfc_device_is_equal(device, loaded));

    nfc_device_free(loaded);
    nfc_device_free(device);
    remove(path);

    /* a MIFARE Classic too */
    device = nfc_device_alloc();
    nfc_data_generator_fill_data(NfcDataGeneratorTypeMfClassic1k_4b, device);
    CHECK(nfc_device_get_protocol(device) == NfcProtocolMfClassic);
    CHECK(nfc_device_save(device, path));
    loaded = nfc_device_alloc();
    CHECK(nfc_device_load(loaded, path));
    CHECK(nfc_device_get_protocol(loaded) == NfcProtocolMfClassic);
    CHECK(nfc_device_is_equal(device, loaded));
    nfc_device_free(loaded);
    nfc_device_free(device);
    remove(path);
}

static void test_protocol_tree(void) {
    CHECK(nfc_protocol_get_parent(NfcProtocolMfClassic) == NfcProtocolIso14443_3a);
    CHECK(nfc_protocol_get_parent(NfcProtocolIso14443_4a) == NfcProtocolIso14443_3a);
    CHECK(nfc_protocol_has_parent(NfcProtocolMfUltralight, NfcProtocolIso14443_3a));
    CHECK(!nfc_protocol_has_parent(NfcProtocolIso14443_3a, NfcProtocolMfClassic));
    CHECK(strcmp(nfc_device_get_protocol_name(NfcProtocolMfClassic), "Mifare Classic") == 0);
}

static void test_unsupported(void) {
    /* ISO 15693 has no poller on the PN532. */
    Nfc* nfc = nfc_alloc();
    CHECK(nfc_poller_alloc(nfc, NfcProtocolIso15693_3) == NULL);
    /* The PN532 cannot emulate a MIFARE Classic as a listener. */
    MfClassicData* data = mf_classic_alloc();
    CHECK(nfc_listener_alloc(nfc, NfcProtocolMfClassic, data) == NULL);
    mf_classic_free(data);
    nfc_free(nfc);
}

int main(void) {
    furi_init();
    g_sim = pn532_sim_alloc();
    g_pn532.write = pn532_sim_write;
    g_pn532.read = pn532_sim_read;
    g_pn532.delay_ms = furi_delay_ms;
    g_pn532.bus = g_sim;
    nfc_platform_set(&test_platform);

    test_crc_and_parity();
    test_bit_buffer();
    test_mf_ultralight();
    test_mf_classic();
    test_iso14443_4a();
    test_scanner();
    test_device_save_load();
    test_protocol_tree();
    test_unsupported();

    pn532_sim_free(g_sim);
    printf("nfc: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

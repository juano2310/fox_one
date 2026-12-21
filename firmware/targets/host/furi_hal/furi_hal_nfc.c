#include <stdlib.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_nfc.h>

#include <drivers/pn532.h>
#include <drivers/pn532_sim.h>
#include <nfc/nfc_platform.h>

/* A simulated PN532 (lib/drivers/pn532_sim) driven by the real driver. A card
 * "arrives" one second after the controller is powered up: an NTAG215 by
 * default; FOX_NFC_CARD=classic, iso4a, iso4b or felica picks another one, and
 * FOX_NFC_CARD=none leaves the field empty. */

#define SIM_CARD_DELAY_MS 1000

static Pn532Sim* sim;
static FuriMutex* nfc_mutex;
static bool nfc_busy;
static bool nfc_powered;
static bool card_inserted;
static uint32_t powered_at;

static void sim_card(Pn532SimCard* card) {
    static const uint8_t uid7[7] = {0x04, 0xA2, 0x5B, 0x1C, 0x7F, 0x61, 0x80};
    static const uint8_t uid4[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    static const uint8_t idm[8] = {0x01, 0x2E, 0x3D, 0x4C, 0x5B, 0x6A, 0x79, 0x88};
    const char* choice = getenv("FOX_NFC_CARD");
    memset(card, 0, sizeof(*card));
    if(!choice || strcmp(choice, "ntag215") == 0) {
        pn532_sim_card_ntag215(card, uid7);
    } else if(strcmp(choice, "classic") == 0) {
        pn532_sim_card_classic_1k(card, uid4);
    } else if(strcmp(choice, "iso4a") == 0) {
        pn532_sim_card_iso14443_4a(card, uid7);
    } else if(strcmp(choice, "iso4b") == 0) {
        pn532_sim_card_iso14443_4b(card, uid4);
    } else if(strcmp(choice, "felica") == 0) {
        pn532_sim_card_felica(card, idm);
    }
}

static void sim_check_arrival(void) {
    if(!card_inserted && nfc_powered && furi_get_tick() - powered_at >= SIM_CARD_DELAY_MS) {
        Pn532SimCard card;
        sim_card(&card);
        pn532_sim_set_card(sim, card.type == Pn532SimCardNone ? NULL : &card);
        card_inserted = true;
    }
}

static bool nfc_write(void* bus, const uint8_t* data, size_t length) {
    sim_check_arrival();
    return pn532_sim_write(bus, data, length);
}

static bool nfc_read(void* bus, uint8_t* data, size_t length) {
    sim_check_arrival();
    return pn532_sim_read(bus, data, length);
}

static Pn532 pn532 = {
    .write = nfc_write,
    .read = nfc_read,
    .delay_ms = furi_delay_ms,
    .bus = NULL,
};

static bool nfc_reserve(void) {
    if(!nfc_mutex) furi_hal_nfc_init();
    furi_mutex_acquire(nfc_mutex, FuriWaitForever);
    const bool reserved = !nfc_busy;
    nfc_busy = true;
    furi_mutex_release(nfc_mutex);
    return reserved;
}

static void nfc_unreserve(void) {
    furi_mutex_acquire(nfc_mutex, FuriWaitForever);
    nfc_busy = false;
    furi_mutex_release(nfc_mutex);
}

static bool nfc_power_up(void) {
    if(nfc_powered) return true;
    /* Out of power-down: a fresh chip, and the card leaves the field. */
    pn532_sim_set_card(sim, NULL);
    card_inserted = false;
    powered_at = furi_get_tick();
    nfc_powered = true;
    Pn532Version version;
    if(!pn532_get_firmware_version(&pn532, &version) || !pn532_sam_configuration(&pn532)) {
        nfc_powered = false;
        return false;
    }
    return true;
}

static void nfc_power_down(void) {
    nfc_powered = false;
}

bool furi_hal_nfc_start(void) {
    if(!nfc_reserve()) {
        return false;
    }
    if(!nfc_power_up()) {
        nfc_unreserve();
        return false;
    }
    return true;
}

void furi_hal_nfc_stop(void) {
    nfc_power_down();
    nfc_unreserve();
}

bool furi_hal_nfc_get_version(uint8_t* ic, uint8_t* major, uint8_t* minor) {
    Pn532Version version;
    if(!nfc_powered || !pn532_get_firmware_version(&pn532, &version)) {
        return false;
    }
    if(ic) *ic = version.ic;
    if(major) *major = version.version;
    if(minor) *minor = version.revision;
    return true;
}

bool furi_hal_nfc_poll_a(FuriHalNfcTargetA* target, uint32_t timeout_ms) {
    furi_check(target);
    Pn532TargetA found;
    if(!nfc_powered || !pn532_read_passive_target_a(&pn532, &found, timeout_ms)) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    memcpy(target->atqa, found.atqa, sizeof(target->atqa));
    target->sak = found.sak;
    target->uid_length = found.uid_length;
    memcpy(target->uid, found.uid, found.uid_length);
    return true;
}

/* ---- lib/nfc platform ---- */

static const Pn532* platform_acquire(void) {
    return furi_hal_nfc_start() ? &pn532 : NULL;
}

static void platform_release(void) {
    furi_hal_nfc_stop();
}

static NfcPlatformThread*
    platform_thread_start(const char* name, uint32_t stack_size, int32_t (*body)(void*), void* context) {
    FuriThread* thread = furi_thread_alloc_ex(name, stack_size, body, context);
    furi_thread_start(thread);
    return (NfcPlatformThread*)thread;
}

static void platform_thread_join(NfcPlatformThread* thread) {
    furi_thread_join((FuriThread*)thread);
    furi_thread_free((FuriThread*)thread);
}

static const NfcPlatform platform = {
    .acquire = platform_acquire,
    .release = platform_release,
    .thread_start = platform_thread_start,
    .thread_join = platform_thread_join,
    .delay_ms = furi_delay_ms,
    .get_tick_ms = furi_get_tick,
};

/* ---- Flipper-compatible ---- */

FuriHalNfcError furi_hal_nfc_init(void) {
    if(!nfc_mutex) {
        nfc_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
        sim = pn532_sim_alloc();
        pn532.bus = sim;
        nfc_platform_set(&platform);
    }
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_is_hal_ready(void) {
    if(nfc_powered) return FuriHalNfcErrorNone;
    if(!furi_hal_nfc_start()) return FuriHalNfcErrorCommunication;
    furi_hal_nfc_stop();
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_acquire(void) {
    if(!nfc_reserve()) return FuriHalNfcErrorBusy;
    if(!nfc_power_up()) {
        nfc_unreserve();
        return FuriHalNfcErrorCommunication;
    }
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_release(void) {
    furi_hal_nfc_stop();
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_low_power_mode_start(void) {
    if(!nfc_powered) return FuriHalNfcErrorNone;
    return pn532_rf_field(&pn532, false) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_low_power_mode_stop(void) {
    return nfc_power_up() ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_set_mode(FuriHalNfcMode mode, FuriHalNfcTech tech) {
    if(mode >= FuriHalNfcModeNum || tech == FuriHalNfcTechIso15693 || tech >= FuriHalNfcTechNum) {
        return FuriHalNfcErrorCommunication;
    }
    return nfc_powered ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_reset_mode(void) {
    if(!nfc_powered) return FuriHalNfcErrorNone;
    pn532_in_release(&pn532, 0);
    return pn532_rf_field(&pn532, false) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_field_detect_start(void) {
    if(!nfc_powered) return FuriHalNfcErrorCommunication;
    return pn532_rf_field(&pn532, false) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_field_detect_stop(void) {
    return FuriHalNfcErrorNone;
}

bool furi_hal_nfc_field_is_present(void) {
    uint8_t status = 0;
    return nfc_powered && pn532_read_register(&pn532, PN532_REG_CIU_STATUS1, &status) &&
           (status & PN532_CIU_RF_ON);
}

FuriHalNfcError furi_hal_nfc_poller_field_on(void) {
    if(!nfc_powered) return FuriHalNfcErrorCommunication;
    return pn532_rf_field(&pn532, true) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

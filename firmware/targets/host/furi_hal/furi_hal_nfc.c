#include <string.h>

#include <furi.h>
#include <furi_hal_nfc.h>

/* A pretend PN532. A card "arrives" one second after polling starts. */

#define SIM_CARD_DELAY_MS 1000

static bool started;
static uint32_t started_at;

bool furi_hal_nfc_start(void) {
    started = true;
    started_at = furi_get_tick();
    return true;
}

void furi_hal_nfc_stop(void) {
    started = false;
}

bool furi_hal_nfc_get_version(uint8_t* ic, uint8_t* major, uint8_t* minor) {
    if(!started) {
        return false;
    }
    *ic = 0x32;
    *major = 1;
    *minor = 6;
    return true;
}

bool furi_hal_nfc_poll_a(FuriHalNfcTargetA* target, uint32_t timeout_ms) {
    static const uint8_t uid[] = {0x04, 0xA2, 0x5B, 0x1C, 0x7F, 0x61, 0x80};
    if(!started) {
        return false;
    }
    if(furi_get_tick() - started_at < SIM_CARD_DELAY_MS) {
        furi_delay_ms(timeout_ms < 50 ? timeout_ms : 50);
        return false;
    }
    memset(target, 0, sizeof(*target));
    target->atqa[0] = 0x00;
    target->atqa[1] = 0x44;
    target->sak = 0x00;
    memcpy(target->uid, uid, sizeof(uid));
    target->uid_length = sizeof(uid);
    return true;
}

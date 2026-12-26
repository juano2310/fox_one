#include "nfc_scanner.h"
#include "nfc_i.h"

#include <furi.h>
#include <stdlib.h>
#include <string.h>

struct NfcScanner {
    Nfc* nfc;
    NfcScannerCallback callback;
    void* context;
    NfcProtocol protocols[NfcProtocolNum];
    size_t protocol_num;
    bool detected;
};

static void nfc_scanner_add(NfcScanner* instance, NfcProtocol protocol) {
    instance->protocols[instance->protocol_num++] = protocol;
}

/* Decide the protocols from one activation: always the base, plus the MIFARE
 * family from SAK, plus ISO 14443-4 when the SAK says so. */
static void nfc_scanner_classify_a(NfcScanner* instance, const Pn532TargetA* target) {
    instance->protocol_num = 0;
    nfc_scanner_add(instance, NfcProtocolIso14443_3a);
    const uint8_t sak = target->sak;
    const bool iso4 = (sak & 0x20) != 0;
    if(sak == 0x00 && target->atqa[1] == 0x44) {
        nfc_scanner_add(instance, NfcProtocolMfUltralight);
    } else if(sak == 0x08 || sak == 0x09 || sak == 0x18 || sak == 0x88) {
        nfc_scanner_add(instance, NfcProtocolMfClassic);
    }
    if(iso4) {
        nfc_scanner_add(instance, NfcProtocolIso14443_4a);
    }
}

static NfcCommand nfc_scanner_callback(NfcEvent event, void* context) {
    NfcScanner* instance = context;
    if(event.type != NfcEventTypePollerReady || instance->detected) {
        return NfcCommandContinue;
    }
    const Pn532* pn532 = nfc_get_pn532(instance->nfc);

    Pn532TargetA target_a;
    Pn532TargetB target_b;
    Pn532TargetF target_f;
    if(pn532_read_passive_target_a(pn532, &target_a, 60)) {
        nfc_set_target_a(instance->nfc, &target_a);
        nfc_scanner_classify_a(instance, &target_a);
    } else if(pn532_read_passive_target_b(pn532, 0x00, &target_b, 60)) {
        nfc_set_target_b(instance->nfc, &target_b);
        instance->protocol_num = 0;
        nfc_scanner_add(instance, NfcProtocolIso14443_3b);
        if(target_b.atqb[10] & 0x01) nfc_scanner_add(instance, NfcProtocolIso14443_4b);
    } else if(pn532_read_passive_target_f(pn532, false, 0xFFFF, &target_f, 60)) {
        nfc_set_target_f(instance->nfc, &target_f);
        instance->protocol_num = 0;
        nfc_scanner_add(instance, NfcProtocolFelica);
    } else {
        return NfcCommandContinue;
    }

    instance->detected = true;
    NfcScannerEvent scanner_event = {
        .type = NfcScannerEventTypeDetected,
        .data = {.protocol_num = instance->protocol_num, .protocols = instance->protocols},
    };
    instance->callback(scanner_event, instance->context);
    pn532_in_release(pn532, 0);
    return NfcCommandStop;
}

NfcScanner* nfc_scanner_alloc(Nfc* nfc) {
    NfcScanner* instance = calloc(1, sizeof(NfcScanner));
    instance->nfc = nfc;
    return instance;
}

void nfc_scanner_free(NfcScanner* instance) {
    free(instance);
}

void nfc_scanner_start(NfcScanner* instance, NfcScannerCallback callback, void* context) {
    instance->callback = callback;
    instance->context = context;
    instance->detected = false;
    instance->protocol_num = 0;
    nfc_config(instance->nfc, NfcModePoller, NfcTechIso14443a);
    nfc_start(instance->nfc, nfc_scanner_callback, instance);
}

void nfc_scanner_stop(NfcScanner* instance) {
    nfc_stop(instance->nfc);
}

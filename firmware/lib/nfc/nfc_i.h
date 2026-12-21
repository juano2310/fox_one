#pragma once

#include "nfc.h"
#include <drivers/pn532.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Internal to lib/nfc: the protocol pollers reach the PN532 and the active
 * target through here. Not part of the Flipper API. */

/** The PN532 the instance holds (NULL before nfc_start). */
const Pn532* nfc_get_pn532(Nfc* instance);

/** The logical target number (Tg) of the card the PN532 has selected. */
uint8_t nfc_get_tg(const Nfc* instance);

/** Remember the selected type A target (after InListPassiveTarget). */
void nfc_set_target_a(Nfc* instance, const Pn532TargetA* target);
const Pn532TargetA* nfc_get_target_a(const Nfc* instance);
void nfc_set_target_b(Nfc* instance, const Pn532TargetB* target);
const Pn532TargetB* nfc_get_target_b(const Nfc* instance);
void nfc_set_target_f(Nfc* instance, const Pn532TargetF* target);
const Pn532TargetF* nfc_get_target_f(const Nfc* instance);

NfcMode nfc_get_mode(const Nfc* instance);
NfcTech nfc_get_tech(const Nfc* instance);

/** The frame wait time (carrier cycles) as a PN532 timeout code. */
uint8_t nfc_fwt_to_timeout(uint32_t fwt);

/** Map a PN532 error code to an NfcError. */
NfcError nfc_error_from_pn532(uint8_t pn532_error);

#ifdef __cplusplus
}
#endif

#pragma once

#include <nfc/protocols/nfc_generic_event.h>
#include <nfc/protocols/nfc_device_base.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Card emulation. The PN532's TgInitAsTarget can emulate an ISO 14443-4 (A)
 * card, so nfc_listener_alloc returns an instance for NfcProtocolIso14443_4a
 * and NfcProtocolIso14443_3a; for anything else it returns NULL, because the
 * PN532 cannot emulate it (MIFARE Classic/Ultralight low-level, ISO 15693).
 * The emulated UID's first byte is forced to 0x08 by the chip (see
 * docs/hardware/nfc.md).
 */
typedef struct NfcListener NfcListener;

NfcListener* nfc_listener_alloc(Nfc* nfc, NfcProtocol protocol, const NfcDeviceData* data);
void nfc_listener_free(NfcListener* instance);
void nfc_listener_start(NfcListener* instance, NfcGenericCallback callback, void* context);
void nfc_listener_stop(NfcListener* instance);
NfcProtocol nfc_listener_get_protocol(const NfcListener* instance);
const NfcDeviceData* nfc_listener_get_data(const NfcListener* instance, NfcProtocol protocol);

#ifdef __cplusplus
}
#endif

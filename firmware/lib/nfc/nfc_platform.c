#include "nfc_platform.h"

static const NfcPlatform* nfc_platform;

void nfc_platform_set(const NfcPlatform* platform) {
    nfc_platform = platform;
}

const NfcPlatform* nfc_platform_get(void) {
    return nfc_platform;
}

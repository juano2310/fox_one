#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * NXP PN532 over I2C: just enough to identify the chip and read the UID of
 * an ISO 14443-A card. The driver does not own the bus; the HAL supplies the
 * read, write and delay functions.
 */
typedef struct {
    bool (*write)(void* bus, const uint8_t* data, size_t length);
    bool (*read)(void* bus, uint8_t* data, size_t length);
    void (*delay_ms)(uint32_t milliseconds);
    void* bus;
} Pn532;

typedef struct {
    uint8_t ic; /* 0x32 for a PN532 */
    uint8_t version;
    uint8_t revision;
    uint8_t support;
} Pn532Version;

#define PN532_UID_MAX 10

typedef struct {
    uint8_t atqa[2];
    uint8_t sak;
    uint8_t uid[PN532_UID_MAX];
    uint8_t uid_length;
} Pn532TargetA;

bool pn532_get_firmware_version(const Pn532* nfc, Pn532Version* version);

/** Normal mode, no SAM. Needed once after power-up before any RF command. */
bool pn532_sam_configuration(const Pn532* nfc);

/**
 * Look for one ISO 14443-A card for up to `timeout_ms`. Returns false when
 * none answered; the pending command is cancelled in that case.
 */
bool pn532_read_passive_target_a(const Pn532* nfc, Pn532TargetA* target, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

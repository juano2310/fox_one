#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A simulated PN532 on the I2C byte level, with one card at a time in its
 * field, for the PC build (targets/host) and the unit tests: plug
 * pn532_sim_write and pn532_sim_read into a Pn532 and the real driver, HAL
 * and NFC library run against it.
 *
 * It answers the commands the driver sends (frames, ACKs and the I2C status
 * byte included) and models the cards closely enough for the library: an
 * NTAG215 (READ, FAST_READ, WRITE, GET_VERSION, READ_SIG, PWD_AUTH, READ_CNT),
 * a MIFARE Classic 1K (authentication with the sector's key A or B checked by
 * the "PN532", READ, WRITE; Crypto1 itself is not simulated, so raw encrypted
 * frames get no answer), ISO 14443-4 A and B cards with a small APDU applet,
 * and a FeliCa card (polling only). CRC and parity follow the CIU registers.
 *
 * In target mode a scripted reader sends APDUs (or raw frames) and records
 * the answers. Host only: not built into the board firmware.
 */

typedef enum {
    Pn532SimCardNone,
    Pn532SimCardNtag215,
    Pn532SimCardClassic1k,
    Pn532SimCardIso14443_4a,
    Pn532SimCardIso14443_4b,
    Pn532SimCardFelica,
} Pn532SimCardType;

#define PN532_SIM_MEMORY_MAX 1024
#define PN532_SIM_NTAG215_PAGES 135

typedef struct {
    Pn532SimCardType type;
    uint8_t uid[10];
    uint8_t uid_length;
    uint8_t atqa[2]; /* MSB first, as InListPassiveTarget returns it */
    uint8_t sak;
    uint8_t ats[20]; /* from TL; ISO 14443-4 A only */
    uint8_t ats_length;
    uint8_t atqb[12]; /* ISO 14443-B */
    uint8_t idm[8]; /* FeliCa */
    uint8_t pmm[8];
    uint8_t version[8]; /* NTAG GET_VERSION */
    uint8_t signature[32]; /* NTAG READ_SIG */
    uint32_t counter; /* NTAG NFC counter */
    uint8_t memory[PN532_SIM_MEMORY_MAX]; /* pages or blocks */
    uint16_t memory_size;
} Pn532SimCard;

/** Defaults below: an NTAG215 with an empty NDEF area and no password (FF FF FF FF). */
void pn532_sim_card_ntag215(Pn532SimCard* card, const uint8_t uid[7]);
/** A Classic 1K, all sectors with key A = key B = FF FF FF FF FF FF and transport access bits. */
void pn532_sim_card_classic_1k(Pn532SimCard* card, const uint8_t uid[4]);
/** ISO 14443-4 A (SAK 20): SELECT of the AID F0 01 02 03 04 05 06 answers 90 00. */
void pn532_sim_card_iso14443_4a(Pn532SimCard* card, const uint8_t uid[7]);
void pn532_sim_card_iso14443_4b(Pn532SimCard* card, const uint8_t pupi[4]);
void pn532_sim_card_felica(Pn532SimCard* card, const uint8_t idm[8]);

typedef struct Pn532Sim Pn532Sim;

Pn532Sim* pn532_sim_alloc(void);
void pn532_sim_free(Pn532Sim* sim);

/** Put a copy of `card` in the field (NULL empties it). */
void pn532_sim_set_card(Pn532Sim* sim, const Pn532SimCard* card);
/** Copy of the card in the field, with what was written to it. False if none. */
bool pn532_sim_get_card(Pn532Sim* sim, Pn532SimCard* card);

/** Is the simulated antenna field on (RFConfiguration)? */
bool pn532_sim_field_is_on(Pn532Sim* sim);

/**
 * Target mode: a reader that activates the PN532 and sends these frames one
 * by one (APDUs in PICC mode, raw frames otherwise), then leaves. With no
 * script, TgInitAsTarget waits forever (until the driver aborts it).
 */
void pn532_sim_set_reader(Pn532Sim* sim, const uint8_t* const* frames, const size_t* lengths, size_t count);
/** What the emulated card answered to frame `index`; 0 if nothing yet. */
size_t pn532_sim_get_reader_answer(Pn532Sim* sim, size_t index, uint8_t* answer, size_t capacity);
/** The TgInitAsTarget command last received (mode, MIFARE params...), for checks. */
size_t pn532_sim_get_target_command(Pn532Sim* sim, uint8_t* command, size_t capacity);

/* Bus functions for Pn532.write / Pn532.read (`bus` is the Pn532Sim). */
bool pn532_sim_write(void* bus, const uint8_t* data, size_t length);
bool pn532_sim_read(void* bus, uint8_t* data, size_t length);

#ifdef __cplusplus
}
#endif

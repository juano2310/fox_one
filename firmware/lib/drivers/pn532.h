#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * NXP PN532 NFC controller over I2C (user manual UM0701-02).
 *
 * The driver does not own the bus; the HAL supplies the read, write and delay
 * functions. On I2C every read starts with a status byte whose bit 0 says a
 * frame is ready; `read` returns that byte followed by the frame.
 *
 * The PN532 runs the RF protocols itself: InListPassiveTarget does the
 * anticollision (and RATS or ATTRIB for ISO 14443-4 cards), InDataExchange
 * runs the ISO-DEP block protocol and MIFARE Classic Crypto1, and
 * InCommunicateThru sends a raw frame with CRC and parity as the CIU
 * registers say (pn532_set_crc, pn532_set_parity, pn532_set_tx_last_bits).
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

/* ---- frames ---- */

#define PN532_HOST_TO_PN532 0xD4
#define PN532_PN532_TO_HOST 0xD5

/** Largest command or response payload (TFI excluded): command code + 263 bytes. */
#define PN532_PAYLOAD_MAX 264
/** Largest frame: extended header, TFI, payload, checksum and postamble. */
#define PN532_FRAME_MAX (8 + 1 + PN532_PAYLOAD_MAX + 2)
/** Data that fits in one InDataExchange or InCommunicateThru (UM0701 7.3.8). */
#define PN532_DATA_MAX 262

#define PN532_CMD_DIAGNOSE 0x00
#define PN532_CMD_GET_FIRMWARE_VERSION 0x02
#define PN532_CMD_GET_GENERAL_STATUS 0x04
#define PN532_CMD_READ_REGISTER 0x06
#define PN532_CMD_WRITE_REGISTER 0x08
#define PN532_CMD_SAM_CONFIGURATION 0x14
#define PN532_CMD_POWER_DOWN 0x16
#define PN532_CMD_RF_CONFIGURATION 0x32
#define PN532_CMD_IN_DATA_EXCHANGE 0x40
#define PN532_CMD_IN_COMMUNICATE_THRU 0x42
#define PN532_CMD_IN_DESELECT 0x44
#define PN532_CMD_IN_LIST_PASSIVE_TARGET 0x4A
#define PN532_CMD_IN_SELECT 0x54
#define PN532_CMD_IN_RELEASE 0x52
#define PN532_CMD_TG_INIT_AS_TARGET 0x8C
#define PN532_CMD_TG_GET_DATA 0x86
#define PN532_CMD_TG_SET_DATA 0x8E
#define PN532_CMD_TG_GET_INITIATOR_COMMAND 0x88
#define PN532_CMD_TG_RESPONSE_TO_INITIATOR 0x90
#define PN532_CMD_TG_GET_TARGET_STATUS 0x8A

/**
 * Builds the information frame for `payload` (command code and parameters):
 * a normal frame up to 254 bytes, an extended one above. Returns its length,
 * 0 if it does not fit in `capacity`.
 */
size_t pn532_frame_build(const uint8_t* payload, size_t length, uint8_t* frame, size_t capacity);

typedef enum {
    Pn532FrameInvalid, /* bad start code, length or checksum, or too short */
    Pn532FrameAck,
    Pn532FrameNack,
    Pn532FrameError, /* the "syntax error" frame: 00 00 FF 01 FF 7F 81 00 */
    Pn532FrameData,
} Pn532FrameType;

/**
 * Parses a frame from the PN532 (no I2C status byte). For a data frame,
 * `*payload` points at the response code, after the TFI, and `*payload_length`
 * counts it. Leading zero bytes before the start code are skipped.
 */
Pn532FrameType
    pn532_frame_parse(const uint8_t* frame, size_t length, const uint8_t** payload, size_t* payload_length);

extern const uint8_t pn532_ack_frame[6];
extern const uint8_t pn532_nack_frame[6];

/* ---- commands ---- */

/**
 * Sends a command and reads its response. `command` starts with the command
 * code; `response` receives what follows the response code, `capacity` bytes
 * at most (this also sets how much is read off the bus). False if the chip
 * did not acknowledge, did not answer in `timeout_ms` (the command is then
 * cancelled), or answered with something else.
 */
bool pn532_call(
    const Pn532* nfc,
    const uint8_t* command,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint32_t timeout_ms);

bool pn532_get_firmware_version(const Pn532* nfc, Pn532Version* version);

/** Normal mode, no SAM. Needed once after power-up before any RF command. */
bool pn532_sam_configuration(const Pn532* nfc);

/** RFConfiguration item 1: switch the antenna field on or off. */
bool pn532_rf_field(const Pn532* nfc, bool on);

/**
 * RFConfiguration item 2: timeouts, each coded as in UM0701 table 7 (0 = none,
 * n = 100 us * 2^(n-1), 0x0B = 102.4 ms, 0x10 = 3.28 s). `retry_timeout`
 * bounds InCommunicateThru and InDataExchange.
 */
bool pn532_rf_timeouts(const Pn532* nfc, uint8_t atr_res_timeout, uint8_t retry_timeout);

/** RFConfiguration item 5: retries; 0xFF = forever, 0 = once. */
bool pn532_rf_retries(const Pn532* nfc, uint8_t atr, uint8_t psl, uint8_t passive_activation);

/** The UM0701 timeout code (see pn532_rf_timeouts) that covers `microseconds`. */
uint8_t pn532_timeout_code(uint32_t microseconds);

bool pn532_read_register(const Pn532* nfc, uint16_t address, uint8_t* value);
bool pn532_write_register(const Pn532* nfc, uint16_t address, uint8_t value);
/** Read-modify-write of the bits in `mask`. */
bool pn532_update_register(const Pn532* nfc, uint16_t address, uint8_t mask, uint8_t value);

/* CIU registers (UM0701 8.6) used for raw frames. */
#define PN532_REG_CIU_TX_MODE 0x6302
#define PN532_REG_CIU_RX_MODE 0x6303
#define PN532_REG_CIU_MANUAL_RCV 0x630D
#define PN532_REG_CIU_STATUS1 0x6337
#define PN532_REG_CIU_CONTROL 0x633C
#define PN532_REG_CIU_BIT_FRAMING 0x633D
#define PN532_CIU_CRC_ENABLE 0x80 /* TxMode and RxMode */
#define PN532_CIU_PARITY_DISABLE 0x10 /* ManualRCV */
#define PN532_CIU_LAST_BITS 0x07 /* BitFraming TxLastBits, Control RxLastBits */
#define PN532_CIU_RF_ON 0x04 /* Status1: an external field is present */

/** Hardware CRC on transmit and receive (InCommunicateThru). */
bool pn532_set_crc(const Pn532* nfc, bool enabled);
/** Hardware parity; with it off, frames carry their parity bits in line (pn532_wrap_parity). */
bool pn532_set_parity(const Pn532* nfc, bool enabled);
/** Bits of the last byte sent by the next InCommunicateThru (0 = 8). */
bool pn532_set_tx_last_bits(const Pn532* nfc, uint8_t bits);
/** Bits received in the last byte of the last frame (0 = 8). */
bool pn532_get_rx_last_bits(const Pn532* nfc, uint8_t* bits);

/* ---- initiator ---- */

#define PN532_UID_MAX 10
#define PN532_ATS_MAX 64

typedef enum {
    Pn532Modulation106A = 0x00,
    Pn532Modulation212F = 0x01,
    Pn532Modulation424F = 0x02,
    Pn532Modulation106B = 0x03,
    Pn532Modulation106Jewel = 0x04,
} Pn532Modulation;

typedef struct {
    uint8_t tg; /* logical number for InDataExchange, 1 */
    uint8_t atqa[2]; /* SENS_RES as the PN532 gives it, MSB first: 00 44 for an NTAG */
    uint8_t sak;
    uint8_t uid[PN532_UID_MAX];
    uint8_t uid_length;
    uint8_t ats[PN532_ATS_MAX]; /* from TL on; empty if the card is not ISO 14443-4 */
    uint8_t ats_length;
} Pn532TargetA;

#define PN532_ATQB_SIZE 12
#define PN532_ATTRIB_RES_MAX 32

typedef struct {
    uint8_t tg;
    uint8_t atqb[PN532_ATQB_SIZE]; /* 0x50, PUPI (4), application data (4), protocol info (3) */
    uint8_t attrib_res[PN532_ATTRIB_RES_MAX];
    uint8_t attrib_res_length;
} Pn532TargetB;

typedef struct {
    uint8_t tg;
    uint8_t response_code; /* 0x01 */
    uint8_t idm[8];
    uint8_t pmm[8];
    uint8_t system_code[2];
    bool has_system_code;
} Pn532TargetF;

/** Parses InListPassiveTarget's response (after the response code) for one type A target. */
bool pn532_parse_target_a(const uint8_t* data, size_t length, Pn532TargetA* target);
bool pn532_parse_target_b(const uint8_t* data, size_t length, Pn532TargetB* target);
bool pn532_parse_target_f(const uint8_t* data, size_t length, Pn532TargetF* target);

/**
 * Look for one ISO 14443-A card for up to `timeout_ms`. Returns false when
 * none answered; the pending command is cancelled in that case. An ISO
 * 14443-4 card is also sent RATS, and its ATS is in `target->ats`.
 */
bool pn532_read_passive_target_a(const Pn532* nfc, Pn532TargetA* target, uint32_t timeout_ms);
/** ISO 14443-B at 106 kbps; the PN532 also sends ATTRIB. `afi` 0 = all families. */
bool pn532_read_passive_target_b(const Pn532* nfc, uint8_t afi, Pn532TargetB* target, uint32_t timeout_ms);
/** FeliCa at 212 or 424 kbps, polling for `system_code` (0xFFFF = any) and asking for it back. */
bool pn532_read_passive_target_f(
    const Pn532* nfc,
    bool baud_424,
    uint16_t system_code,
    Pn532TargetF* target,
    uint32_t timeout_ms);

/** Status byte of InDataExchange, InCommunicateThru, TgGetData... (UM0701 7.1). */
#define PN532_STATUS_ERROR_MASK 0x3F
#define PN532_STATUS_MORE_INFORMATION 0x40
#define PN532_STATUS_NAD 0x80
#define PN532_ERROR_NONE 0x00
#define PN532_ERROR_TIMEOUT 0x01
#define PN532_ERROR_CRC 0x02
#define PN532_ERROR_PARITY 0x03
#define PN532_ERROR_BIT_COUNT 0x04
#define PN532_ERROR_FRAMING 0x05
#define PN532_ERROR_COLLISION 0x06
#define PN532_ERROR_BUFFER_SIZE 0x07
#define PN532_ERROR_RF_BUFFER_OVERFLOW 0x09
#define PN532_ERROR_RF_FIELD 0x0A
#define PN532_ERROR_RF_PROTOCOL 0x0B
#define PN532_ERROR_INVALID_PARAMETER 0x10
#define PN532_ERROR_DEP_COMMAND 0x12
#define PN532_ERROR_DEP_FORMAT 0x13
#define PN532_ERROR_MIFARE_AUTH 0x14
#define PN532_ERROR_WRONG_CONTEXT 0x27
#define PN532_ERROR_RELEASED 0x29
#define PN532_ERROR_CARD_SWAPPED 0x2A
#define PN532_ERROR_CARD_GONE 0x2B
/** No status from the chip: the command itself failed on the bus. */
#define PN532_ERROR_LINK 0xFF

/**
 * InDataExchange with target `tg`: an APDU for an ISO 14443-4 card, a MIFARE
 * command for a Classic or Ultralight. Returns the status byte's error code
 * (PN532_ERROR_NONE on success) and in `*more` the MI bit (more data to come:
 * call again with no data). `more` may be NULL.
 */
uint8_t pn532_in_data_exchange(
    const Pn532* nfc,
    uint8_t tg,
    const uint8_t* data,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    bool* more,
    uint32_t timeout_ms);

/** InCommunicateThru: one raw frame out, one back. Returns the error code as above. */
uint8_t pn532_in_communicate_thru(
    const Pn532* nfc,
    const uint8_t* data,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint32_t timeout_ms);

/** InRelease / InDeselect target `tg` (0 = all). */
bool pn532_in_release(const Pn532* nfc, uint8_t tg);
bool pn532_in_deselect(const Pn532* nfc, uint8_t tg);
/** InSelect: select a released target again. */
bool pn532_in_select(const Pn532* nfc, uint8_t tg);

/* ---- MIFARE through InDataExchange ---- */

#define PN532_MIFARE_AUTH_A 0x60
#define PN532_MIFARE_AUTH_B 0x61
#define PN532_MIFARE_READ 0x30
#define PN532_MIFARE_WRITE 0xA0
#define PN532_MIFARE_WRITE_ULTRALIGHT 0xA2
#define PN532_MIFARE_DECREMENT 0xC0
#define PN532_MIFARE_INCREMENT 0xC1
#define PN532_MIFARE_RESTORE 0xC2
#define PN532_MIFARE_TRANSFER 0xB0

/**
 * Crypto1 authentication run by the PN532. `uid` is the 4 bytes the card
 * authenticates with (the last 4 of a 7-byte UID). Returns the error code;
 * PN532_ERROR_MIFARE_AUTH for a wrong key (the card must then be selected again).
 */
uint8_t pn532_mifare_auth(
    const Pn532* nfc,
    uint8_t tg,
    uint8_t block,
    bool key_b,
    const uint8_t key[6],
    const uint8_t uid[4]);
/** READ: 16 bytes (a Classic block, or four Ultralight pages). */
uint8_t pn532_mifare_read(const Pn532* nfc, uint8_t tg, uint8_t block, uint8_t data[16]);
/** Classic WRITE of one 16-byte block. */
uint8_t pn532_mifare_write(const Pn532* nfc, uint8_t tg, uint8_t block, const uint8_t data[16]);
/** Ultralight WRITE of one 4-byte page. */
uint8_t pn532_mifare_write_page(const Pn532* nfc, uint8_t tg, uint8_t page, const uint8_t data[4]);
/** INCREMENT, DECREMENT or RESTORE (`command`) by `value`, into the transfer buffer. */
uint8_t pn532_mifare_value(const Pn532* nfc, uint8_t tg, uint8_t command, uint8_t block, int32_t value);
uint8_t pn532_mifare_transfer(const Pn532* nfc, uint8_t tg, uint8_t block);

/* ---- parity in line (pn532_set_parity(false)) ---- */

/**
 * Packs `length` bytes with their parity bits (`parity[i]` for byte i) into a
 * bit stream as it goes on the air: 9 bits per byte, LSB first. Returns the
 * number of bits written to `out` (whose last byte may be partial).
 */
size_t pn532_wrap_parity(const uint8_t* data, const uint8_t* parity, size_t length, uint8_t* out);
/** The reverse: `bits` bits from `in`; returns the number of whole bytes. */
size_t pn532_unwrap_parity(const uint8_t* in, size_t bits, uint8_t* data, uint8_t* parity);

/* ---- target (card emulation) ---- */

#define PN532_TARGET_MODE_PASSIVE_ONLY 0x01
#define PN532_TARGET_MODE_DEP_ONLY 0x02
#define PN532_TARGET_MODE_PICC_ONLY 0x04

typedef struct {
    uint8_t mode; /* PN532_TARGET_MODE_* */
    uint8_t sens_res[2]; /* ATQA, as on the air */
    uint8_t nfcid1t[3]; /* the UID is 08 nfcid1t[0..2]: the PN532 forces the first byte */
    uint8_t sel_res; /* SAK; with PICC_ONLY the PN532 sets bit 5 (ISO 14443-4) itself */
    uint8_t felica[18]; /* NFCID2t (8), PAD (8), system code (2); zeros if unused */
    uint8_t nfcid3t[10];
    uint8_t historical_bytes[16]; /* in the ATS (PICC mode) */
    uint8_t historical_bytes_length;
} Pn532TargetConfig;

/** TgInitAsTarget's command bytes for `config`. Returns the length. */
size_t pn532_target_command(const Pn532TargetConfig* config, uint8_t* command, size_t capacity);

/**
 * TgInitAsTarget: wait up to `timeout_ms` for a reader to activate us. On
 * success `*mode` is the activated mode byte and `initiator` holds the first
 * command the reader sent (RATS is answered by the PN532 in PICC mode).
 */
bool pn532_tg_init_as_target(
    const Pn532* nfc,
    const Pn532TargetConfig* config,
    uint8_t* mode,
    uint8_t* initiator,
    size_t capacity,
    size_t* length,
    uint32_t timeout_ms);
/** TgGetData (ISO-DEP: an APDU from the reader). Returns the error code. */
uint8_t pn532_tg_get_data(
    const Pn532* nfc,
    uint8_t* data,
    size_t capacity,
    size_t* length,
    uint32_t timeout_ms);
/** TgSetData (ISO-DEP: our answer). Returns the error code. */
uint8_t pn532_tg_set_data(const Pn532* nfc, const uint8_t* data, size_t length);
/** TgGetInitiatorCommand / TgResponseToInitiator: raw frames after activation, no ISO-DEP. */
uint8_t pn532_tg_get_initiator_command(
    const Pn532* nfc,
    uint8_t* data,
    size_t capacity,
    size_t* length,
    uint32_t timeout_ms);
uint8_t pn532_tg_response_to_initiator(const Pn532* nfc, const uint8_t* data, size_t length);

#ifdef __cplusplus
}
#endif

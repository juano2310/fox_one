#include "pn532.h"

#include <string.h>

#define PN532_HOST_TO_PN532 0xD4
#define PN532_PN532_TO_HOST 0xD5

#define PN532_CMD_GET_FIRMWARE_VERSION 0x02
#define PN532_CMD_SAM_CONFIGURATION 0x14
#define PN532_CMD_IN_LIST_PASSIVE_TARGET 0x4A

#define PN532_POLL_MS 5
#define PN532_ACK_TIMEOUT_MS 100
#define PN532_MAX_DATA 40

static const uint8_t pn532_ack[6] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};

static bool pn532_write_command(const Pn532* nfc, const uint8_t* command, size_t length) {
    uint8_t frame[8 + PN532_MAX_DATA];
    if(length == 0 || length > PN532_MAX_DATA) {
        return false;
    }
    size_t n = 0;
    const uint8_t frame_length = (uint8_t)(length + 1); /* TFI + data */
    frame[n++] = 0x00; /* preamble */
    frame[n++] = 0x00; /* start code */
    frame[n++] = 0xFF;
    frame[n++] = frame_length;
    frame[n++] = (uint8_t)(0x100 - frame_length);
    frame[n++] = PN532_HOST_TO_PN532;
    uint8_t sum = PN532_HOST_TO_PN532;
    for(size_t i = 0; i < length; i++) {
        frame[n++] = command[i];
        sum = (uint8_t)(sum + command[i]);
    }
    frame[n++] = (uint8_t)(0x100 - sum);
    frame[n++] = 0x00; /* postamble */
    return nfc->write(nfc->bus, frame, n);
}

/* On I2C every read starts with a status byte; bit 0 set means a frame is ready. */
static bool pn532_wait_ready(const Pn532* nfc, uint32_t timeout_ms) {
    uint32_t waited = 0;
    for(;;) {
        uint8_t status = 0;
        if(nfc->read(nfc->bus, &status, 1) && (status & 0x01)) {
            return true;
        }
        if(waited >= timeout_ms) {
            return false;
        }
        nfc->delay_ms(PN532_POLL_MS);
        waited += PN532_POLL_MS;
    }
}

static bool pn532_read_ack(const Pn532* nfc) {
    uint8_t buffer[1 + sizeof(pn532_ack)];
    if(!pn532_wait_ready(nfc, PN532_ACK_TIMEOUT_MS)) {
        return false;
    }
    if(!nfc->read(nfc->bus, buffer, sizeof(buffer))) {
        return false;
    }
    return memcmp(buffer + 1, pn532_ack, sizeof(pn532_ack)) == 0;
}

/* Reads a response frame and copies its data (after TFI and the response code) to `data`. */
static bool pn532_read_response(const Pn532* nfc, uint8_t command, uint8_t* data, size_t capacity, size_t* length) {
    /* status byte, then 00 00 FF LEN LCS TFI CODE data... DCS 00 */
    uint8_t buffer[1 + 9 + PN532_MAX_DATA];
    const size_t to_read = 1 + 9 + (capacity < PN532_MAX_DATA ? capacity : PN532_MAX_DATA);
    if(!nfc->read(nfc->bus, buffer, to_read)) {
        return false;
    }
    const uint8_t* f = buffer + 1; /* skip the status byte */
    if(f[0] != 0x00 || f[1] != 0x00 || f[2] != 0xFF) {
        return false;
    }
    const uint8_t frame_length = f[3];
    if((uint8_t)(frame_length + f[4]) != 0 || frame_length < 2) {
        return false;
    }
    if((size_t)frame_length + 7 > to_read - 1) {
        return false; /* longer than what was read */
    }
    uint8_t sum = 0;
    for(size_t i = 0; i < (size_t)frame_length + 1; i++) {
        sum = (uint8_t)(sum + f[5 + i]); /* TFI, data and the checksum add up to zero */
    }
    if(sum != 0) {
        return false;
    }
    if(f[5] != PN532_PN532_TO_HOST || f[6] != (uint8_t)(command + 1)) {
        return false;
    }
    const size_t data_length = (size_t)frame_length - 2;
    if(data_length > capacity) {
        return false;
    }
    memcpy(data, f + 7, data_length);
    *length = data_length;
    return true;
}

static bool pn532_transceive(
    const Pn532* nfc,
    const uint8_t* command,
    size_t command_length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint32_t timeout_ms) {
    if(!pn532_write_command(nfc, command, command_length) || !pn532_read_ack(nfc)) {
        return false;
    }
    if(!pn532_wait_ready(nfc, timeout_ms)) {
        /* Nothing came back in time: an ACK from the host aborts the command. */
        nfc->write(nfc->bus, pn532_ack, sizeof(pn532_ack));
        return false;
    }
    return pn532_read_response(nfc, command[0], response, capacity, response_length);
}

bool pn532_get_firmware_version(const Pn532* nfc, Pn532Version* version) {
    const uint8_t command[] = {PN532_CMD_GET_FIRMWARE_VERSION};
    uint8_t response[4];
    size_t length = 0;
    if(!pn532_transceive(nfc, command, sizeof(command), response, sizeof(response), &length, 100) || length != 4) {
        return false;
    }
    version->ic = response[0];
    version->version = response[1];
    version->revision = response[2];
    version->support = response[3];
    return true;
}

bool pn532_sam_configuration(const Pn532* nfc) {
    /* mode 1 = normal, timeout 0x14 (unused in this mode), IRQ pin enabled */
    const uint8_t command[] = {PN532_CMD_SAM_CONFIGURATION, 0x01, 0x14, 0x01};
    uint8_t response[1];
    size_t length = 0;
    return pn532_transceive(nfc, command, sizeof(command), response, sizeof(response), &length, 100);
}

bool pn532_read_passive_target_a(const Pn532* nfc, Pn532TargetA* target, uint32_t timeout_ms) {
    /* one target, 106 kbps type A */
    const uint8_t command[] = {PN532_CMD_IN_LIST_PASSIVE_TARGET, 0x01, 0x00};
    uint8_t response[6 + PN532_UID_MAX + 16];
    size_t length = 0;
    if(!pn532_transceive(nfc, command, sizeof(command), response, sizeof(response), &length, timeout_ms)) {
        return false;
    }
    /* NbTg, Tg, SENS_RES (2), SEL_RES, NFCIDLength, NFCID... */
    if(length < 6 || response[0] != 1) {
        return false;
    }
    const uint8_t uid_length = response[5];
    if(uid_length == 0 || uid_length > PN532_UID_MAX || length < (size_t)6 + uid_length) {
        return false;
    }
    target->atqa[0] = response[2];
    target->atqa[1] = response[3];
    target->sak = response[4];
    target->uid_length = uid_length;
    memcpy(target->uid, response + 6, uid_length);
    return true;
}

#include "pn532.h"

#include <string.h>

#define PN532_POLL_MS 1
#define PN532_ACK_TIMEOUT_MS 30
#define PN532_SHORT_TIMEOUT_MS 100

const uint8_t pn532_ack_frame[6] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};
const uint8_t pn532_nack_frame[6] = {0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00};

/* ---- frames ---- */

size_t pn532_frame_build(const uint8_t* payload, size_t length, uint8_t* frame, size_t capacity) {
    if(length == 0 || length > PN532_PAYLOAD_MAX) {
        return 0;
    }
    const size_t frame_length = length + 1; /* TFI + payload */
    const bool extended = frame_length > 0xFF;
    const size_t total = 3 + (extended ? 5 : 2) + frame_length + 2;
    if(total > capacity) {
        return 0;
    }
    size_t n = 0;
    frame[n++] = 0x00; /* preamble */
    frame[n++] = 0x00; /* start code */
    frame[n++] = 0xFF;
    if(extended) {
        frame[n++] = 0xFF;
        frame[n++] = 0xFF;
        frame[n++] = (uint8_t)(frame_length >> 8);
        frame[n++] = (uint8_t)frame_length;
        frame[n++] = (uint8_t)(0x100 - (uint8_t)((frame_length >> 8) + frame_length));
    } else {
        frame[n++] = (uint8_t)frame_length;
        frame[n++] = (uint8_t)(0x100 - frame_length);
    }
    frame[n++] = PN532_HOST_TO_PN532;
    uint8_t sum = PN532_HOST_TO_PN532;
    for(size_t i = 0; i < length; i++) {
        frame[n++] = payload[i];
        sum = (uint8_t)(sum + payload[i]);
    }
    frame[n++] = (uint8_t)(0x100 - sum);
    frame[n++] = 0x00; /* postamble */
    return n;
}

Pn532FrameType
    pn532_frame_parse(const uint8_t* frame, size_t length, const uint8_t** payload, size_t* payload_length) {
    /* Skip the preamble (any number of zeros) up to the 00 FF start code. */
    size_t i = 0;
    while(i + 1 < length && !(frame[i] == 0x00 && frame[i + 1] == 0xFF)) {
        if(frame[i] != 0x00) {
            return Pn532FrameInvalid;
        }
        i++;
    }
    i += 2;
    if(i + 2 > length) {
        return Pn532FrameInvalid;
    }
    if(frame[i] == 0x00 && frame[i + 1] == 0xFF) {
        return Pn532FrameAck;
    }
    if(frame[i] == 0xFF && frame[i + 1] == 0x00) {
        return Pn532FrameNack;
    }
    size_t frame_length;
    if(frame[i] == 0xFF && frame[i + 1] == 0xFF) {
        if(i + 5 > length) {
            return Pn532FrameInvalid;
        }
        frame_length = ((size_t)frame[i + 2] << 8) | frame[i + 3];
        if((uint8_t)(frame[i + 2] + frame[i + 3] + frame[i + 4]) != 0) {
            return Pn532FrameInvalid;
        }
        i += 5;
    } else {
        frame_length = frame[i];
        if((uint8_t)(frame[i] + frame[i + 1]) != 0) {
            return Pn532FrameInvalid;
        }
        i += 2;
    }
    if(frame_length == 0 || i + frame_length + 1 > length) {
        return Pn532FrameInvalid;
    }
    uint8_t sum = 0;
    for(size_t k = 0; k < frame_length + 1; k++) {
        sum = (uint8_t)(sum + frame[i + k]); /* TFI, data and the checksum add up to zero */
    }
    if(sum != 0) {
        return Pn532FrameInvalid;
    }
    if(frame_length == 1 && frame[i] == 0x7F) {
        return Pn532FrameError;
    }
    if(frame[i] != PN532_PN532_TO_HOST && frame[i] != PN532_HOST_TO_PN532) {
        return Pn532FrameInvalid;
    }
    if(payload) *payload = frame + i + 1;
    if(payload_length) *payload_length = frame_length - 1;
    return Pn532FrameData;
}

/* ---- bus ---- */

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
    uint8_t buffer[1 + sizeof(pn532_ack_frame)];
    if(!pn532_wait_ready(nfc, PN532_ACK_TIMEOUT_MS) || !nfc->read(nfc->bus, buffer, sizeof(buffer))) {
        return false;
    }
    return pn532_frame_parse(buffer + 1, sizeof(buffer) - 1, NULL, NULL) == Pn532FrameAck;
}

bool pn532_call(
    const Pn532* nfc,
    const uint8_t* command,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint32_t timeout_ms) {
    uint8_t frame[PN532_FRAME_MAX + 1];
    const size_t frame_size = pn532_frame_build(command, length, frame, sizeof(frame));
    if(frame_size == 0 || capacity > PN532_PAYLOAD_MAX - 1) {
        return false;
    }
    if(!nfc->write(nfc->bus, frame, frame_size) || !pn532_read_ack(nfc)) {
        return false;
    }
    if(!pn532_wait_ready(nfc, timeout_ms)) {
        /* Nothing came back in time: an ACK from the host aborts the command. */
        nfc->write(nfc->bus, pn532_ack_frame, sizeof(pn532_ack_frame));
        return false;
    }
    /* status, preamble, start code, (extended) length, TFI, code, data, DCS, postamble */
    const size_t payload_max = 1 + capacity;
    const size_t to_read = 1 + 3 + (payload_max + 1 > 0xFF ? 5 : 2) + 1 + payload_max + 2;
    if(!nfc->read(nfc->bus, frame, to_read)) {
        return false;
    }
    const uint8_t* payload;
    size_t payload_length;
    if(pn532_frame_parse(frame + 1, to_read - 1, &payload, &payload_length) != Pn532FrameData) {
        return false;
    }
    if(payload[-1] != PN532_PN532_TO_HOST || payload_length < 1 || payload[0] != (uint8_t)(command[0] + 1)) {
        return false;
    }
    if(payload_length - 1 > capacity) {
        return false;
    }
    if(response && payload_length > 1) {
        memcpy(response, payload + 1, payload_length - 1);
    }
    if(response_length) *response_length = payload_length - 1;
    return true;
}

/* ---- general ---- */

bool pn532_get_firmware_version(const Pn532* nfc, Pn532Version* version) {
    const uint8_t command[] = {PN532_CMD_GET_FIRMWARE_VERSION};
    uint8_t response[4];
    size_t length = 0;
    if(!pn532_call(nfc, command, sizeof(command), response, sizeof(response), &length, PN532_SHORT_TIMEOUT_MS) ||
       length != 4) {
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
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), NULL, 0, &length, PN532_SHORT_TIMEOUT_MS);
}

bool pn532_rf_field(const Pn532* nfc, bool on) {
    const uint8_t command[] = {PN532_CMD_RF_CONFIGURATION, 0x01, on ? 0x01 : 0x00};
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), NULL, 0, &length, PN532_SHORT_TIMEOUT_MS);
}

bool pn532_rf_timeouts(const Pn532* nfc, uint8_t atr_res_timeout, uint8_t retry_timeout) {
    const uint8_t command[] = {PN532_CMD_RF_CONFIGURATION, 0x02, 0x00, atr_res_timeout, retry_timeout};
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), NULL, 0, &length, PN532_SHORT_TIMEOUT_MS);
}

bool pn532_rf_retries(const Pn532* nfc, uint8_t atr, uint8_t psl, uint8_t passive_activation) {
    const uint8_t command[] = {PN532_CMD_RF_CONFIGURATION, 0x05, atr, psl, passive_activation};
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), NULL, 0, &length, PN532_SHORT_TIMEOUT_MS);
}

uint8_t pn532_timeout_code(uint32_t microseconds) {
    uint32_t span = 100;
    for(uint8_t code = 1; code < 0x10; code++) {
        if(span >= microseconds) {
            return code;
        }
        span *= 2;
    }
    return 0x10;
}

bool pn532_read_register(const Pn532* nfc, uint16_t address, uint8_t* value) {
    const uint8_t command[] = {PN532_CMD_READ_REGISTER, (uint8_t)(address >> 8), (uint8_t)address};
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), value, 1, &length, PN532_SHORT_TIMEOUT_MS) && length == 1;
}

bool pn532_write_register(const Pn532* nfc, uint16_t address, uint8_t value) {
    const uint8_t command[] = {PN532_CMD_WRITE_REGISTER, (uint8_t)(address >> 8), (uint8_t)address, value};
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), NULL, 0, &length, PN532_SHORT_TIMEOUT_MS);
}

bool pn532_update_register(const Pn532* nfc, uint16_t address, uint8_t mask, uint8_t value) {
    uint8_t current;
    if(!pn532_read_register(nfc, address, &current)) {
        return false;
    }
    const uint8_t updated = (uint8_t)((current & ~mask) | (value & mask));
    return updated == current || pn532_write_register(nfc, address, updated);
}

bool pn532_set_crc(const Pn532* nfc, bool enabled) {
    const uint8_t value = enabled ? PN532_CIU_CRC_ENABLE : 0;
    return pn532_update_register(nfc, PN532_REG_CIU_TX_MODE, PN532_CIU_CRC_ENABLE, value) &&
           pn532_update_register(nfc, PN532_REG_CIU_RX_MODE, PN532_CIU_CRC_ENABLE, value);
}

bool pn532_set_parity(const Pn532* nfc, bool enabled) {
    return pn532_update_register(
        nfc, PN532_REG_CIU_MANUAL_RCV, PN532_CIU_PARITY_DISABLE, enabled ? 0 : PN532_CIU_PARITY_DISABLE);
}

bool pn532_set_tx_last_bits(const Pn532* nfc, uint8_t bits) {
    return pn532_update_register(nfc, PN532_REG_CIU_BIT_FRAMING, PN532_CIU_LAST_BITS, bits & PN532_CIU_LAST_BITS);
}

bool pn532_get_rx_last_bits(const Pn532* nfc, uint8_t* bits) {
    uint8_t control;
    if(!pn532_read_register(nfc, PN532_REG_CIU_CONTROL, &control)) {
        return false;
    }
    *bits = control & PN532_CIU_LAST_BITS;
    return true;
}

/* ---- initiator ---- */

bool pn532_parse_target_a(const uint8_t* data, size_t length, Pn532TargetA* target) {
    /* NbTg, Tg, SENS_RES (2), SEL_RES, NFCIDLength, NFCID..., [ATS from TL] */
    if(length < 6 || data[0] != 1) {
        return false;
    }
    const uint8_t uid_length = data[5];
    if(uid_length == 0 || uid_length > PN532_UID_MAX || length < (size_t)6 + uid_length) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    target->tg = data[1];
    target->atqa[0] = data[2];
    target->atqa[1] = data[3];
    target->sak = data[4];
    target->uid_length = uid_length;
    memcpy(target->uid, data + 6, uid_length);
    const size_t ats_offset = (size_t)6 + uid_length;
    if(length > ats_offset) {
        size_t ats_length = data[ats_offset];
        if(ats_length > length - ats_offset) ats_length = length - ats_offset;
        if(ats_length > PN532_ATS_MAX) ats_length = PN532_ATS_MAX;
        memcpy(target->ats, data + ats_offset, ats_length);
        target->ats_length = (uint8_t)ats_length;
    }
    return true;
}

bool pn532_parse_target_b(const uint8_t* data, size_t length, Pn532TargetB* target) {
    /* NbTg, Tg, ATQB (12), ATTRIB_RES length, ATTRIB_RES */
    if(length < 2 + PN532_ATQB_SIZE || data[0] != 1 || data[2] != 0x50) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    target->tg = data[1];
    memcpy(target->atqb, data + 2, PN532_ATQB_SIZE);
    const size_t offset = 2 + PN532_ATQB_SIZE;
    if(length > offset) {
        size_t attrib_length = data[offset];
        if(attrib_length > length - offset - 1) attrib_length = length - offset - 1;
        if(attrib_length > PN532_ATTRIB_RES_MAX) attrib_length = PN532_ATTRIB_RES_MAX;
        memcpy(target->attrib_res, data + offset + 1, attrib_length);
        target->attrib_res_length = (uint8_t)attrib_length;
    }
    return true;
}

bool pn532_parse_target_f(const uint8_t* data, size_t length, Pn532TargetF* target) {
    /* NbTg, Tg, POL_RES length, response code 01, IDm (8), PMm (8), [system code (2)] */
    if(length < 3 + 17 || data[0] != 1 || data[2] < 18 || data[3] != 0x01) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    target->tg = data[1];
    target->response_code = data[3];
    memcpy(target->idm, data + 4, 8);
    memcpy(target->pmm, data + 12, 8);
    if(data[2] >= 20 && length >= 22) {
        target->system_code[0] = data[20];
        target->system_code[1] = data[21];
        target->has_system_code = true;
    }
    return true;
}

static bool pn532_list(
    const Pn532* nfc,
    const uint8_t* command,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint32_t timeout_ms) {
    /* With one target asked for, the PN532 retries until a card answers: the
     * wait is bounded by `timeout_ms` and pn532_call aborts the command. */
    return pn532_call(nfc, command, length, response, capacity, response_length, timeout_ms) &&
           *response_length > 0 && response[0] > 0;
}

bool pn532_read_passive_target_a(const Pn532* nfc, Pn532TargetA* target, uint32_t timeout_ms) {
    const uint8_t command[] = {PN532_CMD_IN_LIST_PASSIVE_TARGET, 0x01, Pn532Modulation106A};
    uint8_t response[6 + PN532_UID_MAX + PN532_ATS_MAX];
    size_t length = 0;
    return pn532_list(nfc, command, sizeof(command), response, sizeof(response), &length, timeout_ms) &&
           pn532_parse_target_a(response, length, target);
}

bool pn532_read_passive_target_b(const Pn532* nfc, uint8_t afi, Pn532TargetB* target, uint32_t timeout_ms) {
    const uint8_t command[] = {PN532_CMD_IN_LIST_PASSIVE_TARGET, 0x01, Pn532Modulation106B, afi};
    uint8_t response[3 + PN532_ATQB_SIZE + PN532_ATTRIB_RES_MAX];
    size_t length = 0;
    return pn532_list(nfc, command, sizeof(command), response, sizeof(response), &length, timeout_ms) &&
           pn532_parse_target_b(response, length, target);
}

bool pn532_read_passive_target_f(
    const Pn532* nfc,
    bool baud_424,
    uint16_t system_code,
    Pn532TargetF* target,
    uint32_t timeout_ms) {
    /* Polling request: 00, system code, request code 01 (system code back), time slot 0 */
    const uint8_t command[] = {
        PN532_CMD_IN_LIST_PASSIVE_TARGET,
        0x01,
        baud_424 ? Pn532Modulation424F : Pn532Modulation212F,
        0x00,
        (uint8_t)(system_code >> 8),
        (uint8_t)system_code,
        0x01,
        0x00,
    };
    uint8_t response[24];
    size_t length = 0;
    return pn532_list(nfc, command, sizeof(command), response, sizeof(response), &length, timeout_ms) &&
           pn532_parse_target_f(response, length, target);
}

static uint8_t pn532_exchange(
    const Pn532* nfc,
    const uint8_t* header,
    size_t header_length,
    const uint8_t* data,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint8_t* status,
    uint32_t timeout_ms) {
    uint8_t command[PN532_PAYLOAD_MAX];
    uint8_t answer[PN532_DATA_MAX + 1];
    if(header_length + length > sizeof(command) || capacity > PN532_DATA_MAX) {
        return PN532_ERROR_LINK;
    }
    memcpy(command, header, header_length);
    if(length) memcpy(command + header_length, data, length);
    size_t answer_length = 0;
    if(!pn532_call(nfc, command, header_length + length, answer, capacity + 1, &answer_length, timeout_ms) ||
       answer_length < 1) {
        return PN532_ERROR_LINK;
    }
    if(status) *status = answer[0];
    if(response_length) *response_length = answer_length - 1;
    if(response && answer_length > 1) {
        memcpy(response, answer + 1, answer_length - 1);
    }
    return answer[0] & PN532_STATUS_ERROR_MASK;
}

uint8_t pn532_in_data_exchange(
    const Pn532* nfc,
    uint8_t tg,
    const uint8_t* data,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    bool* more,
    uint32_t timeout_ms) {
    const uint8_t header[] = {PN532_CMD_IN_DATA_EXCHANGE, tg};
    uint8_t status = 0;
    size_t received = 0;
    const uint8_t error = pn532_exchange(
        nfc, header, sizeof(header), data, length, response, capacity, &received, &status, timeout_ms);
    if(response_length) *response_length = received;
    if(more) *more = (status & PN532_STATUS_MORE_INFORMATION) != 0;
    return error;
}

uint8_t pn532_in_communicate_thru(
    const Pn532* nfc,
    const uint8_t* data,
    size_t length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length,
    uint32_t timeout_ms) {
    const uint8_t header[] = {PN532_CMD_IN_COMMUNICATE_THRU};
    size_t received = 0;
    const uint8_t error = pn532_exchange(
        nfc, header, sizeof(header), data, length, response, capacity, &received, NULL, timeout_ms);
    if(response_length) *response_length = received;
    return error;
}

static bool pn532_target_command_status(const Pn532* nfc, uint8_t code, uint8_t tg) {
    const uint8_t command[] = {code, tg};
    uint8_t status = 0xFF;
    size_t length = 0;
    return pn532_call(nfc, command, sizeof(command), &status, 1, &length, PN532_SHORT_TIMEOUT_MS) && length == 1 &&
           (status & PN532_STATUS_ERROR_MASK) == PN532_ERROR_NONE;
}

bool pn532_in_release(const Pn532* nfc, uint8_t tg) {
    return pn532_target_command_status(nfc, PN532_CMD_IN_RELEASE, tg);
}

bool pn532_in_deselect(const Pn532* nfc, uint8_t tg) {
    return pn532_target_command_status(nfc, PN532_CMD_IN_DESELECT, tg);
}

bool pn532_in_select(const Pn532* nfc, uint8_t tg) {
    return pn532_target_command_status(nfc, PN532_CMD_IN_SELECT, tg);
}

/* ---- MIFARE ---- */

#define PN532_MIFARE_TIMEOUT_MS 200

uint8_t pn532_mifare_auth(
    const Pn532* nfc,
    uint8_t tg,
    uint8_t block,
    bool key_b,
    const uint8_t key[6],
    const uint8_t uid[4]) {
    uint8_t data[12];
    data[0] = key_b ? PN532_MIFARE_AUTH_B : PN532_MIFARE_AUTH_A;
    data[1] = block;
    memcpy(data + 2, key, 6);
    memcpy(data + 8, uid, 4);
    size_t length = 0;
    return pn532_in_data_exchange(
        nfc, tg, data, sizeof(data), NULL, 0, &length, NULL, PN532_MIFARE_TIMEOUT_MS);
}

uint8_t pn532_mifare_read(const Pn532* nfc, uint8_t tg, uint8_t block, uint8_t data[16]) {
    const uint8_t command[] = {PN532_MIFARE_READ, block};
    uint8_t response[16];
    size_t length = 0;
    const uint8_t error = pn532_in_data_exchange(
        nfc, tg, command, sizeof(command), response, sizeof(response), &length, NULL, PN532_MIFARE_TIMEOUT_MS);
    if(error != PN532_ERROR_NONE) {
        return error;
    }
    if(length != 16) {
        return PN532_ERROR_FRAMING;
    }
    memcpy(data, response, 16);
    return PN532_ERROR_NONE;
}

uint8_t pn532_mifare_write(const Pn532* nfc, uint8_t tg, uint8_t block, const uint8_t data[16]) {
    uint8_t command[18] = {PN532_MIFARE_WRITE, block};
    memcpy(command + 2, data, 16);
    size_t length = 0;
    return pn532_in_data_exchange(
        nfc, tg, command, sizeof(command), NULL, 0, &length, NULL, PN532_MIFARE_TIMEOUT_MS);
}

uint8_t pn532_mifare_write_page(const Pn532* nfc, uint8_t tg, uint8_t page, const uint8_t data[4]) {
    uint8_t command[6] = {PN532_MIFARE_WRITE_ULTRALIGHT, page};
    memcpy(command + 2, data, 4);
    size_t length = 0;
    return pn532_in_data_exchange(
        nfc, tg, command, sizeof(command), NULL, 0, &length, NULL, PN532_MIFARE_TIMEOUT_MS);
}

uint8_t pn532_mifare_value(const Pn532* nfc, uint8_t tg, uint8_t command, uint8_t block, int32_t value) {
    const uint32_t raw = (uint32_t)value;
    const uint8_t data[6] = {
        command, block, (uint8_t)raw, (uint8_t)(raw >> 8), (uint8_t)(raw >> 16), (uint8_t)(raw >> 24)};
    size_t length = 0;
    return pn532_in_data_exchange(nfc, tg, data, sizeof(data), NULL, 0, &length, NULL, PN532_MIFARE_TIMEOUT_MS);
}

uint8_t pn532_mifare_transfer(const Pn532* nfc, uint8_t tg, uint8_t block) {
    const uint8_t data[2] = {PN532_MIFARE_TRANSFER, block};
    size_t length = 0;
    return pn532_in_data_exchange(nfc, tg, data, sizeof(data), NULL, 0, &length, NULL, PN532_MIFARE_TIMEOUT_MS);
}

/* ---- parity in line ---- */

size_t pn532_wrap_parity(const uint8_t* data, const uint8_t* parity, size_t length, uint8_t* out) {
    size_t bit = 0;
    for(size_t i = 0; i < length; i++) {
        const uint16_t word = (uint16_t)(data[i] | ((parity[i] & 1) << 8));
        for(int b = 0; b < 9; b++) {
            const size_t byte = bit / 8;
            if(bit % 8 == 0) out[byte] = 0;
            if(word & (1u << b)) out[byte] |= (uint8_t)(1u << (bit % 8));
            bit++;
        }
    }
    return bit;
}

size_t pn532_unwrap_parity(const uint8_t* in, size_t bits, uint8_t* data, uint8_t* parity) {
    const size_t count = bits / 9;
    for(size_t i = 0; i < count; i++) {
        uint16_t word = 0;
        for(int b = 0; b < 9; b++) {
            const size_t bit = i * 9 + (size_t)b;
            if(in[bit / 8] & (1u << (bit % 8))) word |= (uint16_t)(1u << b);
        }
        data[i] = (uint8_t)word;
        if(parity) parity[i] = (uint8_t)(word >> 8);
    }
    return count;
}

/* ---- target ---- */

size_t pn532_target_command(const Pn532TargetConfig* config, uint8_t* command, size_t capacity) {
    const size_t length = 1 + 1 + 6 + 18 + 10 + 1 + 1 + config->historical_bytes_length;
    if(length > capacity || config->historical_bytes_length > sizeof(config->historical_bytes)) {
        return 0;
    }
    size_t n = 0;
    command[n++] = PN532_CMD_TG_INIT_AS_TARGET;
    command[n++] = config->mode;
    command[n++] = config->sens_res[0];
    command[n++] = config->sens_res[1];
    memcpy(command + n, config->nfcid1t, 3);
    n += 3;
    command[n++] = config->sel_res;
    memcpy(command + n, config->felica, sizeof(config->felica));
    n += sizeof(config->felica);
    memcpy(command + n, config->nfcid3t, sizeof(config->nfcid3t));
    n += sizeof(config->nfcid3t);
    command[n++] = 0; /* no general bytes (NFC-DEP) */
    command[n++] = config->historical_bytes_length;
    memcpy(command + n, config->historical_bytes, config->historical_bytes_length);
    n += config->historical_bytes_length;
    return n;
}

bool pn532_tg_init_as_target(
    const Pn532* nfc,
    const Pn532TargetConfig* config,
    uint8_t* mode,
    uint8_t* initiator,
    size_t capacity,
    size_t* length,
    uint32_t timeout_ms) {
    uint8_t command[64];
    const size_t command_length = pn532_target_command(config, command, sizeof(command));
    uint8_t response[PN532_DATA_MAX + 1];
    size_t response_length = 0;
    if(command_length == 0 || capacity > PN532_DATA_MAX ||
       !pn532_call(nfc, command, command_length, response, capacity + 1, &response_length, timeout_ms) ||
       response_length < 1) {
        return false;
    }
    if(mode) *mode = response[0];
    if(length) *length = response_length - 1;
    if(initiator && response_length > 1) {
        memcpy(initiator, response + 1, response_length - 1);
    }
    return true;
}

static uint8_t pn532_target_receive(
    const Pn532* nfc,
    uint8_t code,
    uint8_t* data,
    size_t capacity,
    size_t* length,
    uint32_t timeout_ms) {
    const uint8_t header[] = {code};
    return pn532_exchange(nfc, header, sizeof(header), NULL, 0, data, capacity, length, NULL, timeout_ms);
}

static uint8_t pn532_target_send(const Pn532* nfc, uint8_t code, const uint8_t* data, size_t length) {
    const uint8_t header[] = {code};
    size_t received = 0;
    return pn532_exchange(nfc, header, sizeof(header), data, length, NULL, 0, &received, NULL, PN532_SHORT_TIMEOUT_MS);
}

uint8_t pn532_tg_get_data(const Pn532* nfc, uint8_t* data, size_t capacity, size_t* length, uint32_t timeout_ms) {
    return pn532_target_receive(nfc, PN532_CMD_TG_GET_DATA, data, capacity, length, timeout_ms);
}

uint8_t pn532_tg_set_data(const Pn532* nfc, const uint8_t* data, size_t length) {
    return pn532_target_send(nfc, PN532_CMD_TG_SET_DATA, data, length);
}

uint8_t pn532_tg_get_initiator_command(
    const Pn532* nfc,
    uint8_t* data,
    size_t capacity,
    size_t* length,
    uint32_t timeout_ms) {
    return pn532_target_receive(nfc, PN532_CMD_TG_GET_INITIATOR_COMMAND, data, capacity, length, timeout_ms);
}

uint8_t pn532_tg_response_to_initiator(const Pn532* nfc, const uint8_t* data, size_t length) {
    return pn532_target_send(nfc, PN532_CMD_TG_RESPONSE_TO_INITIATOR, data, length);
}

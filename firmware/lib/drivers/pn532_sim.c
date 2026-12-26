#include "pn532_sim.h"
#include "pn532.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define SIM_QUEUE 3
#define SIM_FRAME_MAX PN532_FRAME_MAX
#define SIM_READER_MAX 16
#define SIM_FRAME_DATA_MAX 280

typedef enum {
    SimWaitNone,
    SimWaitList, /* InListPassiveTarget with no card yet */
    SimWaitTarget, /* TgInitAsTarget with no reader yet */
} SimWait;

typedef struct {
    uint8_t data[SIM_FRAME_MAX];
    size_t length;
} SimFrame;

struct Pn532Sim {
    pthread_mutex_t lock;
    SimFrame queue[SIM_QUEUE];
    size_t queued;

    SimWait wait;
    uint8_t wait_command[8];
    size_t wait_command_length;

    bool field;
    uint8_t registers[256]; /* 0x63xx */

    bool has_card;
    Pn532SimCard card;
    bool selected; /* listed by InListPassiveTarget */
    bool halted;
    int auth_sector; /* Classic: sector authenticated, -1 = none */
    bool pwd_authenticated; /* NTAG */

    /* target mode */
    uint8_t* reader_frames[SIM_READER_MAX];
    size_t reader_lengths[SIM_READER_MAX];
    uint8_t reader_answers[SIM_READER_MAX][SIM_FRAME_DATA_MAX];
    size_t reader_answer_lengths[SIM_READER_MAX];
    size_t reader_count;
    size_t reader_next; /* next frame to hand over */
    bool target_active;
    bool target_picc;
    uint8_t target_command[64];
    size_t target_command_length;
};

/* ---- helpers ---- */

static uint16_t sim_crc(const uint8_t* data, size_t length, uint16_t crc) {
    for(size_t i = 0; i < length; i++) {
        uint8_t b = data[i];
        b ^= (uint8_t)(crc & 0xFF);
        b ^= (uint8_t)(b << 4);
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ (b >> 4));
    }
    return crc;
}

static uint16_t sim_crc_a(const uint8_t* data, size_t length) {
    return sim_crc(data, length, 0x6363);
}

static uint8_t sim_odd_parity(uint8_t byte) {
    uint8_t ones = 0;
    for(int i = 0; i < 8; i++) ones += (byte >> i) & 1;
    return (ones & 1) ? 0 : 1;
}

static void sim_push(Pn532Sim* sim, const uint8_t* payload, size_t length) {
    if(sim->queued >= SIM_QUEUE) return;
    SimFrame* frame = &sim->queue[sim->queued];
    /* Frames from the PN532 carry TFI D5; build with the host builder and patch it. */
    frame->length = pn532_frame_build(payload, length, frame->data, sizeof(frame->data));
    if(frame->length == 0) return;
    const size_t tfi = (frame->data[3] == 0xFF && frame->data[4] == 0xFF) ? 8 : 5;
    frame->data[tfi] = PN532_PN532_TO_HOST;
    uint8_t sum = 0;
    for(size_t i = tfi; i < frame->length - 2; i++) sum = (uint8_t)(sum + frame->data[i]);
    frame->data[frame->length - 2] = (uint8_t)(0x100 - sum);
    sim->queued++;
}

static void sim_push_ack(Pn532Sim* sim) {
    if(sim->queued >= SIM_QUEUE) return;
    memcpy(sim->queue[sim->queued].data, pn532_ack_frame, sizeof(pn532_ack_frame));
    sim->queue[sim->queued].length = sizeof(pn532_ack_frame);
    sim->queued++;
}

static void sim_respond(Pn532Sim* sim, uint8_t command, const uint8_t* data, size_t length) {
    uint8_t payload[SIM_FRAME_DATA_MAX];
    payload[0] = (uint8_t)(command + 1);
    if(length) memcpy(payload + 1, data, length);
    sim_push(sim, payload, length + 1);
}

static void sim_respond_status(Pn532Sim* sim, uint8_t command, uint8_t status, const uint8_t* data, size_t length) {
    uint8_t payload[SIM_FRAME_DATA_MAX];
    payload[0] = status;
    if(length) memcpy(payload + 1, data, length);
    sim_respond(sim, command, payload, length + 1);
}

static uint8_t* sim_reg(Pn532Sim* sim, uint16_t address) {
    static uint8_t dummy;
    if((address & 0xFF00) == 0x6300) return &sim->registers[address & 0xFF];
    dummy = 0;
    return &dummy;
}

/* ---- cards ---- */

void pn532_sim_card_ntag215(Pn532SimCard* card, const uint8_t uid[7]) {
    memset(card, 0, sizeof(*card));
    card->type = Pn532SimCardNtag215;
    memcpy(card->uid, uid, 7);
    card->uid_length = 7;
    card->atqa[0] = 0x00;
    card->atqa[1] = 0x44;
    card->sak = 0x00;
    const uint8_t version[8] = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, 0x11, 0x03};
    memcpy(card->version, version, sizeof(version));
    for(int i = 0; i < 32; i++) card->signature[i] = (uint8_t)(0xA0 + i);
    card->memory_size = PN532_SIM_NTAG215_PAGES * 4;
    uint8_t* m = card->memory;
    m[0] = uid[0];
    m[1] = uid[1];
    m[2] = uid[2];
    m[3] = (uint8_t)(0x88 ^ uid[0] ^ uid[1] ^ uid[2]);
    memcpy(m + 4, uid + 3, 4);
    m[8] = (uint8_t)(uid[3] ^ uid[4] ^ uid[5] ^ uid[6]);
    m[9] = 0x48;
    /* capability container: NDEF 1.0, 496 bytes, read/write */
    m[12] = 0xE1;
    m[13] = 0x10;
    m[14] = 0x3E;
    m[15] = 0x00;
    /* an empty NDEF message, then the terminator */
    m[16] = 0x03;
    m[17] = 0x00;
    m[18] = 0xFE;
    m[130 * 4 + 3] = 0xBD; /* dynamic lock, RFUI */
    m[131 * 4 + 0] = 0x04; /* CFG0: MIRROR, RFUI, MIRROR_PAGE, AUTH0 = FF (no protection) */
    m[131 * 4 + 3] = 0xFF;
    m[132 * 4 + 1] = 0x05; /* CFG1: ACCESS, VCTID */
    memset(m + 133 * 4, 0xFF, 4); /* PWD */
}

void pn532_sim_card_classic_1k(Pn532SimCard* card, const uint8_t uid[4]) {
    memset(card, 0, sizeof(*card));
    card->type = Pn532SimCardClassic1k;
    memcpy(card->uid, uid, 4);
    card->uid_length = 4;
    card->atqa[0] = 0x00;
    card->atqa[1] = 0x04;
    card->sak = 0x08;
    card->memory_size = 64 * 16;
    uint8_t* block0 = card->memory;
    memcpy(block0, uid, 4);
    block0[4] = (uint8_t)(uid[0] ^ uid[1] ^ uid[2] ^ uid[3]);
    block0[5] = 0x08;
    block0[6] = 0x04;
    block0[7] = 0x00;
    for(int sector = 0; sector < 16; sector++) {
        uint8_t* trailer = card->memory + (sector * 4 + 3) * 16;
        memset(trailer, 0xFF, 6);
        trailer[6] = 0xFF;
        trailer[7] = 0x07;
        trailer[8] = 0x80;
        trailer[9] = 0x69;
        memset(trailer + 10, 0xFF, 6);
    }
}

void pn532_sim_card_iso14443_4a(Pn532SimCard* card, const uint8_t uid[7]) {
    memset(card, 0, sizeof(*card));
    card->type = Pn532SimCardIso14443_4a;
    memcpy(card->uid, uid, 7);
    card->uid_length = 7;
    card->atqa[0] = 0x03;
    card->atqa[1] = 0x44;
    card->sak = 0x20;
    /* TL, T0 (TA, TB, TC present, FSCI 5 = 64 bytes), TA, TB, TC, historical bytes "FOX" */
    const uint8_t ats[] = {0x08, 0x75, 0x77, 0x81, 0x02, 0x46, 0x4F, 0x58};
    memcpy(card->ats, ats, sizeof(ats));
    card->ats_length = sizeof(ats);
}

void pn532_sim_card_iso14443_4b(Pn532SimCard* card, const uint8_t pupi[4]) {
    memset(card, 0, sizeof(*card));
    card->type = Pn532SimCardIso14443_4b;
    card->atqb[0] = 0x50;
    memcpy(card->atqb + 1, pupi, 4);
    const uint8_t rest[7] = {0x00, 0x00, 0x00, 0x00, 0x80, 0x81, 0x71};
    memcpy(card->atqb + 5, rest, sizeof(rest));
    memcpy(card->uid, pupi, 4);
    card->uid_length = 4;
}

void pn532_sim_card_felica(Pn532SimCard* card, const uint8_t idm[8]) {
    memset(card, 0, sizeof(*card));
    card->type = Pn532SimCardFelica;
    memcpy(card->idm, idm, 8);
    const uint8_t pmm[8] = {0x01, 0x20, 0x22, 0x04, 0x27, 0x67, 0x4D, 0xFF};
    memcpy(card->pmm, pmm, 8);
    memcpy(card->uid, idm, 8);
    card->uid_length = 8;
}

/* ---- lifecycle ---- */

static void sim_reset_card_state(Pn532Sim* sim) {
    sim->selected = false;
    sim->halted = false;
    sim->auth_sector = -1;
    sim->pwd_authenticated = false;
}

static void sim_reset_registers(Pn532Sim* sim) {
    memset(sim->registers, 0, sizeof(sim->registers));
    sim->registers[PN532_REG_CIU_TX_MODE & 0xFF] = PN532_CIU_CRC_ENABLE;
    sim->registers[PN532_REG_CIU_RX_MODE & 0xFF] = PN532_CIU_CRC_ENABLE;
}

Pn532Sim* pn532_sim_alloc(void) {
    Pn532Sim* sim = calloc(1, sizeof(Pn532Sim));
    if(!sim) return NULL;
    pthread_mutex_init(&sim->lock, NULL);
    sim->field = true;
    sim_reset_registers(sim);
    sim_reset_card_state(sim);
    return sim;
}

static void sim_clear_reader(Pn532Sim* sim) {
    for(size_t i = 0; i < sim->reader_count; i++) {
        free(sim->reader_frames[i]);
        sim->reader_frames[i] = NULL;
    }
    sim->reader_count = 0;
    sim->reader_next = 0;
    sim->target_active = false;
}

void pn532_sim_free(Pn532Sim* sim) {
    if(!sim) return;
    sim_clear_reader(sim);
    pthread_mutex_destroy(&sim->lock);
    free(sim);
}

void pn532_sim_set_card(Pn532Sim* sim, const Pn532SimCard* card) {
    pthread_mutex_lock(&sim->lock);
    sim->has_card = card != NULL && card->type != Pn532SimCardNone;
    if(sim->has_card) sim->card = *card;
    sim_reset_card_state(sim);
    pthread_mutex_unlock(&sim->lock);
}

bool pn532_sim_get_card(Pn532Sim* sim, Pn532SimCard* card) {
    pthread_mutex_lock(&sim->lock);
    const bool has = sim->has_card;
    if(has && card) *card = sim->card;
    pthread_mutex_unlock(&sim->lock);
    return has;
}

bool pn532_sim_field_is_on(Pn532Sim* sim) {
    pthread_mutex_lock(&sim->lock);
    const bool on = sim->field;
    pthread_mutex_unlock(&sim->lock);
    return on;
}

void pn532_sim_set_reader(Pn532Sim* sim, const uint8_t* const* frames, const size_t* lengths, size_t count) {
    pthread_mutex_lock(&sim->lock);
    sim_clear_reader(sim);
    if(count > SIM_READER_MAX) count = SIM_READER_MAX;
    for(size_t i = 0; i < count; i++) {
        sim->reader_frames[i] = malloc(lengths[i] ? lengths[i] : 1);
        if(lengths[i]) memcpy(sim->reader_frames[i], frames[i], lengths[i]);
        sim->reader_lengths[i] = lengths[i];
        sim->reader_answer_lengths[i] = 0;
    }
    sim->reader_count = count;
    pthread_mutex_unlock(&sim->lock);
}

size_t pn532_sim_get_reader_answer(Pn532Sim* sim, size_t index, uint8_t* answer, size_t capacity) {
    pthread_mutex_lock(&sim->lock);
    size_t length = 0;
    if(index < SIM_READER_MAX) {
        length = sim->reader_answer_lengths[index];
        if(length > capacity) length = capacity;
        memcpy(answer, sim->reader_answers[index], length);
    }
    pthread_mutex_unlock(&sim->lock);
    return length;
}

size_t pn532_sim_get_target_command(Pn532Sim* sim, uint8_t* command, size_t capacity) {
    pthread_mutex_lock(&sim->lock);
    size_t length = sim->target_command_length;
    if(length > capacity) length = capacity;
    memcpy(command, sim->target_command, length);
    pthread_mutex_unlock(&sim->lock);
    return length;
}

/* ---- card behaviour ---- */

/* Answer of the card to a frame (CRC already checked and removed). Returns
 * the answer's length in bits: 0 = silence, 4 = ACK/NAK nibble. */
typedef struct {
    uint8_t data[SIM_FRAME_DATA_MAX];
    size_t bits;
} SimAnswer;

static void answer_bytes(SimAnswer* answer, const uint8_t* data, size_t length) {
    memcpy(answer->data, data, length);
    answer->bits = length * 8;
}

static void answer_nibble(SimAnswer* answer, uint8_t nibble) {
    answer->data[0] = nibble;
    answer->bits = 4;
}

static bool ntag_page_protected(const Pn532Sim* sim, uint16_t page, bool write) {
    const uint8_t* m = sim->card.memory;
    const uint8_t auth0 = m[131 * 4 + 3];
    const bool prot = (m[132 * 4] & 0x80) != 0;
    if(sim->pwd_authenticated || page < auth0) return false;
    return write || prot;
}

static void ntag_read(Pn532Sim* sim, uint16_t start, uint16_t count, uint8_t* out) {
    const uint16_t pages = sim->card.memory_size / 4;
    for(uint16_t i = 0; i < count; i++) {
        const uint16_t page = (uint16_t)((start + i) % pages);
        if(page == 133 || page == 134) {
            memset(out + i * 4, 0, 4); /* PWD and PACK read as zeros */
        } else {
            memcpy(out + i * 4, sim->card.memory + page * 4, 4);
        }
    }
}

static void sim_card_ntag(Pn532Sim* sim, const uint8_t* frame, size_t length, SimAnswer* answer) {
    const uint16_t pages = sim->card.memory_size / 4;
    uint8_t* m = sim->card.memory;
    switch(frame[0]) {
    case 0x60: /* GET_VERSION */
        if(length == 1) answer_bytes(answer, sim->card.version, 8);
        break;
    case 0x3C: /* READ_SIG */
        if(length == 2) answer_bytes(answer, sim->card.signature, 32);
        break;
    case 0x30: /* READ */
        if(length == 2 && frame[1] < pages) {
            if(ntag_page_protected(sim, frame[1], false)) {
                answer_nibble(answer, 0x00);
            } else {
                ntag_read(sim, frame[1], 4, answer->data);
                answer->bits = 16 * 8;
            }
        } else {
            answer_nibble(answer, 0x00);
        }
        break;
    case 0x3A: /* FAST_READ */
        if(length == 3 && frame[1] <= frame[2] && frame[2] < pages && (frame[2] - frame[1] + 1) * 4 <= 252) {
            if(ntag_page_protected(sim, frame[2], false)) {
                answer_nibble(answer, 0x00);
            } else {
                const uint16_t count = (uint16_t)(frame[2] - frame[1] + 1);
                ntag_read(sim, frame[1], count, answer->data);
                answer->bits = (size_t)count * 32;
            }
        } else {
            answer_nibble(answer, 0x00);
        }
        break;
    case 0xA2: /* WRITE */
        if(length == 6 && frame[1] >= 2 && frame[1] < pages && !ntag_page_protected(sim, frame[1], true)) {
            memcpy(m + frame[1] * 4, frame + 2, 4);
            answer_nibble(answer, 0x0A);
        } else {
            answer_nibble(answer, 0x00);
        }
        break;
    case 0x1B: /* PWD_AUTH */
        if(length == 5 && memcmp(frame + 1, m + 133 * 4, 4) == 0) {
            sim->pwd_authenticated = true;
            answer_bytes(answer, m + 134 * 4, 2);
        } else {
            answer_nibble(answer, 0x04);
        }
        break;
    case 0x39: /* READ_CNT */
        if(length == 2 && frame[1] == 0x02) {
            const uint8_t counter[3] = {
                (uint8_t)sim->card.counter, (uint8_t)(sim->card.counter >> 8), (uint8_t)(sim->card.counter >> 16)};
            answer_bytes(answer, counter, 3);
        } else {
            answer_nibble(answer, 0x00);
        }
        break;
    case 0x50: /* HLTA */
        sim->halted = true;
        sim->selected = false;
        break;
    default:
        answer_nibble(answer, 0x00);
        break;
    }
}

/* A tiny applet for the ISO 14443-4 cards. */
static size_t sim_apdu(const uint8_t* apdu, size_t length, uint8_t* out) {
    static const uint8_t aid[] = {0xF0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    if(length >= 5 && apdu[1] == 0xA4 && apdu[2] == 0x04) {
        const bool known = apdu[4] == sizeof(aid) && length >= 5 + sizeof(aid) && memcmp(apdu + 5, aid, sizeof(aid)) == 0;
        out[0] = known ? 0x90 : 0x6A;
        out[1] = known ? 0x00 : 0x82;
        return 2;
    }
    if(length >= 5 && apdu[1] == 0x84) { /* GET CHALLENGE */
        const size_t n = apdu[4] ? apdu[4] : 8;
        for(size_t i = 0; i < n && i < 32; i++) out[i] = (uint8_t)(0x11 * (i + 1));
        out[n] = 0x90;
        out[n + 1] = 0x00;
        return n + 2;
    }
    if(length >= 5 && apdu[0] == 0x80 && apdu[1] == 0xEE) { /* echo the data back */
        const size_t n = length - 5;
        memcpy(out, apdu + 5, n);
        out[n] = 0x90;
        out[n + 1] = 0x00;
        return n + 2;
    }
    out[0] = 0x6D;
    out[1] = 0x00;
    return 2;
}

/* A raw frame (InCommunicateThru) to the card in the field. */
static void sim_card_frame(Pn532Sim* sim, const uint8_t* frame, size_t bits, SimAnswer* answer) {
    answer->bits = 0;
    if(!sim->has_card || !sim->field) return;
    const bool iso_a = sim->card.type == Pn532SimCardNtag215 || sim->card.type == Pn532SimCardClassic1k ||
                       sim->card.type == Pn532SimCardIso14443_4a;
    if(!iso_a) return;
    if(bits == 7) { /* REQA, WUPA */
        if(frame[0] == 0x52 || (frame[0] == 0x26 && !sim->halted)) {
            const uint8_t atqa[2] = {sim->card.atqa[1], sim->card.atqa[0]};
            sim->halted = false;
            answer_bytes(answer, atqa, 2);
        }
        return;
    }
    const size_t length = bits / 8;
    if(length == 0 || sim->halted) return;
    if(frame[0] == 0x50 && length == 2) {
        sim->halted = true;
        sim->selected = false;
        sim->auth_sector = -1;
        return;
    }
    if(sim->card.type == Pn532SimCardNtag215) {
        sim_card_ntag(sim, frame, length, answer);
    } else if(sim->card.type == Pn532SimCardClassic1k) {
        /* Without Crypto1 nothing but HLTA is understood: a NAK, as a real card would. */
        if(frame[0] == 0x30 || frame[0] == 0xA0) answer_nibble(answer, 0x04);
    }
}

/* ---- commands ---- */

static void sim_in_list(Pn532Sim* sim, const uint8_t* command, size_t length) {
    /* command: 4A MaxTg BrTy [InitiatorData] */
    const uint8_t modulation = length > 2 ? command[2] : 0xFF;
    uint8_t out[64];
    size_t n = 0;
    out[n++] = 1; /* NbTg */
    out[n++] = 1; /* Tg */
    const Pn532SimCard* card = &sim->card;
    bool match = sim->has_card && sim->field && !sim->halted;
    if(match && modulation == Pn532Modulation106A) {
        match = card->type == Pn532SimCardNtag215 || card->type == Pn532SimCardClassic1k ||
                card->type == Pn532SimCardIso14443_4a;
        if(match) {
            out[n++] = card->atqa[0];
            out[n++] = card->atqa[1];
            out[n++] = card->sak;
            out[n++] = card->uid_length;
            memcpy(out + n, card->uid, card->uid_length);
            n += card->uid_length;
            if(card->ats_length) {
                memcpy(out + n, card->ats, card->ats_length);
                n += card->ats_length;
            }
        }
    } else if(match && modulation == Pn532Modulation106B) {
        match = card->type == Pn532SimCardIso14443_4b;
        if(match) {
            memcpy(out + n, card->atqb, 12);
            n += 12;
            out[n++] = 1; /* ATTRIB_RES: MBLI/CID */
            out[n++] = 0x00;
        }
    } else if(match && (modulation == Pn532Modulation212F || modulation == Pn532Modulation424F)) {
        match = card->type == Pn532SimCardFelica;
        if(match) {
            out[n++] = 20;
            out[n++] = 0x01;
            memcpy(out + n, card->idm, 8);
            n += 8;
            memcpy(out + n, card->pmm, 8);
            n += 8;
            out[n++] = 0x88; /* system code 88 B4 */
            out[n++] = 0xB4;
        }
    } else {
        match = false;
    }
    if(match) {
        sim->selected = true;
        sim->auth_sector = -1;
        sim->pwd_authenticated = false;
        sim->wait = SimWaitNone;
        sim_respond(sim, command[0], out, n);
    } else {
        /* The PN532 keeps trying until a card comes or the host aborts. */
        sim->wait = SimWaitList;
        memcpy(sim->wait_command, command, length < sizeof(sim->wait_command) ? length : sizeof(sim->wait_command));
        sim->wait_command_length = length;
    }
}

static void sim_classic_exchange(Pn532Sim* sim, const uint8_t* data, size_t length, uint8_t* status, uint8_t* out, size_t* n) {
    uint8_t* m = sim->card.memory;
    const uint8_t op = data[0];
    const uint8_t block = length > 1 ? data[1] : 0xFF;
    if(block >= 64) {
        *status = PN532_ERROR_INVALID_PARAMETER;
        return;
    }
    const int sector = block / 4;
    if(op == PN532_MIFARE_AUTH_A || op == PN532_MIFARE_AUTH_B) {
        const uint8_t* trailer = m + (sector * 4 + 3) * 16;
        const uint8_t* key = trailer + (op == PN532_MIFARE_AUTH_A ? 0 : 10);
        const uint8_t* uid = sim->card.uid + sim->card.uid_length - 4;
        if(length == 12 && memcmp(data + 2, key, 6) == 0 && memcmp(data + 8, uid, 4) == 0) {
            sim->auth_sector = sector;
        } else {
            /* A wrong key leaves the card idle: it has to be selected again. */
            sim->auth_sector = -1;
            sim->selected = false;
            *status = PN532_ERROR_MIFARE_AUTH;
        }
        return;
    }
    if(sim->auth_sector != sector) {
        *status = PN532_ERROR_TIMEOUT;
        sim->selected = false;
        return;
    }
    if(op == PN532_MIFARE_READ && length == 2) {
        memcpy(out, m + block * 16, 16);
        if(block % 4 == 3) memset(out, 0, 6); /* key A never reads back */
        *n = 16;
    } else if(op == PN532_MIFARE_WRITE && length == 18 && block != 0) {
        memcpy(m + block * 16, data + 2, 16);
    } else {
        *status = PN532_ERROR_TIMEOUT; /* NAK */
        sim->auth_sector = -1;
        sim->selected = false;
    }
}

static void sim_in_data_exchange(Pn532Sim* sim, const uint8_t* command, size_t length) {
    /* 40 Tg data... */
    uint8_t out[SIM_FRAME_DATA_MAX];
    size_t n = 0;
    uint8_t status = PN532_ERROR_NONE;
    const uint8_t* data = command + 2;
    const size_t data_length = length > 2 ? length - 2 : 0;
    if(length < 2 || (command[1] & 0x0F) != 1 || !sim->selected || !sim->has_card || data_length == 0) {
        status = sim->selected ? PN532_ERROR_INVALID_PARAMETER : PN532_ERROR_WRONG_CONTEXT;
    } else if(sim->card.type == Pn532SimCardClassic1k) {
        sim_classic_exchange(sim, data, data_length, &status, out, &n);
    } else if(sim->card.type == Pn532SimCardNtag215) {
        if(data[0] == PN532_MIFARE_READ && data_length == 2) {
            SimAnswer answer = {0};
            sim_card_ntag(sim, data, data_length, &answer);
            if(answer.bits == 128) {
                memcpy(out, answer.data, 16);
                n = 16;
            } else {
                status = PN532_ERROR_TIMEOUT;
            }
        } else if(data[0] == PN532_MIFARE_WRITE_ULTRALIGHT && data_length == 6) {
            SimAnswer answer = {0};
            sim_card_ntag(sim, data, data_length, &answer);
            if(!(answer.bits == 4 && answer.data[0] == 0x0A)) status = PN532_ERROR_TIMEOUT;
        } else {
            /* Anything else is taken for a MIFARE Classic command and fails. */
            status = PN532_ERROR_TIMEOUT;
        }
    } else if(sim->card.type == Pn532SimCardIso14443_4a || sim->card.type == Pn532SimCardIso14443_4b) {
        n = sim_apdu(data, data_length, out);
    } else {
        status = PN532_ERROR_TIMEOUT;
    }
    sim_respond_status(sim, command[0], status, out, n);
}

static void sim_in_communicate_thru(Pn532Sim* sim, const uint8_t* command, size_t length) {
    const uint8_t* data = command + 1;
    const size_t data_length = length - 1;
    const uint8_t tx_mode = *sim_reg(sim, PN532_REG_CIU_TX_MODE);
    const uint8_t rx_mode = *sim_reg(sim, PN532_REG_CIU_RX_MODE);
    const bool parity_off = (*sim_reg(sim, PN532_REG_CIU_MANUAL_RCV) & PN532_CIU_PARITY_DISABLE) != 0;
    const uint8_t last_bits = *sim_reg(sim, PN532_REG_CIU_BIT_FRAMING) & PN532_CIU_LAST_BITS;
    uint8_t* control = sim_reg(sim, PN532_REG_CIU_CONTROL);
    *control &= (uint8_t)~PN532_CIU_LAST_BITS;

    uint8_t frame[SIM_FRAME_DATA_MAX];
    size_t bits = data_length * 8 - (last_bits ? 8 - last_bits : 0);
    if(data_length == 0) {
        sim_respond_status(sim, command[0], PN532_ERROR_INVALID_PARAMETER, NULL, 0);
        return;
    }
    if(parity_off) {
        bits = pn532_unwrap_parity(data, bits, frame, NULL) * 8;
    } else {
        memcpy(frame, data, data_length);
    }
    SimAnswer answer = {0};
    if(bits == 7) {
        sim_card_frame(sim, frame, bits, &answer);
    } else {
        size_t frame_length = bits / 8;
        bool crc_ok = true;
        if(!(tx_mode & PN532_CIU_CRC_ENABLE)) {
            /* The host sent the CRC itself: a frame with a bad one is ignored. */
            crc_ok = frame_length > 2 &&
                     sim_crc_a(frame, frame_length - 2) ==
                         (uint16_t)(frame[frame_length - 2] | (frame[frame_length - 1] << 8));
            frame_length -= crc_ok ? 2 : 0;
        }
        if(crc_ok) sim_card_frame(sim, frame, frame_length * 8, &answer);
    }
    if(answer.bits == 0) {
        sim_respond_status(sim, command[0], PN532_ERROR_TIMEOUT, NULL, 0);
        return;
    }
    size_t answer_length = (answer.bits + 7) / 8;
    const bool whole = answer.bits % 8 == 0;
    if(whole && bits != 7 && !(rx_mode & PN532_CIU_CRC_ENABLE)) {
        /* The CRC goes to the host as received; the ATQA (answer to 7 bits) has none. */
        const uint16_t crc = sim_crc_a(answer.data, answer_length);
        answer.data[answer_length++] = (uint8_t)crc;
        answer.data[answer_length++] = (uint8_t)(crc >> 8);
    }
    uint8_t out[SIM_FRAME_DATA_MAX];
    size_t out_length;
    if(parity_off && whole) {
        uint8_t parity[SIM_FRAME_DATA_MAX];
        for(size_t i = 0; i < answer_length; i++) parity[i] = sim_odd_parity(answer.data[i]);
        const size_t out_bits = pn532_wrap_parity(answer.data, parity, answer_length, out);
        out_length = (out_bits + 7) / 8;
        *control |= (uint8_t)(out_bits % 8);
    } else {
        memcpy(out, answer.data, answer_length);
        out_length = answer_length;
        *control |= (uint8_t)(answer.bits % 8);
    }
    sim_respond_status(sim, command[0], PN532_ERROR_NONE, out, out_length);
}

static void sim_target_activate(Pn532Sim* sim) {
    /* Mode byte: 106 kbps, PICC or plain passive. In PICC mode the PN532
     * answers RATS itself; the first APDU then comes through TgGetData. */
    uint8_t out[SIM_FRAME_DATA_MAX];
    size_t n = 0;
    out[n++] = sim->target_picc ? 0x08 : 0x00;
    if(!sim->target_picc && sim->reader_next < sim->reader_count) {
        memcpy(out + n, sim->reader_frames[sim->reader_next], sim->reader_lengths[sim->reader_next]);
        n += sim->reader_lengths[sim->reader_next];
        sim->reader_next++;
    }
    sim->target_active = true;
    sim->wait = SimWaitNone;
    sim_respond(sim, PN532_CMD_TG_INIT_AS_TARGET, out, n);
}

static void sim_tg_init(Pn532Sim* sim, const uint8_t* command, size_t length) {
    sim->target_command_length = length < sizeof(sim->target_command) ? length : sizeof(sim->target_command);
    memcpy(sim->target_command, command, sim->target_command_length);
    sim->target_picc = length > 1 && (command[1] & PN532_TARGET_MODE_PICC_ONLY);
    sim->reader_next = 0;
    for(size_t i = 0; i < sim->reader_count; i++) sim->reader_answer_lengths[i] = 0;
    if(sim->reader_count > 0) {
        sim_target_activate(sim);
    } else {
        sim->wait = SimWaitTarget;
    }
}

static void sim_tg_get(Pn532Sim* sim, uint8_t code) {
    if(!sim->target_active) {
        sim_respond_status(sim, code, PN532_ERROR_WRONG_CONTEXT, NULL, 0);
    } else if(sim->reader_next >= sim->reader_count) {
        sim->target_active = false; /* the reader went away */
        sim_respond_status(sim, code, PN532_ERROR_RELEASED, NULL, 0);
    } else {
        const size_t i = sim->reader_next++;
        sim_respond_status(sim, code, PN532_ERROR_NONE, sim->reader_frames[i], sim->reader_lengths[i]);
    }
}

static void sim_tg_set(Pn532Sim* sim, uint8_t code, const uint8_t* data, size_t length) {
    if(!sim->target_active || sim->reader_next == 0) {
        sim_respond_status(sim, code, PN532_ERROR_WRONG_CONTEXT, NULL, 0);
        return;
    }
    const size_t i = sim->reader_next - 1;
    if(length > SIM_FRAME_DATA_MAX) length = SIM_FRAME_DATA_MAX;
    memcpy(sim->reader_answers[i], data, length);
    sim->reader_answer_lengths[i] = length;
    sim_respond_status(sim, code, PN532_ERROR_NONE, NULL, 0);
}

static void sim_command(Pn532Sim* sim, const uint8_t* command, size_t length) {
    const uint8_t code = command[0];
    switch(code) {
    case PN532_CMD_GET_FIRMWARE_VERSION: {
        const uint8_t version[4] = {0x32, 0x01, 0x06, 0x07};
        sim_respond(sim, code, version, sizeof(version));
        break;
    }
    case PN532_CMD_SAM_CONFIGURATION:
        sim_respond(sim, code, NULL, 0);
        break;
    case PN532_CMD_RF_CONFIGURATION:
        if(length >= 3 && command[1] == 0x01) {
            const bool on = (command[2] & 0x01) != 0;
            if(!on) {
                sim_reset_card_state(sim); /* the card loses power */
                sim->target_active = false;
            }
            sim->field = on;
        }
        sim_respond(sim, code, NULL, 0);
        break;
    case PN532_CMD_READ_REGISTER: {
        uint8_t values[32];
        size_t n = 0;
        for(size_t i = 1; i + 1 < length && n < sizeof(values); i += 2) {
            const uint16_t address = (uint16_t)((command[i] << 8) | command[i + 1]);
            values[n] = *sim_reg(sim, address);
            if(address == PN532_REG_CIU_STATUS1) {
                /* RFOn: an external field, i.e. a reader is around */
                values[n] = (uint8_t)((values[n] & ~PN532_CIU_RF_ON) | (sim->reader_count ? PN532_CIU_RF_ON : 0));
            }
            n++;
        }
        sim_respond(sim, code, values, n);
        break;
    }
    case PN532_CMD_WRITE_REGISTER:
        for(size_t i = 1; i + 2 < length; i += 3) {
            const uint16_t address = (uint16_t)((command[i] << 8) | command[i + 1]);
            *sim_reg(sim, address) = command[i + 2];
        }
        sim_respond(sim, code, NULL, 0);
        break;
    case PN532_CMD_IN_LIST_PASSIVE_TARGET:
        sim_reset_registers(sim);
        sim_in_list(sim, command, length);
        break;
    case PN532_CMD_IN_DATA_EXCHANGE:
        sim_in_data_exchange(sim, command, length);
        break;
    case PN532_CMD_IN_COMMUNICATE_THRU:
        sim_in_communicate_thru(sim, command, length);
        break;
    case PN532_CMD_IN_RELEASE:
    case PN532_CMD_IN_DESELECT: {
        if(sim->selected && sim->card.type != Pn532SimCardIso14443_4a && sim->card.type != Pn532SimCardIso14443_4b) {
            sim->halted = code == PN532_CMD_IN_RELEASE; /* HLTA */
        }
        sim->selected = false;
        sim->auth_sector = -1;
        const uint8_t status = PN532_ERROR_NONE;
        sim_respond(sim, code, &status, 1);
        break;
    }
    case PN532_CMD_IN_SELECT: {
        const uint8_t status = (sim->has_card && !sim->halted) ? PN532_ERROR_NONE : PN532_ERROR_CARD_GONE;
        if(status == PN532_ERROR_NONE) sim->selected = true;
        sim_respond(sim, code, &status, 1);
        break;
    }
    case PN532_CMD_TG_INIT_AS_TARGET:
        sim_tg_init(sim, command, length);
        break;
    case PN532_CMD_TG_GET_DATA:
    case PN532_CMD_TG_GET_INITIATOR_COMMAND:
        sim_tg_get(sim, code);
        break;
    case PN532_CMD_TG_SET_DATA:
    case PN532_CMD_TG_RESPONSE_TO_INITIATOR:
        sim_tg_set(sim, code, command + 1, length - 1);
        break;
    default: {
        /* The syntax error frame */
        static const uint8_t error[] = {0x00, 0x00, 0xFF, 0x01, 0xFF, 0x7F, 0x81, 0x00};
        if(sim->queued < SIM_QUEUE) {
            memcpy(sim->queue[sim->queued].data, error, sizeof(error));
            sim->queue[sim->queued].length = sizeof(error);
            sim->queued++;
        }
        break;
    }
    }
}

/* ---- bus ---- */

bool pn532_sim_write(void* bus, const uint8_t* data, size_t length) {
    Pn532Sim* sim = bus;
    pthread_mutex_lock(&sim->lock);
    const uint8_t* payload;
    size_t payload_length;
    const Pn532FrameType type = pn532_frame_parse(data, length, &payload, &payload_length);
    if(type == Pn532FrameAck) {
        /* abort whatever is pending */
        sim->wait = SimWaitNone;
        sim->queued = 0;
    } else if(type == Pn532FrameData && payload[-1] == PN532_HOST_TO_PN532 && payload_length > 0) {
        sim->queued = 0;
        sim->wait = SimWaitNone;
        sim_push_ack(sim);
        sim_command(sim, payload, payload_length);
    }
    pthread_mutex_unlock(&sim->lock);
    return true;
}

static void sim_check_wait(Pn532Sim* sim) {
    if(sim->wait == SimWaitList && sim->has_card && sim->field && !sim->halted) {
        uint8_t command[8];
        memcpy(command, sim->wait_command, sizeof(command));
        sim->wait = SimWaitNone;
        sim_in_list(sim, command, sim->wait_command_length);
    } else if(sim->wait == SimWaitTarget && sim->reader_count > 0) {
        sim_target_activate(sim);
    }
}

bool pn532_sim_read(void* bus, uint8_t* data, size_t length) {
    Pn532Sim* sim = bus;
    pthread_mutex_lock(&sim->lock);
    if(sim->queued == 0) sim_check_wait(sim);
    memset(data, 0, length);
    if(sim->queued > 0) {
        data[0] = 0x01;
        if(length > 1) {
            const SimFrame* frame = &sim->queue[0];
            const size_t n = frame->length < length - 1 ? frame->length : length - 1;
            memcpy(data + 1, frame->data, n);
            memmove(&sim->queue[0], &sim->queue[1], sizeof(SimFrame) * (sim->queued - 1));
            sim->queued--;
        }
    }
    pthread_mutex_unlock(&sim->lock);
    return true;
}

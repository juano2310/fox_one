/* Host tests for the PN532 driver and its simulator. Built and run by `make -C targets/host unit`.
 * Frame bytes are the examples of the PN532 user manual (UM0701-02). */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <drivers/pn532.h>
#include <drivers/pn532_sim.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        checks++;                                                       \
        if(!(condition)) {                                              \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                               \
    } while(0)

static void sleep_ms(uint32_t ms) {
    usleep(ms * 1000);
}

static void test_frames(void) {
    uint8_t frame[PN532_FRAME_MAX];

    /* GetFirmwareVersion (UM0701 7.2.2) */
    const uint8_t version[] = {0x02};
    const uint8_t version_frame[] = {0x00, 0x00, 0xFF, 0x02, 0xFE, 0xD4, 0x02, 0x2A, 0x00};
    CHECK(pn532_frame_build(version, sizeof(version), frame, sizeof(frame)) == sizeof(version_frame));
    CHECK(memcmp(frame, version_frame, sizeof(version_frame)) == 0);

    /* SAMConfiguration normal mode */
    const uint8_t sam[] = {0x14, 0x01, 0x14, 0x01};
    const uint8_t sam_frame[] = {0x00, 0x00, 0xFF, 0x05, 0xFB, 0xD4, 0x14, 0x01, 0x14, 0x01, 0x02, 0x00};
    CHECK(pn532_frame_build(sam, sizeof(sam), frame, sizeof(frame)) == sizeof(sam_frame));
    CHECK(memcmp(frame, sam_frame, sizeof(sam_frame)) == 0);

    /* InListPassiveTarget, one target at 106 kbps type A */
    const uint8_t list[] = {0x4A, 0x01, 0x00};
    const uint8_t list_frame[] = {0x00, 0x00, 0xFF, 0x04, 0xFC, 0xD4, 0x4A, 0x01, 0x00, 0xE1, 0x00};
    CHECK(pn532_frame_build(list, sizeof(list), frame, sizeof(frame)) == sizeof(list_frame));
    CHECK(memcmp(frame, list_frame, sizeof(list_frame)) == 0);

    /* Too small a buffer, an empty command */
    CHECK(pn532_frame_build(list, sizeof(list), frame, 5) == 0);
    CHECK(pn532_frame_build(list, 0, frame, sizeof(frame)) == 0);

    /* Extended frame (UM0701 6.2.1.2): 300 bytes of TFI + data */
    uint8_t big[299];
    memset(big, 0x11, sizeof(big));
    big[0] = 0x40;
    const size_t big_size = pn532_frame_build(big, sizeof(big), frame, sizeof(frame));
    CHECK(big_size == 0); /* larger than any command the PN532 takes */
    const size_t extended_size = pn532_frame_build(big, 260, frame, sizeof(frame));
    CHECK(extended_size == 3 + 5 + 261 + 2);
    CHECK(frame[3] == 0xFF && frame[4] == 0xFF && frame[5] == 0x01 && frame[6] == 0x05);
    CHECK((uint8_t)(frame[5] + frame[6] + frame[7]) == 0);
    const uint8_t* payload;
    size_t payload_length;
    CHECK(pn532_frame_parse(frame, extended_size, &payload, &payload_length) == Pn532FrameData);
    CHECK(payload_length == 260 && payload[0] == 0x40);

    /* The firmware version answer: IC 32, version 1.6, support 07 */
    const uint8_t answer[] = {0x00, 0x00, 0xFF, 0x06, 0xFA, 0xD5, 0x03, 0x32, 0x01, 0x06, 0x07, 0xE8, 0x00};
    CHECK(pn532_frame_parse(answer, sizeof(answer), &payload, &payload_length) == Pn532FrameData);
    CHECK(payload_length == 5 && payload[0] == 0x03 && payload[1] == 0x32 && payload[3] == 0x06);
    uint8_t bad[sizeof(answer)];
    memcpy(bad, answer, sizeof(answer));
    bad[11] ^= 1; /* data checksum */
    CHECK(pn532_frame_parse(bad, sizeof(bad), &payload, &payload_length) == Pn532FrameInvalid);
    memcpy(bad, answer, sizeof(answer));
    bad[4] ^= 1; /* length checksum */
    CHECK(pn532_frame_parse(bad, sizeof(bad), &payload, &payload_length) == Pn532FrameInvalid);

    CHECK(pn532_frame_parse(pn532_ack_frame, 6, NULL, NULL) == Pn532FrameAck);
    CHECK(pn532_frame_parse(pn532_nack_frame, 6, NULL, NULL) == Pn532FrameNack);
    const uint8_t error[] = {0x00, 0x00, 0xFF, 0x01, 0xFF, 0x7F, 0x81, 0x00};
    CHECK(pn532_frame_parse(error, sizeof(error), NULL, NULL) == Pn532FrameError);
}

static void test_targets(void) {
    /* InListPassiveTarget answer for a MIFARE Classic 1K (UM0701 7.3.5) */
    const uint8_t classic[] = {0x01, 0x01, 0x00, 0x04, 0x08, 0x04, 0x92, 0x2E, 0x58, 0x32};
    Pn532TargetA a;
    CHECK(pn532_parse_target_a(classic, sizeof(classic), &a));
    CHECK(a.tg == 1 && a.atqa[0] == 0x00 && a.atqa[1] == 0x04 && a.sak == 0x08);
    CHECK(a.uid_length == 4 && a.uid[0] == 0x92 && a.uid[3] == 0x32 && a.ats_length == 0);

    /* A DESFire: 7-byte UID, then the ATS from TL */
    const uint8_t desfire[] = {0x01, 0x01, 0x03, 0x44, 0x20, 0x07, 0x04, 0x45, 0x32, 0x5A, 0x4C,
                               0x2C, 0x80, 0x06, 0x75, 0x77, 0x81, 0x02, 0x80};
    CHECK(pn532_parse_target_a(desfire, sizeof(desfire), &a));
    CHECK(a.uid_length == 7 && a.sak == 0x20 && a.ats_length == 6 && a.ats[0] == 0x06 && a.ats[5] == 0x80);

    const uint8_t none[] = {0x00};
    CHECK(!pn532_parse_target_a(none, sizeof(none), &a));
    const uint8_t short_uid[] = {0x01, 0x01, 0x00, 0x04, 0x08, 0x07, 0x01, 0x02};
    CHECK(!pn532_parse_target_a(short_uid, sizeof(short_uid), &a));

    /* Type B: ATQB then ATTRIB_RES */
    const uint8_t type_b[] = {0x01, 0x01, 0x50, 0x12, 0x34, 0x56, 0x78, 0x00, 0x00,
                              0x00, 0x00, 0x80, 0x81, 0x71, 0x01, 0x00};
    Pn532TargetB b;
    CHECK(pn532_parse_target_b(type_b, sizeof(type_b), &b));
    CHECK(b.atqb[1] == 0x12 && b.atqb[4] == 0x78 && b.attrib_res_length == 1);

    /* FeliCa: POL_RES with the system code */
    const uint8_t felica[] = {0x01, 0x01, 0x14, 0x01, 0x01, 0x2E, 0x3D, 0x4C, 0x5B, 0x6A, 0x79, 0x88,
                              0x01, 0x20, 0x22, 0x04, 0x27, 0x67, 0x4D, 0xFF, 0x88, 0xB4};
    Pn532TargetF f;
    CHECK(pn532_parse_target_f(felica, sizeof(felica), &f));
    CHECK(f.idm[0] == 0x01 && f.idm[7] == 0x88 && f.pmm[0] == 0x01 && f.has_system_code && f.system_code[0] == 0x88);

    /* Timeout codes (UM0701 table 7) */
    CHECK(pn532_timeout_code(100) == 0x01);
    CHECK(pn532_timeout_code(101) == 0x02);
    CHECK(pn532_timeout_code(100000) == 0x0B);
    CHECK(pn532_timeout_code(10000000) == 0x10);
}

static void test_parity(void) {
    const uint8_t data[3] = {0x93, 0x20, 0xFF};
    const uint8_t parity[3] = {1, 0, 1};
    uint8_t wrapped[8] = {0};
    const size_t bits = pn532_wrap_parity(data, parity, 3, wrapped);
    CHECK(bits == 27);
    /* 0x93 then its parity bit 1: bits 0..8 = 1100 1001 1 */
    CHECK(wrapped[0] == 0x93);
    CHECK((wrapped[1] & 0x01) == 0x01);
    uint8_t back[3];
    uint8_t back_parity[3];
    CHECK(pn532_unwrap_parity(wrapped, bits, back, back_parity) == 3);
    CHECK(memcmp(back, data, 3) == 0 && memcmp(back_parity, parity, 3) == 0);
}

static Pn532 sim_driver(Pn532Sim* sim) {
    Pn532 nfc = {.write = pn532_sim_write, .read = pn532_sim_read, .delay_ms = sleep_ms, .bus = sim};
    return nfc;
}

static void test_simulated_chip(void) {
    Pn532Sim* sim = pn532_sim_alloc();
    const Pn532 nfc = sim_driver(sim);

    Pn532Version version;
    CHECK(pn532_get_firmware_version(&nfc, &version));
    CHECK(version.ic == 0x32 && version.version == 1 && version.revision == 6);
    CHECK(pn532_sam_configuration(&nfc));

    /* No card: the command is aborted after the timeout. */
    Pn532TargetA a;
    CHECK(!pn532_read_passive_target_a(&nfc, &a, 20));
    CHECK(pn532_get_firmware_version(&nfc, &version)); /* the chip still answers */

    /* An NTAG215 */
    const uint8_t uid7[7] = {0x04, 0xA2, 0x5B, 0x1C, 0x7F, 0x61, 0x80};
    Pn532SimCard card;
    pn532_sim_card_ntag215(&card, uid7);
    pn532_sim_set_card(sim, &card);
    CHECK(pn532_read_passive_target_a(&nfc, &a, 100));
    CHECK(a.uid_length == 7 && memcmp(a.uid, uid7, 7) == 0 && a.atqa[1] == 0x44 && a.sak == 0x00);
    uint8_t block[16];
    CHECK(pn532_mifare_read(&nfc, a.tg, 3, block) == PN532_ERROR_NONE);
    CHECK(block[0] == 0xE1 && block[1] == 0x10 && block[4] == 0x03);
    const uint8_t page[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    CHECK(pn532_mifare_write_page(&nfc, a.tg, 10, page) == PN532_ERROR_NONE);
    CHECK(pn532_mifare_read(&nfc, a.tg, 10, block) == PN532_ERROR_NONE && memcmp(block, page, 4) == 0);

    /* GET_VERSION through InCommunicateThru, CRC by the host */
    CHECK(pn532_set_crc(&nfc, false));
    uint8_t reg = 0xFF;
    CHECK(pn532_read_register(&nfc, PN532_REG_CIU_TX_MODE, &reg) && (reg & PN532_CIU_CRC_ENABLE) == 0);
    const uint8_t get_version[] = {0x60, 0xF8, 0x32}; /* with CRC_A */
    uint8_t rx[64];
    size_t rx_length = 0;
    CHECK(pn532_in_communicate_thru(&nfc, get_version, sizeof(get_version), rx, sizeof(rx), &rx_length, 100) ==
          PN532_ERROR_NONE);
    CHECK(rx_length == 10 && rx[0] == 0x00 && rx[1] == 0x04 && rx[6] == 0x11);
    const uint8_t bad_crc[] = {0x60, 0x00, 0x00};
    CHECK(pn532_in_communicate_thru(&nfc, bad_crc, sizeof(bad_crc), rx, sizeof(rx), &rx_length, 100) ==
          PN532_ERROR_TIMEOUT);

    /* HLTA, then REQA (7 bits) is ignored and WUPA wakes it up */
    const uint8_t halt[] = {0x50, 0x00, 0x57, 0xCD};
    CHECK(pn532_in_communicate_thru(&nfc, halt, sizeof(halt), rx, sizeof(rx), &rx_length, 100) == PN532_ERROR_TIMEOUT);
    CHECK(pn532_set_tx_last_bits(&nfc, 7));
    const uint8_t reqa[] = {0x26};
    const uint8_t wupa[] = {0x52};
    CHECK(pn532_in_communicate_thru(&nfc, reqa, 1, rx, sizeof(rx), &rx_length, 100) == PN532_ERROR_TIMEOUT);
    CHECK(pn532_in_communicate_thru(&nfc, wupa, 1, rx, sizeof(rx), &rx_length, 100) == PN532_ERROR_NONE);
    CHECK(rx_length == 2 && rx[0] == 0x44 && rx[1] == 0x00);
    CHECK(pn532_set_tx_last_bits(&nfc, 0));

    /* A MIFARE Classic 1K with the default keys */
    const uint8_t uid4[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    pn532_sim_card_classic_1k(&card, uid4);
    pn532_sim_set_card(sim, &card);
    CHECK(pn532_read_passive_target_a(&nfc, &a, 100));
    CHECK(a.sak == 0x08 && a.atqa[1] == 0x04);
    const uint8_t key[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t wrong[6] = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5};
    CHECK(pn532_mifare_read(&nfc, a.tg, 4, block) != PN532_ERROR_NONE); /* not authenticated */
    CHECK(pn532_read_passive_target_a(&nfc, &a, 100));
    CHECK(pn532_mifare_auth(&nfc, a.tg, 4, false, wrong, a.uid) == PN532_ERROR_MIFARE_AUTH);
    CHECK(pn532_read_passive_target_a(&nfc, &a, 100));
    CHECK(pn532_mifare_auth(&nfc, a.tg, 4, false, key, a.uid) == PN532_ERROR_NONE);
    uint8_t data[16];
    for(int i = 0; i < 16; i++) data[i] = (uint8_t)i;
    CHECK(pn532_mifare_write(&nfc, a.tg, 5, data) == PN532_ERROR_NONE);
    CHECK(pn532_mifare_read(&nfc, a.tg, 5, block) == PN532_ERROR_NONE && memcmp(block, data, 16) == 0);
    CHECK(pn532_mifare_read(&nfc, a.tg, 7, block) == PN532_ERROR_NONE);
    CHECK(block[0] == 0x00 && block[6] == 0xFF && block[7] == 0x07 && block[10] == 0xFF); /* key A hidden */
    CHECK(pn532_sim_get_card(sim, &card) && card.memory[5 * 16 + 15] == 15);
    CHECK(pn532_in_release(&nfc, 0));

    /* ISO 14443-4: the ATS comes with the target, APDUs through InDataExchange */
    pn532_sim_card_iso14443_4a(&card, uid7);
    pn532_sim_set_card(sim, &card);
    CHECK(pn532_rf_field(&nfc, false) && pn532_rf_field(&nfc, true));
    CHECK(pn532_read_passive_target_a(&nfc, &a, 100));
    CHECK(a.sak == 0x20 && a.ats_length == 8 && a.ats[5] == 'F');
    const uint8_t select[] = {0x00, 0xA4, 0x04, 0x00, 0x07, 0xF0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x00};
    bool more = true;
    CHECK(pn532_in_data_exchange(&nfc, a.tg, select, sizeof(select), rx, sizeof(rx), &rx_length, &more, 200) ==
          PN532_ERROR_NONE);
    CHECK(rx_length == 2 && rx[0] == 0x90 && rx[1] == 0x00 && !more);

    /* Type B and FeliCa */
    const uint8_t pupi[4] = {0x12, 0x34, 0x56, 0x78};
    pn532_sim_card_iso14443_4b(&card, pupi);
    pn532_sim_set_card(sim, &card);
    Pn532TargetB b;
    CHECK(!pn532_read_passive_target_a(&nfc, &a, 20));
    CHECK(pn532_read_passive_target_b(&nfc, 0x00, &b, 100) && b.atqb[1] == 0x12);
    const uint8_t idm[8] = {0x01, 0x2E, 0x3D, 0x4C, 0x5B, 0x6A, 0x79, 0x88};
    pn532_sim_card_felica(&card, idm);
    pn532_sim_set_card(sim, &card);
    Pn532TargetF f;
    CHECK(pn532_read_passive_target_f(&nfc, false, 0xFFFF, &f, 100) && memcmp(f.idm, idm, 8) == 0);

    /* Target mode: a reader selects an applet */
    pn532_sim_set_card(sim, NULL);
    const uint8_t* frames[] = {select};
    const size_t lengths[] = {sizeof(select)};
    pn532_sim_set_reader(sim, frames, lengths, 1);
    Pn532TargetConfig config = {.mode = PN532_TARGET_MODE_PASSIVE_ONLY | PN532_TARGET_MODE_PICC_ONLY};
    config.sens_res[0] = 0x00;
    config.sens_res[1] = 0x04;
    config.nfcid1t[0] = 0x12;
    config.sel_res = 0x20;
    uint8_t mode = 0;
    CHECK(pn532_tg_init_as_target(&nfc, &config, &mode, rx, sizeof(rx), &rx_length, 200));
    CHECK(mode == 0x08 && rx_length == 0);
    CHECK(pn532_tg_get_data(&nfc, rx, sizeof(rx), &rx_length, 200) == PN532_ERROR_NONE);
    CHECK(rx_length == sizeof(select) && rx[1] == 0xA4);
    const uint8_t ok[] = {0x90, 0x00};
    CHECK(pn532_tg_set_data(&nfc, ok, sizeof(ok)) == PN532_ERROR_NONE);
    CHECK(pn532_tg_get_data(&nfc, rx, sizeof(rx), &rx_length, 200) == PN532_ERROR_RELEASED);
    CHECK(pn532_sim_get_reader_answer(sim, 0, rx, sizeof(rx)) == 2 && rx[0] == 0x90);
    uint8_t command[64];
    const size_t command_length = pn532_sim_get_target_command(sim, command, sizeof(command));
    CHECK(command_length == 38 && command[0] == 0x8C && command[1] == 0x05 && command[3] == 0x04 &&
          command[4] == 0x12 && command[7] == 0x20);

    pn532_sim_free(sim);
}

int main(void) {
    test_frames();
    test_targets();
    test_parity();
    test_simulated_chip();
    printf("pn532: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

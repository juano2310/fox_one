#include "cc1101.h"

#define CC1101_READ 0x80
#define CC1101_BURST 0x40

bool cc1101_strobe(const Cc1101* radio, uint8_t strobe) {
    uint8_t tx[1] = {strobe};
    uint8_t rx[1] = {0};
    return radio->transfer(radio->bus, tx, rx, sizeof(tx));
}

bool cc1101_write_reg(const Cc1101* radio, uint8_t reg, uint8_t value) {
    uint8_t tx[2] = {reg, value};
    uint8_t rx[2] = {0};
    return radio->transfer(radio->bus, tx, rx, sizeof(tx));
}

bool cc1101_read_reg(const Cc1101* radio, uint8_t reg, uint8_t* value) {
    uint8_t tx[2] = {(uint8_t)(reg | CC1101_READ), 0};
    uint8_t rx[2] = {0};
    if(!radio->transfer(radio->bus, tx, rx, sizeof(tx))) {
        return false;
    }
    *value = rx[1];
    return true;
}

bool cc1101_read_status(const Cc1101* radio, uint8_t reg, uint8_t* value) {
    /* Status registers share addresses with the strobes; the burst bit selects the register. */
    uint8_t tx[2] = {(uint8_t)(reg | CC1101_READ | CC1101_BURST), 0};
    uint8_t rx[2] = {0};
    if(!radio->transfer(radio->bus, tx, rx, sizeof(tx))) {
        return false;
    }
    *value = rx[1];
    return true;
}

bool cc1101_probe(const Cc1101* radio, uint8_t* partnum, uint8_t* version) {
    if(!cc1101_strobe(radio, CC1101_STROBE_SRES)) {
        return false;
    }
    /* The chip needs a moment after reset; a few NOPs give it that without a timer. */
    for(int i = 0; i < 8; i++) {
        cc1101_strobe(radio, CC1101_STROBE_SNOP);
    }
    uint8_t part = 0xFF;
    uint8_t ver = 0xFF;
    if(!cc1101_read_status(radio, CC1101_STATUS_PARTNUM, &part) ||
       !cc1101_read_status(radio, CC1101_STATUS_VERSION, &ver)) {
        return false;
    }
    if(partnum) *partnum = part;
    if(version) *version = ver;
    /* A floating or grounded MISO reads all ones or all zeros. */
    return ver != 0x00 && ver != 0xFF;
}

uint32_t cc1101_set_frequency(const Cc1101* radio, uint32_t frequency_hz) {
    /* FREQ = f * 2^16 / f_xosc */
    const uint64_t word = (((uint64_t)frequency_hz << 16) + radio->crystal_hz / 2) / radio->crystal_hz;
    cc1101_write_reg(radio, CC1101_REG_FREQ2, (uint8_t)((word >> 16) & 0xFF));
    cc1101_write_reg(radio, CC1101_REG_FREQ1, (uint8_t)((word >> 8) & 0xFF));
    cc1101_write_reg(radio, CC1101_REG_FREQ0, (uint8_t)(word & 0xFF));
    return (uint32_t)((word * radio->crystal_hz) >> 16);
}

int16_t cc1101_rssi_to_dbm(uint8_t raw) {
    const int16_t value = (raw >= 128) ? (int16_t)raw - 256 : (int16_t)raw;
    return (int16_t)(value / 2 - 74);
}

bool cc1101_load_ook_async(const Cc1101* radio) {
    static const uint8_t registers[][2] = {
        {CC1101_REG_IOCFG0, CC1101_IOCFG_SERIAL_DATA},
        {CC1101_REG_FIFOTHR, 0x07},
        {CC1101_REG_PKTCTRL0, 0x32}, /* asynchronous serial, no packet handling */
        {CC1101_REG_FSCTRL1, 0x06},
        {CC1101_REG_MDMCFG0, 0x00},
        {CC1101_REG_MDMCFG1, 0x00},
        {CC1101_REG_MDMCFG2, 0x30}, /* ASK/OOK, no sync word */
        {CC1101_REG_MDMCFG3, 0x32},
        {CC1101_REG_MDMCFG4, 0x17}, /* 650 kHz receive filter */
        {CC1101_REG_MCSM0, 0x18}, /* calibrate when leaving idle */
        {CC1101_REG_FOCCFG, 0x18},
        {CC1101_REG_AGCCTRL0, 0x91},
        {CC1101_REG_AGCCTRL1, 0x00},
        {CC1101_REG_AGCCTRL2, 0x07},
        {CC1101_REG_WORCTRL, 0xFB},
        {CC1101_REG_FREND0, 0x11}, /* "on" uses PATABLE[1] */
        {CC1101_REG_FREND1, 0xB6},
    };
    for(size_t i = 0; i < sizeof(registers) / sizeof(registers[0]); i++) {
        if(!cc1101_write_reg(radio, registers[i][0], registers[i][1])) {
            return false;
        }
    }
    return true;
}

bool cc1101_set_pa_table(const Cc1101* radio, const uint8_t table[8]) {
    uint8_t tx[9] = {CC1101_REG_PATABLE | CC1101_BURST};
    uint8_t rx[9] = {0};
    for(int i = 0; i < 8; i++) {
        tx[i + 1] = table[i];
    }
    return radio->transfer(radio->bus, tx, rx, sizeof(tx));
}

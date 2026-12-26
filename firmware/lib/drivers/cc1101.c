#include "cc1101.h"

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

bool cc1101_write_burst(const Cc1101* radio, uint8_t reg, const uint8_t* data, size_t size) {
    if(size == 0 || size > CC1101_FIFO_SIZE) {
        return false;
    }
    uint8_t tx[1 + CC1101_FIFO_SIZE];
    uint8_t rx[1 + CC1101_FIFO_SIZE];
    tx[0] = (uint8_t)(reg | CC1101_BURST);
    for(size_t i = 0; i < size; i++) {
        tx[1 + i] = data[i];
    }
    return radio->transfer(radio->bus, tx, rx, 1 + size);
}

bool cc1101_read_burst(const Cc1101* radio, uint8_t reg, uint8_t* data, size_t size) {
    if(size == 0 || size > CC1101_FIFO_SIZE) {
        return false;
    }
    uint8_t tx[1 + CC1101_FIFO_SIZE] = {0};
    uint8_t rx[1 + CC1101_FIFO_SIZE] = {0};
    tx[0] = (uint8_t)(reg | CC1101_READ | CC1101_BURST);
    if(!radio->transfer(radio->bus, tx, rx, 1 + size)) {
        return false;
    }
    for(size_t i = 0; i < size; i++) {
        data[i] = rx[1 + i];
    }
    return true;
}

bool cc1101_reset(const Cc1101* radio) {
    if(!cc1101_strobe(radio, CC1101_STROBE_SRES)) {
        return false;
    }
    /* The chip needs a moment after reset; a few NOPs give it that without a timer. */
    for(int i = 0; i < 8; i++) {
        cc1101_strobe(radio, CC1101_STROBE_SNOP);
    }
    return true;
}

bool cc1101_probe(const Cc1101* radio, uint8_t* partnum, uint8_t* version) {
    if(!cc1101_reset(radio)) {
        return false;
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

uint8_t cc1101_get_marcstate(const Cc1101* radio) {
    uint8_t value = 0xFF;
    if(!cc1101_read_status(radio, CC1101_STATUS_MARCSTATE, &value)) {
        return 0xFF;
    }
    return value & 0x1F;
}

uint32_t cc1101_set_frequency(const Cc1101* radio, uint32_t frequency_hz) {
    /* FREQ = f * 2^16 / f_xosc */
    const uint64_t word = (((uint64_t)frequency_hz << 16) + radio->crystal_hz / 2) / radio->crystal_hz;
    cc1101_write_reg(radio, CC1101_FREQ2, (uint8_t)((word >> 16) & 0xFF));
    cc1101_write_reg(radio, CC1101_FREQ1, (uint8_t)((word >> 8) & 0xFF));
    cc1101_write_reg(radio, CC1101_FREQ0, (uint8_t)(word & 0xFF));
    return (uint32_t)((word * radio->crystal_hz) >> 16);
}

int16_t cc1101_rssi_to_dbm(uint8_t raw) {
    const int16_t value = (raw >= 128) ? (int16_t)raw - 256 : (int16_t)raw;
    return (int16_t)(value / 2 - 74);
}

float cc1101_rssi_to_dbm_float(uint8_t raw) {
    const float value = (raw >= 128) ? (float)raw - 256.0f : (float)raw;
    return value / 2.0f - 74.0f;
}

size_t cc1101_preset_register_count(const uint8_t* preset) {
    size_t count = 0;
    while(preset[count * 2] != 0) {
        count++;
    }
    return count;
}

const uint8_t* cc1101_preset_pa_table(const uint8_t* preset) {
    /* Past the pairs and the 0, 0 that ends them. */
    return preset + cc1101_preset_register_count(preset) * 2 + 2;
}

bool cc1101_load_registers(const Cc1101* radio, const uint8_t* pairs) {
    for(size_t i = 0; pairs[i] != 0; i += 2) {
        if(!cc1101_write_reg(radio, pairs[i], pairs[i + 1])) {
            return false;
        }
    }
    return true;
}

bool cc1101_load_preset(const Cc1101* radio, const uint8_t* preset) {
    return cc1101_load_registers(radio, preset) && cc1101_set_pa_table(radio, cc1101_preset_pa_table(preset));
}

bool cc1101_load_ook_async(const Cc1101* radio) {
    static const uint8_t registers[] = {
        CC1101_IOCFG0,   CC1101IocfgSerialDataOutput,
        CC1101_FIFOTHR,  0x07,
        CC1101_PKTCTRL0, 0x32, /* asynchronous serial, no packet handling */
        CC1101_FSCTRL1,  0x06,
        CC1101_MDMCFG0,  0x00,
        CC1101_MDMCFG1,  0x00,
        CC1101_MDMCFG2,  0x30, /* ASK/OOK, no sync word */
        CC1101_MDMCFG3,  0x32,
        CC1101_MDMCFG4,  0x17, /* 650 kHz receive filter */
        CC1101_MCSM0,    0x18, /* calibrate when leaving idle */
        CC1101_FOCCFG,   0x18,
        CC1101_AGCCTRL0, 0x91,
        CC1101_AGCCTRL1, 0x00,
        CC1101_AGCCTRL2, 0x07,
        CC1101_WORCTRL,  0xFB,
        CC1101_FREND0,   0x11, /* "on" uses PATABLE[1] */
        CC1101_FREND1,   0xB6,
        0,               0,
    };
    return cc1101_load_registers(radio, registers);
}

bool cc1101_set_pa_table(const Cc1101* radio, const uint8_t table[8]) {
    return cc1101_write_burst(radio, CC1101_PATABLE, table, 8);
}

bool cc1101_flush_rx(const Cc1101* radio) {
    return cc1101_strobe(radio, CC1101_STROBE_SFRX);
}

bool cc1101_flush_tx(const Cc1101* radio) {
    return cc1101_strobe(radio, CC1101_STROBE_SFTX);
}

bool cc1101_write_packet(const Cc1101* radio, const uint8_t* data, uint8_t size) {
    if(size == 0 || size > CC1101_FIFO_SIZE - 1) {
        return false;
    }
    uint8_t frame[CC1101_FIFO_SIZE];
    frame[0] = size;
    for(uint8_t i = 0; i < size; i++) {
        frame[1 + i] = data[i];
    }
    return cc1101_write_burst(radio, CC1101_FIFO, frame, (size_t)size + 1);
}

bool cc1101_read_packet(const Cc1101* radio, uint8_t* data, uint8_t* size) {
    /* Two transactions: one for the length byte, one for the payload. Ending
     * a burst read early is allowed; the FIFO pops only what was clocked out. */
    uint8_t length = 0;
    if(!cc1101_read_burst(radio, CC1101_FIFO, &length, 1)) {
        *size = 0;
        return false;
    }
    if(length > CC1101_FIFO_SIZE) {
        length = CC1101_FIFO_SIZE;
    }
    *size = length;
    if(length == 0) {
        return true;
    }
    return cc1101_read_burst(radio, CC1101_FIFO, data, length);
}

uint8_t cc1101_get_rx_bytes(const Cc1101* radio, bool* overflow) {
    uint8_t value = 0;
    cc1101_read_status(radio, CC1101_STATUS_RXBYTES, &value);
    if(overflow) {
        *overflow = (value & 0x80) != 0;
    }
    return value & 0x7F;
}

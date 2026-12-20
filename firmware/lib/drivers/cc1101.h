#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Register-level driver for the TI CC1101 (the radio inside the Ebyte E07
 * modules). The driver does not own a bus: the HAL passes in a function that
 * performs one chip-select-framed SPI transfer.
 */
typedef bool (*Cc1101Transfer)(void* bus, const uint8_t* tx, uint8_t* rx, size_t length);

typedef struct {
    Cc1101Transfer transfer;
    void* bus;
    uint32_t crystal_hz; /* 26 MHz on the E07 modules */
} Cc1101;

/* Command strobes */
#define CC1101_STROBE_SRES 0x30
#define CC1101_STROBE_SCAL 0x33
#define CC1101_STROBE_SRX 0x34
#define CC1101_STROBE_STX 0x35
#define CC1101_STROBE_SIDLE 0x36
#define CC1101_STROBE_SPWD 0x39
#define CC1101_STROBE_SNOP 0x3D

/* Configuration registers used so far */
#define CC1101_REG_FREQ2 0x0D
#define CC1101_REG_FREQ1 0x0E
#define CC1101_REG_FREQ0 0x0F
#define CC1101_REG_IOCFG0 0x02
#define CC1101_REG_FIFOTHR 0x03
#define CC1101_REG_PKTCTRL0 0x08
#define CC1101_REG_FSCTRL1 0x0B
#define CC1101_REG_MDMCFG4 0x10
#define CC1101_REG_MDMCFG3 0x11
#define CC1101_REG_MDMCFG2 0x12
#define CC1101_REG_MDMCFG1 0x13
#define CC1101_REG_MDMCFG0 0x14
#define CC1101_REG_MCSM0 0x18
#define CC1101_REG_FOCCFG 0x19
#define CC1101_REG_AGCCTRL2 0x1B
#define CC1101_REG_AGCCTRL1 0x1C
#define CC1101_REG_AGCCTRL0 0x1D
#define CC1101_REG_WORCTRL 0x20
#define CC1101_REG_FREND1 0x21
#define CC1101_REG_FREND0 0x22
#define CC1101_REG_PATABLE 0x3E

/* GDO0 functions */
#define CC1101_IOCFG_SERIAL_DATA 0x0D /* the demodulated bit stream, unclocked */
#define CC1101_IOCFG_HIGH_Z 0x2E

/* Status registers (read with the burst bit) */
#define CC1101_STATUS_PARTNUM 0x30
#define CC1101_STATUS_VERSION 0x31
#define CC1101_STATUS_RSSI 0x34
#define CC1101_STATUS_MARCSTATE 0x35

bool cc1101_strobe(const Cc1101* radio, uint8_t strobe);
bool cc1101_write_reg(const Cc1101* radio, uint8_t reg, uint8_t value);
bool cc1101_read_reg(const Cc1101* radio, uint8_t reg, uint8_t* value);
bool cc1101_read_status(const Cc1101* radio, uint8_t reg, uint8_t* value);

/** Reset the chip and read its part number and version. A missing chip reads 0x00 or 0xFF. */
bool cc1101_probe(const Cc1101* radio, uint8_t* partnum, uint8_t* version);

/** Program the carrier frequency. The radio must be idle. Returns the frequency actually set. */
uint32_t cc1101_set_frequency(const Cc1101* radio, uint32_t frequency_hz);

/**
 * On/off keying, 650 kHz receive bandwidth, asynchronous: the radio is a plain
 * demodulator (receive) or keyed carrier (transmit) on GDO0, and the timing is
 * the host's business. The same settings as Flipper's Ook650Async preset.
 */
bool cc1101_load_ook_async(const Cc1101* radio);
/** The output power table. For OOK, table[0] is "off" and table[1] is "on". */
bool cc1101_set_pa_table(const Cc1101* radio, const uint8_t table[8]);

/** Convert the RSSI status register to dBm (CC1101 datasheet, section 17.3). */
int16_t cc1101_rssi_to_dbm(uint8_t raw);

#ifdef __cplusplus
}
#endif

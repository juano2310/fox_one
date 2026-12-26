#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cc1101_regs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Register-level driver for the TI CC1101 (the radio inside the Ebyte E07
 * modules). The driver does not own a bus: the HAL passes in a function that
 * performs one chip-select-framed SPI transfer. Nothing here waits; where the
 * chip needs time (calibration, state changes) the HAL polls
 * cc1101_get_marcstate() with its own delays.
 */
typedef bool (*Cc1101Transfer)(void* bus, const uint8_t* tx, uint8_t* rx, size_t length);

typedef struct {
    Cc1101Transfer transfer;
    void* bus;
    uint32_t crystal_hz; /* 26 MHz on the E07 modules */
} Cc1101;

/* The names this driver used before cc1101_regs.h */
#define CC1101_REG_IOCFG0 CC1101_IOCFG0
#define CC1101_REG_FIFOTHR CC1101_FIFOTHR
#define CC1101_REG_PKTCTRL0 CC1101_PKTCTRL0
#define CC1101_REG_FSCTRL1 CC1101_FSCTRL1
#define CC1101_REG_FREQ2 CC1101_FREQ2
#define CC1101_REG_FREQ1 CC1101_FREQ1
#define CC1101_REG_FREQ0 CC1101_FREQ0
#define CC1101_REG_MDMCFG4 CC1101_MDMCFG4
#define CC1101_REG_MDMCFG3 CC1101_MDMCFG3
#define CC1101_REG_MDMCFG2 CC1101_MDMCFG2
#define CC1101_REG_MDMCFG1 CC1101_MDMCFG1
#define CC1101_REG_MDMCFG0 CC1101_MDMCFG0
#define CC1101_REG_MCSM0 CC1101_MCSM0
#define CC1101_REG_FOCCFG CC1101_FOCCFG
#define CC1101_REG_AGCCTRL2 CC1101_AGCCTRL2
#define CC1101_REG_AGCCTRL1 CC1101_AGCCTRL1
#define CC1101_REG_AGCCTRL0 CC1101_AGCCTRL0
#define CC1101_REG_WORCTRL CC1101_WORCTRL
#define CC1101_REG_FREND1 CC1101_FREND1
#define CC1101_REG_FREND0 CC1101_FREND0
#define CC1101_REG_PATABLE CC1101_PATABLE

#define CC1101_IOCFG_SERIAL_DATA CC1101IocfgSerialDataOutput /* the demodulated bit stream, unclocked */
#define CC1101_IOCFG_HIGH_Z CC1101IocfgHighImpedance

/* MARCSTATE values (status register 0x35, bits 4..0) */
#define CC1101_MARCSTATE_SLEEP 0x00
#define CC1101_MARCSTATE_IDLE 0x01
#define CC1101_MARCSTATE_RX 0x0D
#define CC1101_MARCSTATE_TX 0x13
#define CC1101_MARCSTATE_RXFIFO_OVERFLOW 0x11
#define CC1101_MARCSTATE_TXFIFO_UNDERFLOW 0x16

/* The FIFOs hold 64 bytes. A packet in variable length mode is a length byte
 * and at most 61 bytes when the two status bytes are appended (Flipper's
 * write_packet does not check this; neither does this driver). */
#define CC1101_FIFO_SIZE 64

bool cc1101_strobe(const Cc1101* radio, uint8_t strobe);
bool cc1101_write_reg(const Cc1101* radio, uint8_t reg, uint8_t value);
bool cc1101_read_reg(const Cc1101* radio, uint8_t reg, uint8_t* value);
bool cc1101_read_status(const Cc1101* radio, uint8_t reg, uint8_t* value);
/** Burst access: `size` bytes starting at `reg` (or to/from the FIFO or PATABLE). At most 64. */
bool cc1101_write_burst(const Cc1101* radio, uint8_t reg, const uint8_t* data, size_t size);
bool cc1101_read_burst(const Cc1101* radio, uint8_t reg, uint8_t* data, size_t size);

/** Reset the chip and read its part number and version. A missing chip reads 0x00 or 0xFF. */
bool cc1101_probe(const Cc1101* radio, uint8_t* partnum, uint8_t* version);
/** SRES. The registers go back to their reset values; the PATABLE is cleared. */
bool cc1101_reset(const Cc1101* radio);
/** MARCSTATE, 0xFF if the bus failed. */
uint8_t cc1101_get_marcstate(const Cc1101* radio);

/** Program the carrier frequency. The radio must be idle. Returns the frequency actually set. */
uint32_t cc1101_set_frequency(const Cc1101* radio, uint32_t frequency_hz);

/**
 * Presets in Flipper's format: register/value pairs, then a 0, 0 terminator,
 * then the 8-byte PATABLE. A register address of 0 ends the list, so IOCFG2
 * cannot be set from a preset (the same as on a Flipper).
 */
size_t cc1101_preset_register_count(const uint8_t* preset);
const uint8_t* cc1101_preset_pa_table(const uint8_t* preset);
/** Write the register/value pairs (up to the terminator). */
bool cc1101_load_registers(const Cc1101* radio, const uint8_t* pairs);
/** Registers, then the PATABLE. */
bool cc1101_load_preset(const Cc1101* radio, const uint8_t* preset);

/**
 * On/off keying, 650 kHz receive bandwidth, asynchronous: the radio is a plain
 * demodulator (receive) or keyed carrier (transmit) on GDO0, and the timing is
 * the host's business. Flipper's Ook650Async preset.
 */
bool cc1101_load_ook_async(const Cc1101* radio);
/** The output power table. For OOK, table[0] is "off" and table[1] is "on". */
bool cc1101_set_pa_table(const Cc1101* radio, const uint8_t table[8]);

/* Packet mode (the FIFO). */
bool cc1101_flush_rx(const Cc1101* radio);
bool cc1101_flush_tx(const Cc1101* radio);
/** Queue a variable-length packet: the length byte, then `size` bytes. */
bool cc1101_write_packet(const Cc1101* radio, const uint8_t* data, uint8_t size);
/**
 * Read a variable-length packet: the length byte (capped at 64), then that
 * many bytes, as Flipper's cc1101_read_fifo does. Appended status bytes, if
 * any, stay in the FIFO.
 */
bool cc1101_read_packet(const Cc1101* radio, uint8_t* data, uint8_t* size);
/** Bytes waiting in the RX FIFO (bits 6..0 of RXBYTES); `overflow` is bit 7. */
uint8_t cc1101_get_rx_bytes(const Cc1101* radio, bool* overflow);

/** Convert the RSSI status register to dBm (CC1101 datasheet, section 17.3). */
int16_t cc1101_rssi_to_dbm(uint8_t raw);
/** The same in Flipper's float form, with the half-dB step kept. */
float cc1101_rssi_to_dbm_float(uint8_t raw);

#ifdef __cplusplus
}
#endif

#include "cc1101_configs.h"

#include <stddef.h>
#include <string.h>

#include <drivers/cc1101_regs.h>

/* Register values are Flipper's (lib/subghz/devices/cc1101_configs.c), so a
 * signal captured on one device decodes on the other. Notes give the meaning
 * per the CC1101 datasheet, with a 26 MHz crystal. */

/* OOK PATABLE: index 0 is "carrier off", index 1 is "on" (FREND0 = 0x11).
 * 0xC0 is the highest setting, about +10 dBm. */
#define OOK_PATABLE 0x00, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
/* FSK PATABLE: one level (FREND0 = 0x10). */
#define FSK_PATABLE 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00

const uint8_t subghz_device_cc1101_preset_ook_270khz_async_regs[] = {
    CC1101_IOCFG0,   0x0D, /* GDO0: asynchronous serial data */
    CC1101_FIFOTHR,  0x47, /* ADC retention */
    CC1101_PKTCTRL0, 0x32, /* asynchronous serial mode, infinite length */
    CC1101_FSCTRL1,  0x06, /* IF 152 kHz */
    CC1101_MDMCFG0,  0x00,
    CC1101_MDMCFG1,  0x00,
    CC1101_MDMCFG2,  0x30, /* ASK/OOK, no preamble or sync word */
    CC1101_MDMCFG3,  0x32,
    CC1101_MDMCFG4,  0x67, /* receive bandwidth 270 kHz */
    CC1101_MCSM0,    0x18, /* calibrate when leaving IDLE */
    CC1101_FOCCFG,   0x18,
    CC1101_AGCCTRL0, 0x40,
    CC1101_AGCCTRL1, 0x00,
    CC1101_AGCCTRL2, 0x03, /* target amplitude 24 dB */
    CC1101_WORCTRL,  0xFB,
    CC1101_FREND0,   0x11, /* OOK "on" is PATABLE[1] */
    CC1101_FREND1,   0xB6,
    0,               0,
    OOK_PATABLE,
};

const uint8_t subghz_device_cc1101_preset_ook_650khz_async_regs[] = {
    CC1101_IOCFG0,   0x0D,
    CC1101_FIFOTHR,  0x07,
    CC1101_PKTCTRL0, 0x32,
    CC1101_FSCTRL1,  0x06,
    CC1101_MDMCFG0,  0x00,
    CC1101_MDMCFG1,  0x00,
    CC1101_MDMCFG2,  0x30,
    CC1101_MDMCFG3,  0x32,
    CC1101_MDMCFG4,  0x17, /* receive bandwidth 650 kHz */
    CC1101_MCSM0,    0x18,
    CC1101_FOCCFG,   0x18,
    CC1101_AGCCTRL0, 0x91,
    CC1101_AGCCTRL1, 0x00,
    CC1101_AGCCTRL2, 0x07, /* target amplitude 42 dB, for wide filters */
    CC1101_WORCTRL,  0xFB,
    CC1101_FREND0,   0x11,
    CC1101_FREND1,   0xB6,
    0,               0,
    OOK_PATABLE,
};

/* The three 2-FSK presets differ only in deviation. */
#define FSK_ASYNC_REGS(deviatn)                                                          \
    CC1101_IOCFG0, 0x0D, CC1101_FSCTRL1, 0x06, CC1101_PKTCTRL0, 0x32, CC1101_PKTCTRL1,    \
        0x04, CC1101_MDMCFG0, 0x00, CC1101_MDMCFG1, 0x02, CC1101_MDMCFG2, 0x04,           \
        CC1101_MDMCFG3, 0x83, CC1101_MDMCFG4, 0x67, CC1101_DEVIATN, (deviatn),            \
        CC1101_MCSM0, 0x18, CC1101_FOCCFG, 0x16, CC1101_AGCCTRL0, 0x91, CC1101_AGCCTRL1,  \
        0x00, CC1101_AGCCTRL2, 0x07, CC1101_WORCTRL, 0xFB, CC1101_FREND0, 0x10,           \
        CC1101_FREND1, 0x56, 0, 0

const uint8_t subghz_device_cc1101_preset_2fsk_dev2_38khz_async_regs[] = {
    FSK_ASYNC_REGS(0x04), /* deviation 2.380371 kHz */
    FSK_PATABLE,
};

const uint8_t subghz_device_cc1101_preset_2fsk_dev12khz_async_regs[] = {
    FSK_ASYNC_REGS(0x30), /* deviation about 12 kHz */
    FSK_PATABLE,
};

const uint8_t subghz_device_cc1101_preset_2fsk_dev47_6khz_async_regs[] = {
    FSK_ASYNC_REGS(0x47), /* deviation 47.60742 kHz */
    FSK_PATABLE,
};

/* The two packet presets: sync word 0x464C, variable length, CRC. GDO0
 * asserts on sync word and deasserts at the end of the packet. */
const uint8_t subghz_device_cc1101_preset_msk_99_97kb_async_regs[] = {
    CC1101_IOCFG0,   0x06,
    CC1101_FIFOTHR,  0x07,
    CC1101_SYNC1,    0x46,
    CC1101_SYNC0,    0x4C,
    CC1101_ADDR,     0x00,
    CC1101_PKTLEN,   0x00,
    CC1101_CHANNR,   0x00,
    CC1101_PKTCTRL0, 0x05, /* CRC on, variable length */
    CC1101_FSCTRL0,  0x23,
    CC1101_FSCTRL1,  0x06,
    CC1101_MDMCFG0,  0xF8,
    CC1101_MDMCFG1,  0x22,
    CC1101_MDMCFG2,  0x72, /* MSK, 16/16 sync bits */
    CC1101_MDMCFG3,  0xF8,
    CC1101_MDMCFG4,  0x5B, /* 99.97 kBaud */
    CC1101_DEVIATN,  0x47,
    CC1101_MCSM0,    0x18,
    CC1101_FOCCFG,   0x16,
    CC1101_AGCCTRL0, 0xB2,
    CC1101_AGCCTRL1, 0x00,
    CC1101_AGCCTRL2, 0xC7,
    CC1101_FREND0,   0x10,
    CC1101_FREND1,   0x56,
    CC1101_BSCFG,    0x1C,
    CC1101_FSTEST,   0x59,
    0,               0,
    FSK_PATABLE,
};

const uint8_t subghz_device_cc1101_preset_gfsk_9_99kb_async_regs[] = {
    CC1101_IOCFG0,   0x06,
    CC1101_FIFOTHR,  0x47,
    CC1101_PKTCTRL0, 0x05,
    CC1101_FSCTRL1,  0x06,
    CC1101_SYNC1,    0x46,
    CC1101_SYNC0,    0x4C,
    CC1101_ADDR,     0x00,
    CC1101_PKTLEN,   0x00,
    CC1101_MDMCFG4,  0xC8, /* 9.99 kBaud */
    CC1101_MDMCFG3,  0x93,
    CC1101_MDMCFG2,  0x12, /* GFSK, 16/16 sync bits */
    CC1101_DEVIATN,  0x34, /* deviation 19.042969 kHz */
    CC1101_MCSM0,    0x18,
    CC1101_FOCCFG,   0x16,
    CC1101_AGCCTRL2, 0x43,
    CC1101_AGCCTRL1, 0x40,
    CC1101_AGCCTRL0, 0x91,
    CC1101_WORCTRL,  0xFB,
    0,               0,
    FSK_PATABLE,
};

const uint8_t* subghz_device_cc1101_preset_regs(FuriHalSubGhzPreset preset) {
    switch(preset) {
    case FuriHalSubGhzPresetOok270Async:
        return subghz_device_cc1101_preset_ook_270khz_async_regs;
    case FuriHalSubGhzPresetOok650Async:
        return subghz_device_cc1101_preset_ook_650khz_async_regs;
    case FuriHalSubGhzPreset2FSKDev238Async:
        return subghz_device_cc1101_preset_2fsk_dev2_38khz_async_regs;
    case FuriHalSubGhzPreset2FSKDev12KAsync:
        return subghz_device_cc1101_preset_2fsk_dev12khz_async_regs;
    case FuriHalSubGhzPreset2FSKDev476Async:
        return subghz_device_cc1101_preset_2fsk_dev47_6khz_async_regs;
    case FuriHalSubGhzPresetMSK99_97KbAsync:
        return subghz_device_cc1101_preset_msk_99_97kb_async_regs;
    case FuriHalSubGhzPresetGFSK9_99KbAsync:
        return subghz_device_cc1101_preset_gfsk_9_99kb_async_regs;
    default:
        return NULL;
    }
}

FuriHalSubGhzPreset subghz_device_cc1101_preset_by_name(const char* name) {
    static const struct {
        const char* name;
        FuriHalSubGhzPreset preset;
    } names[] = {
        {"FuriHalSubGhzPresetOok270Async", FuriHalSubGhzPresetOok270Async},
        {"FuriHalSubGhzPresetOok650Async", FuriHalSubGhzPresetOok650Async},
        {"FuriHalSubGhzPreset2FSKDev238Async", FuriHalSubGhzPreset2FSKDev238Async},
        {"FuriHalSubGhzPreset2FSKDev12KAsync", FuriHalSubGhzPreset2FSKDev12KAsync},
        {"FuriHalSubGhzPreset2FSKDev476Async", FuriHalSubGhzPreset2FSKDev476Async},
        {"FuriHalSubGhzPresetMSK99_97KbAsync", FuriHalSubGhzPresetMSK99_97KbAsync},
        {"FuriHalSubGhzPresetGFSK9_99KbAsync", FuriHalSubGhzPresetGFSK9_99KbAsync},
    };
    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if(strcmp(names[i].name, name) == 0) {
            return names[i].preset;
        }
    }
    return FuriHalSubGhzPresetCustom;
}

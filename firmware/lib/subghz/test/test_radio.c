/* Host tests for the CC1101 driver, Flipper's presets and custom-preset
 * format, packet framing and the async TX shaper. Built and run by
 * `make -C targets/host unit`. */
#include <stdio.h>
#include <string.h>

#include <drivers/cc1101.h>
#include <subghz/devices/cc1101_configs.h>
#include <subghz/subghz_tx_shaper.h>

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

/* A pretend CC1101 on the other end of the SPI transfer: a register file,
 * the PATABLE, both FIFOs and the status registers it is asked about. */
typedef struct {
    uint8_t regs[0x2F];
    uint8_t pa_table[8];
    uint8_t tx_fifo[64];
    size_t tx_count;
    uint8_t rx_fifo[64];
    size_t rx_count;
    size_t rx_read;
    uint8_t lqi;
    uint8_t strobes[32];
    size_t strobe_count;
    size_t transfers;
    size_t register_writes;
} FakeRadio;

static bool fake_transfer(void* bus, const uint8_t* tx, uint8_t* rx, size_t length) {
    FakeRadio* radio = bus;
    radio->transfers++;
    const uint8_t header = tx[0];
    const bool read = header & CC1101_READ;
    const bool burst = header & CC1101_BURST;
    const uint8_t address = header & 0x3F;
    rx[0] = 0x0F; /* status byte: IDLE */
    if(length == 1 && address >= 0x30 && address <= 0x3D) {
        if(radio->strobe_count < sizeof(radio->strobes)) {
            radio->strobes[radio->strobe_count++] = address;
        }
        if(address == CC1101_STROBE_SFTX) radio->tx_count = 0;
        if(address == CC1101_STROBE_SFRX) radio->rx_count = radio->rx_read = 0;
        if(address == CC1101_STROBE_SRES) memset(radio->regs, 0, sizeof(radio->regs));
        return true;
    }
    if(address == CC1101_FIFO) {
        for(size_t i = 1; i < length; i++) {
            if(read) {
                rx[i] = radio->rx_read < radio->rx_count ? radio->rx_fifo[radio->rx_read++] : 0;
            } else if(radio->tx_count < sizeof(radio->tx_fifo)) {
                radio->tx_fifo[radio->tx_count++] = tx[i];
            }
        }
        return true;
    }
    if(address == CC1101_PATABLE) {
        for(size_t i = 1; i < length && i <= 8; i++) {
            if(read) {
                rx[i] = radio->pa_table[i - 1];
            } else {
                radio->pa_table[i - 1] = tx[i];
            }
        }
        return true;
    }
    if(read && burst && address >= 0x30) {
        switch(address) {
        case CC1101_STATUS_VERSION: rx[1] = 0x14; break;
        case CC1101_STATUS_RXBYTES: rx[1] = (uint8_t)(radio->rx_count - radio->rx_read); break;
        case CC1101_STATUS_LQI: rx[1] = radio->lqi; break;
        case CC1101_STATUS_MARCSTATE: rx[1] = CC1101_MARCSTATE_IDLE; break;
        default: rx[1] = 0;
        }
        return true;
    }
    for(size_t i = 1; i < length; i++) {
        const uint8_t reg = (uint8_t)(address + (burst ? i - 1 : 0));
        if(reg < sizeof(radio->regs)) {
            if(read) {
                rx[i] = radio->regs[reg];
            } else {
                radio->regs[reg] = tx[i];
                radio->register_writes++;
            }
        }
    }
    return true;
}

static void fake_init(FakeRadio* fake, Cc1101* radio) {
    memset(fake, 0, sizeof(*fake));
    radio->transfer = fake_transfer;
    radio->bus = fake;
    radio->crystal_hz = 26000000;
}

static void test_presets(void) {
    /* Every built-in preset is pairs, 0 0, then 8 PATABLE bytes; check the facts that matter. */
    const uint8_t* ook650 = subghz_device_cc1101_preset_ook_650khz_async_regs;
    CHECK(cc1101_preset_register_count(ook650) == 17);
    CHECK(ook650[0] == CC1101_IOCFG0 && ook650[1] == 0x0D);
    const uint8_t* pa = cc1101_preset_pa_table(ook650);
    CHECK(pa[0] == 0x00 && pa[1] == 0xC0);
    CHECK(cc1101_preset_register_count(subghz_device_cc1101_preset_ook_270khz_async_regs) == 17);
    CHECK(cc1101_preset_register_count(subghz_device_cc1101_preset_2fsk_dev2_38khz_async_regs) == 18);
    CHECK(cc1101_preset_register_count(subghz_device_cc1101_preset_msk_99_97kb_async_regs) == 25);
    CHECK(cc1101_preset_register_count(subghz_device_cc1101_preset_gfsk_9_99kb_async_regs) == 18);
    CHECK(cc1101_preset_pa_table(subghz_device_cc1101_preset_gfsk_9_99kb_async_regs)[0] == 0xC0);
    CHECK(subghz_device_cc1101_preset_regs(FuriHalSubGhzPresetOok650Async) == ook650);
    CHECK(subghz_device_cc1101_preset_regs(FuriHalSubGhzPresetCustom) == NULL);
    CHECK(subghz_device_cc1101_preset_by_name("FuriHalSubGhzPreset2FSKDev476Async") == FuriHalSubGhzPreset2FSKDev476Async);
    CHECK(subghz_device_cc1101_preset_by_name("Something else") == FuriHalSubGhzPresetCustom);
    /* The deviation is the only difference between the 2-FSK presets. */
    FakeRadio fake;
    Cc1101 radio;
    fake_init(&fake, &radio);
    CHECK(cc1101_load_preset(&radio, subghz_device_cc1101_preset_2fsk_dev47_6khz_async_regs));
    CHECK(fake.regs[CC1101_DEVIATN] == 0x47 && fake.regs[CC1101_MDMCFG2] == 0x04 && fake.regs[CC1101_FREND0] == 0x10);
    CHECK(fake.pa_table[0] == 0xC0 && fake.pa_table[1] == 0x00);

    /* A custom preset as apps write it (Flipper's format). */
    static const uint8_t custom[] = {
        CC1101_IOCFG0, 0x06, CC1101_PKTCTRL0, 0x05, CC1101_MDMCFG4, 0xC8, CC1101_DEVIATN, 0x34,
        0, 0,
        0xC0, 0, 0, 0, 0, 0, 0, 0x11,
    };
    fake_init(&fake, &radio);
    CHECK(cc1101_preset_register_count(custom) == 4);
    CHECK(cc1101_load_preset(&radio, custom));
    CHECK(fake.register_writes == 4);
    CHECK(fake.regs[CC1101_IOCFG0] == 0x06 && fake.regs[CC1101_PKTCTRL0] == 0x05 && fake.regs[CC1101_MDMCFG4] == 0xC8);
    CHECK(fake.pa_table[0] == 0xC0 && fake.pa_table[7] == 0x11);
    /* Registers only: the PATABLE is left alone. */
    fake_init(&fake, &radio);
    CHECK(cc1101_load_registers(&radio, custom));
    CHECK(fake.regs[CC1101_DEVIATN] == 0x34 && fake.pa_table[0] == 0);
}

static void test_frequency(void) {
    FakeRadio fake;
    Cc1101 radio;
    fake_init(&fake, &radio);
    const uint32_t real = cc1101_set_frequency(&radio, 433920000);
    /* 433.92 MHz * 2^16 / 26 MHz = 0x10B071 (rounded) */
    CHECK(fake.regs[CC1101_FREQ2] == 0x10 && fake.regs[CC1101_FREQ1] == 0xB0 && fake.regs[CC1101_FREQ0] == 0x71);
    CHECK(real > 433919000 && real < 433921000);
    CHECK(cc1101_rssi_to_dbm(0x80) == -138 && cc1101_rssi_to_dbm(0x00) == -74);
    CHECK(cc1101_rssi_to_dbm_float(0xFF) == -74.5f && cc1101_rssi_to_dbm_float(0x10) == -66.0f);
    uint8_t version = 0;
    CHECK(cc1101_probe(&radio, NULL, &version) && version == 0x14);
    CHECK(fake.strobes[0] == CC1101_STROBE_SRES);
    CHECK(cc1101_get_marcstate(&radio) == CC1101_MARCSTATE_IDLE);
}

static void test_packets(void) {
    FakeRadio fake;
    Cc1101 radio;
    fake_init(&fake, &radio);
    const uint8_t message[] = {'F', 'o', 'x', ' ', 'O', 'n', 'e'};
    CHECK(cc1101_flush_tx(&radio));
    CHECK(cc1101_write_packet(&radio, message, sizeof(message)));
    /* One burst: the length byte, then the payload. */
    CHECK(fake.tx_count == 1 + sizeof(message) && fake.tx_fifo[0] == sizeof(message));
    CHECK(memcmp(fake.tx_fifo + 1, message, sizeof(message)) == 0);
    CHECK(!cc1101_write_packet(&radio, message, 0));
    uint8_t big[64] = {0};
    CHECK(!cc1101_write_packet(&radio, big, 64)); /* the length byte would not fit */
    CHECK(cc1101_write_packet(&radio, big, 63));

    /* Receive: what was sent, plus the two appended status bytes. */
    memcpy(fake.rx_fifo, fake.tx_fifo, 1 + sizeof(message));
    fake.rx_fifo[1 + sizeof(message)] = 0x40; /* RSSI */
    fake.rx_fifo[2 + sizeof(message)] = 0x85; /* CRC OK, LQI 5 */
    fake.rx_count = 3 + sizeof(message);
    fake.rx_read = 0;
    bool overflow = true;
    CHECK(cc1101_get_rx_bytes(&radio, &overflow) == 3 + sizeof(message) && !overflow);
    uint8_t data[64] = {0};
    uint8_t size = 0;
    CHECK(cc1101_read_packet(&radio, data, &size));
    CHECK(size == sizeof(message) && memcmp(data, message, sizeof(message)) == 0);
    CHECK(cc1101_get_rx_bytes(&radio, NULL) == 2); /* the status bytes stay, as on a Flipper */
    CHECK(cc1101_flush_rx(&radio) && cc1101_get_rx_bytes(&radio, NULL) == 0);

    /* A corrupt length byte is capped at the FIFO size. */
    fake.rx_fifo[0] = 200;
    fake.rx_count = 64;
    fake.rx_read = 0;
    CHECK(cc1101_read_packet(&radio, data, &size) && size == 64);
}

/* ---- async TX shaper ---- */

typedef struct {
    const LevelDuration* values;
    size_t count;
    size_t next;
} Script;

static LevelDuration script_yield(void* context) {
    Script* script = context;
    return script->next < script->count ? script->values[script->next++] : level_duration_reset();
}

static size_t shape(const LevelDuration* values, size_t count, bool* levels, uint32_t* durations, size_t max) {
    Script script = {values, count, 0};
    SubGhzTxShaper shaper;
    subghz_tx_shaper_init(&shaper, script_yield, &script);
    size_t n = 0;
    while(n < max && subghz_tx_shaper_next(&shaper, &levels[n], &durations[n])) {
        n++;
    }
    return n;
}

static void test_tx_shaper(void) {
    bool levels[16];
    uint32_t durations[16];
    /* Leading lows are dropped, runs merge, the last high goes out before the end. */
    const LevelDuration simple[] = {
        level_duration_make(false, 100), level_duration_make(true, 300), level_duration_make(true, 200),
        level_duration_make(false, 400), level_duration_make(true, 150),
    };
    size_t n = shape(simple, 5, levels, durations, 16);
    CHECK(n == 3);
    CHECK(levels[0] && durations[0] == 500);
    CHECK(!levels[1] && durations[1] == 400);
    CHECK(levels[2] && durations[2] == 150);

    /* A trailing low is not sent: the carrier is off after the end anyway. */
    const LevelDuration trailing[] = {level_duration_make(true, 10), level_duration_make(false, 20)};
    n = shape(trailing, 2, levels, durations, 16);
    CHECK(n == 1 && levels[0] && durations[0] == 10);

    /* "wait" holds the level for the guard time, then flips it. */
    const LevelDuration waiting[] = {
        level_duration_make(true, 100), level_duration_wait(), level_duration_make(false, 50),
        level_duration_make(true, 70),
    };
    n = shape(waiting, 4, levels, durations, 16);
    CHECK(n == 3);
    CHECK(levels[0] && durations[0] == 100 + SUBGHZ_TX_SHAPER_GUARD_US);
    CHECK(!levels[1] && durations[1] == 50);
    CHECK(levels[2] && durations[2] == 70);

    /* Nothing but lows: nothing to send. */
    const LevelDuration quiet[] = {level_duration_make(false, 100)};
    CHECK(shape(quiet, 1, levels, durations, 16) == 0);

    /* Duty-cycle totals. */
    Script script = {simple, 5, 0};
    SubGhzTxShaper shaper;
    subghz_tx_shaper_init(&shaper, script_yield, &script);
    bool level;
    uint32_t duration;
    while(subghz_tx_shaper_next(&shaper, &level, &duration)) {
    }
    CHECK(shaper.high_us == 650 && shaper.low_us == 400);
    CHECK(!subghz_tx_shaper_next(&shaper, &level, &duration));
}

int main(void) {
    test_presets();
    test_frequency();
    test_packets();
    test_tx_shaper();
    printf("radio: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

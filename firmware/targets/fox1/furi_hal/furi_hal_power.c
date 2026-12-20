#include <furi.h>
#include <furi_hal_bus.h>
#include <furi_hal_power.h>

/* MAX17048 fuel gauge registers (all 16 bit, big endian) */
#define MAX17048_REG_VCELL 0x02 /* 78.125 uV per bit */
#define MAX17048_REG_SOC 0x04 /* 1/256 % per bit */
#define MAX17048_REG_CRATE 0x16 /* 0.208 %/h per bit, signed */

static bool gauge_read(uint8_t reg, uint16_t* value) {
    uint8_t raw[2] = {0};
    if(!furi_hal_i2c_trx(FuriHalI2cDeviceFuelGauge, &reg, 1, raw, sizeof(raw), 50)) {
        return false;
    }
    *value = (uint16_t)((raw[0] << 8) | raw[1]);
    return true;
}

bool furi_hal_power_get_info(FuriHalPowerInfo* info) {
    furi_check(info);
    uint16_t vcell = 0;
    uint16_t soc = 0;
    uint16_t crate = 0;
    info->gauge_present = false;
    info->percent = 0;
    info->millivolts = 0;
    info->charging = false;
    if(!gauge_read(MAX17048_REG_VCELL, &vcell) || !gauge_read(MAX17048_REG_SOC, &soc)) {
        return false;
    }
    info->gauge_present = true;
    info->millivolts = (uint16_t)(((uint32_t)vcell * 5) / 64); /* 78.125 uV = 5/64 mV */
    const uint16_t percent = soc >> 8;
    info->percent = (uint8_t)(percent > 100 ? 100 : percent);
    if(gauge_read(MAX17048_REG_CRATE, &crate)) {
        /* More than about +1 %/h counts as charging. */
        info->charging = (int16_t)crate > 5;
    }
    return true;
}

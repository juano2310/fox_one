#pragma once

#include <stdint.h>

#include "preset.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Flipper's preset register tables, in its custom-preset format:
 * register/value pairs, 0, 0, then the 8-byte PATABLE. Same names as
 * Flipper's lib/subghz/devices/cc1101_configs.h. */
extern const uint8_t subghz_device_cc1101_preset_ook_270khz_async_regs[];
extern const uint8_t subghz_device_cc1101_preset_ook_650khz_async_regs[];
extern const uint8_t subghz_device_cc1101_preset_2fsk_dev2_38khz_async_regs[];
extern const uint8_t subghz_device_cc1101_preset_2fsk_dev12khz_async_regs[];
extern const uint8_t subghz_device_cc1101_preset_2fsk_dev47_6khz_async_regs[];
extern const uint8_t subghz_device_cc1101_preset_msk_99_97kb_async_regs[];
extern const uint8_t subghz_device_cc1101_preset_gfsk_9_99kb_async_regs[];

/** The table for a preset, or NULL for FuriHalSubGhzPresetIDLE and FuriHalSubGhzPresetCustom. Fox One addition. */
const uint8_t* subghz_device_cc1101_preset_regs(FuriHalSubGhzPreset preset);

/** The preset named as in .sub files ("FuriHalSubGhzPresetOok650Async"), or FuriHalSubGhzPresetCustom. Fox One addition. */
FuriHalSubGhzPreset subghz_device_cc1101_preset_by_name(const char* name);

#ifdef __cplusplus
}
#endif

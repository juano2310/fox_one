#pragma once

/* Bluetooth LE profiles, as Flipper's furi_ble/profile_interface.h declares
 * them, so ported apps compile unchanged. A profile is started with
 * bt_profile_start() (bt/bt_service/bt.h); the only one Fox One has is
 * ble_profile_hid (extra_profiles/hid_profile.h).
 *
 * Differs from Flipper: there is no GapConfig (the phone's link owns the
 * radio's address, name and pairing), so a custom profile cannot be written
 * against this header; get_gap_config is kept for the layout only and is
 * never called. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FuriHalBleProfileTemplate FuriHalBleProfileTemplate;

/** Profiles include this as their first field. */
typedef struct {
    /** The template this instance was started from: check it before casting. */
    const FuriHalBleProfileTemplate* config;
} FuriHalBleProfileBase;

typedef void* FuriHalBleProfileParams;

/** Not defined on Fox One (see above). */
typedef struct GapConfig GapConfig;

typedef FuriHalBleProfileBase* (*FuriHalBleProfileStart)(FuriHalBleProfileParams profile_params);
typedef void (*FuriHalBleProfileStop)(FuriHalBleProfileBase* profile);
typedef void (*FuriHalBleProfileGetGapConfig)(GapConfig* target_config, FuriHalBleProfileParams profile_params);

struct FuriHalBleProfileTemplate {
    /** Returns an instance of the profile, or NULL. */
    FuriHalBleProfileStart start;
    /** Ends the instance; the caller frees it. */
    FuriHalBleProfileStop stop;
    /** Unused on Fox One. */
    FuriHalBleProfileGetGapConfig get_gap_config;
};

#ifdef __cplusplus
}
#endif

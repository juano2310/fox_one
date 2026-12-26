#pragma once

/** Radio presets, in Flipper's order (the values are stored in apps' settings). */
typedef enum {
    FuriHalSubGhzPresetIDLE, /**< default configuration */
    FuriHalSubGhzPresetOok270Async, /**< OOK, 270 kHz receive bandwidth, asynchronous */
    FuriHalSubGhzPresetOok650Async, /**< OOK, 650 kHz receive bandwidth, asynchronous */
    FuriHalSubGhzPreset2FSKDev238Async, /**< 2-FSK, deviation 2.380371 kHz, asynchronous */
    FuriHalSubGhzPreset2FSKDev12KAsync, /**< 2-FSK, deviation about 12 kHz, asynchronous */
    FuriHalSubGhzPreset2FSKDev476Async, /**< 2-FSK, deviation 47.60742 kHz, asynchronous */
    FuriHalSubGhzPresetMSK99_97KbAsync, /**< MSK, 99.97 kb/s, packet mode */
    FuriHalSubGhzPresetGFSK9_99KbAsync, /**< GFSK, deviation 19.042969 kHz, 9.996 kb/s, packet mode */
    FuriHalSubGhzPresetCustom, /**< a register table supplied by the caller */
} FuriHalSubGhzPreset;

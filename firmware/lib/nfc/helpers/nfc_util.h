#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 1 if the number of set bits is odd (the even parity bit), else 0. */
uint8_t nfc_util_even_parity8(uint8_t data);
uint8_t nfc_util_even_parity32(uint32_t data);
/** The ISO 14443-A parity bit: makes the count of ones odd. */
uint8_t nfc_util_odd_parity8(uint8_t data);
/** Odd parity bits of `len` bytes, packed MSB first in `dst`. */
void nfc_util_odd_parity(const uint8_t* src, uint8_t* dst, uint8_t len);

#ifdef __cplusplus
}
#endif

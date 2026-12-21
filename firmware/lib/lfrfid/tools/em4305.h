#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* EM4305 write request, as in Flipper's lib/lfrfid/tools/em4305.h, so
 * LFRFIDWriteRequest has the same layout. Fox One does not write EM4305
 * tags: lfrfid_worker writes T5577 only (em4305_write is not provided). */

#define EM4x05_MODULATION_NRZ (0x00000000)
#define EM4x05_MODULATION_MANCHESTER (0x00000040)
#define EM4x05_MODULATION_BIPHASE (0x00000080)
#define EM4x05_MAXBLOCK_SHIFT (14)
#define EM4x05_FIRST_USER_BLOCK (5)
#define EM4x05_WORD_COUNT (16)

typedef struct {
    uint32_t word[EM4x05_WORD_COUNT];
    uint16_t mask;
} LFRFIDEM4305;

#ifdef __cplusplus
}
#endif

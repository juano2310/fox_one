#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Stop the system with a message. Never returns. */
void __furi_crash(const char* file, int line, const char* message) __attribute__((noreturn));

/** Crash with a message. */
#define furi_crash(message) __furi_crash(__FILE__, __LINE__, (message))

/** Check a condition in every build; crash if it does not hold. */
#define furi_check(condition)                              \
    do {                                                   \
        if(!(condition)) {                                 \
            __furi_crash(__FILE__, __LINE__, #condition);  \
        }                                                  \
    } while(0)

/** Check a condition in debug builds only. */
#ifdef NDEBUG
#define furi_assert(condition) ((void)(condition))
#else
#define furi_assert(condition) furi_check(condition)
#endif

#ifdef __cplusplus
}
#endif

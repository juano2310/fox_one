#pragma once

/* Host build only: force-included into every file (see the Makefile). */

#include <stddef.h>
#include <string.h>

/* strlcpy is in ESP-IDF's C library but not in every desktop one. */
static inline size_t fox_strlcpy(char* target, const char* source, size_t size) {
    const size_t length = strlen(source);
    if(size > 0) {
        const size_t copy = length < size - 1 ? length : size - 1;
        memcpy(target, source, copy);
        target[copy] = '\0';
    }
    return length;
}
#define strlcpy fox_strlcpy

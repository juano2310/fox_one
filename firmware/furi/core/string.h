#pragma once

#include <stdarg.h>

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A growable, always NUL-terminated string. */
typedef struct FuriString FuriString;

FuriString* furi_string_alloc(void);
FuriString* furi_string_alloc_set(const char* source);
void furi_string_free(FuriString* string);

void furi_string_reset(FuriString* string);
void furi_string_set(FuriString* string, const char* source);
void furi_string_cat(FuriString* string, const char* source);
void furi_string_push_back(FuriString* string, char c);
int furi_string_printf(FuriString* string, const char* format, ...) __attribute__((format(printf, 2, 3)));
int furi_string_cat_printf(FuriString* string, const char* format, ...) __attribute__((format(printf, 2, 3)));
int furi_string_cat_vprintf(FuriString* string, const char* format, va_list args);

const char* furi_string_get_cstr(const FuriString* string);
size_t furi_string_size(const FuriString* string);
bool furi_string_empty(const FuriString* string);

#ifdef __cplusplus
}
#endif

#include "string.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

struct FuriString {
    char* data;
    size_t size;
    size_t capacity; /* bytes allocated, including the terminator */
};

static void furi_string_reserve(FuriString* string, size_t needed) {
    if(needed <= string->capacity) {
        return;
    }
    size_t capacity = string->capacity ? string->capacity : 16;
    while(capacity < needed) {
        capacity *= 2;
    }
    char* data = realloc(string->data, capacity);
    furi_check(data);
    string->data = data;
    string->capacity = capacity;
}

FuriString* furi_string_alloc(void) {
    FuriString* string = calloc(1, sizeof(FuriString));
    furi_check(string);
    furi_string_reserve(string, 16);
    string->data[0] = '\0';
    return string;
}

FuriString* furi_string_alloc_set(const char* source) {
    FuriString* string = furi_string_alloc();
    furi_string_set(string, source);
    return string;
}

void furi_string_free(FuriString* string) {
    furi_check(string);
    free(string->data);
    free(string);
}

void furi_string_reset(FuriString* string) {
    furi_check(string);
    string->size = 0;
    string->data[0] = '\0';
}

void furi_string_set(FuriString* string, const char* source) {
    furi_string_reset(string);
    furi_string_cat(string, source);
}

void furi_string_cat(FuriString* string, const char* source) {
    furi_check(string);
    if(!source) {
        return;
    }
    const size_t length = strlen(source);
    furi_string_reserve(string, string->size + length + 1);
    memcpy(string->data + string->size, source, length + 1);
    string->size += length;
}

void furi_string_push_back(FuriString* string, char c) {
    furi_check(string);
    furi_string_reserve(string, string->size + 2);
    string->data[string->size++] = c;
    string->data[string->size] = '\0';
}

int furi_string_cat_vprintf(FuriString* string, const char* format, va_list args) {
    furi_check(string && format);
    va_list copy;
    va_copy(copy, args);
    const int length = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if(length <= 0) {
        return length;
    }
    furi_string_reserve(string, string->size + (size_t)length + 1);
    vsnprintf(string->data + string->size, (size_t)length + 1, format, args);
    string->size += (size_t)length;
    return length;
}

int furi_string_cat_printf(FuriString* string, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int length = furi_string_cat_vprintf(string, format, args);
    va_end(args);
    return length;
}

int furi_string_printf(FuriString* string, const char* format, ...) {
    furi_string_reset(string);
    va_list args;
    va_start(args, format);
    const int length = furi_string_cat_vprintf(string, format, args);
    va_end(args);
    return length;
}

const char* furi_string_get_cstr(const FuriString* string) {
    furi_check(string);
    return string->data;
}

size_t furi_string_size(const FuriString* string) {
    furi_check(string);
    return string->size;
}

bool furi_string_empty(const FuriString* string) {
    return furi_string_size(string) == 0;
}

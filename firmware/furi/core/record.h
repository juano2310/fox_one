#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The record registry: services publish themselves under a name and
 * everything else looks them up by that name.
 */
void furi_record_init(void);

bool furi_record_exists(const char* name);

/** Publish a record. Each name can be created once. */
void furi_record_create(const char* name, void* data);

/** Get a record, waiting until it has been created. Balance with furi_record_close. */
void* furi_record_open(const char* name);

void furi_record_close(const char* name);

#ifdef __cplusplus
}
#endif

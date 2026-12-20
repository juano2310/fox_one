#include "record.h"

#include <string.h>

#include "check.h"
#include "kernel.h"
#include "mutex.h"

#define FURI_RECORD_MAX 24

typedef struct {
    const char* name;
    void* data;
    uint32_t holders;
} FuriRecord;

static FuriRecord records[FURI_RECORD_MAX];
static FuriMutex* records_mutex = NULL;

static FuriRecord* furi_record_find(const char* name) {
    for(size_t i = 0; i < FURI_RECORD_MAX; i++) {
        if(records[i].name && strcmp(records[i].name, name) == 0) {
            return &records[i];
        }
    }
    return NULL;
}

void furi_record_init(void) {
    if(!records_mutex) {
        records_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    }
}

bool furi_record_exists(const char* name) {
    furi_check(records_mutex && name);
    furi_mutex_acquire(records_mutex, FuriWaitForever);
    const bool exists = furi_record_find(name) != NULL;
    furi_mutex_release(records_mutex);
    return exists;
}

void furi_record_create(const char* name, void* data) {
    furi_check(records_mutex && name);
    furi_mutex_acquire(records_mutex, FuriWaitForever);
    furi_check(furi_record_find(name) == NULL);
    FuriRecord* slot = NULL;
    for(size_t i = 0; i < FURI_RECORD_MAX; i++) {
        if(!records[i].name) {
            slot = &records[i];
            break;
        }
    }
    furi_check(slot);
    slot->name = name;
    slot->data = data;
    slot->holders = 0;
    furi_mutex_release(records_mutex);
}

void* furi_record_open(const char* name) {
    furi_check(records_mutex && name);
    for(;;) {
        furi_mutex_acquire(records_mutex, FuriWaitForever);
        FuriRecord* record = furi_record_find(name);
        void* data = NULL;
        if(record) {
            record->holders++;
            data = record->data;
        }
        furi_mutex_release(records_mutex);
        if(record) {
            return data;
        }
        /* The service that owns this record has not started yet. */
        furi_delay_ms(10);
    }
}

void furi_record_close(const char* name) {
    furi_check(records_mutex && name);
    furi_mutex_acquire(records_mutex, FuriWaitForever);
    FuriRecord* record = furi_record_find(name);
    furi_check(record && record->holders > 0);
    record->holders--;
    furi_mutex_release(records_mutex);
}

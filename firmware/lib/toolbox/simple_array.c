#include "simple_array.h"

#include <stdlib.h>
#include <string.h>

struct SimpleArray {
    const SimpleArrayConfig* config;
    uint8_t* data;
    uint32_t count;
};

const SimpleArrayConfig simple_array_config_uint8_t = {
    .init = NULL,
    .reset = NULL,
    .copy = NULL,
    .type_size = sizeof(uint8_t),
};

#define SIMPLE_ARRAY_CHECK(condition) \
    do {                              \
        if(!(condition)) abort();     \
    } while(0)

SimpleArray* simple_array_alloc(const SimpleArrayConfig* config) {
    SIMPLE_ARRAY_CHECK(config && config->type_size > 0);
    SimpleArray* instance = calloc(1, sizeof(SimpleArray));
    SIMPLE_ARRAY_CHECK(instance);
    instance->config = config;
    return instance;
}

void simple_array_free(SimpleArray* instance) {
    SIMPLE_ARRAY_CHECK(instance);
    simple_array_reset(instance);
    free(instance);
}

void simple_array_reset(SimpleArray* instance) {
    SIMPLE_ARRAY_CHECK(instance);
    if(instance->config->reset) {
        for(uint32_t i = 0; i < instance->count; i++) {
            instance->config->reset(instance->data + (size_t)i * instance->config->type_size);
        }
    }
    free(instance->data);
    instance->data = NULL;
    instance->count = 0;
}

void simple_array_init(SimpleArray* instance, uint32_t count) {
    SIMPLE_ARRAY_CHECK(instance);
    simple_array_reset(instance);
    if(count == 0) return;
    instance->data = calloc(count, instance->config->type_size);
    SIMPLE_ARRAY_CHECK(instance->data);
    instance->count = count;
    if(instance->config->init) {
        for(uint32_t i = 0; i < count; i++) {
            instance->config->init(instance->data + (size_t)i * instance->config->type_size);
        }
    }
}

void simple_array_copy(SimpleArray* instance, const SimpleArray* other) {
    SIMPLE_ARRAY_CHECK(instance && other && instance->config == other->config);
    if(instance == other) return;
    simple_array_init(instance, other->count);
    const size_t size = instance->config->type_size;
    for(uint32_t i = 0; i < other->count; i++) {
        if(instance->config->copy) {
            instance->config->copy(instance->data + i * size, other->data + i * size);
        } else {
            memcpy(instance->data + i * size, other->data + i * size, size);
        }
    }
}

bool simple_array_is_equal(const SimpleArray* instance, const SimpleArray* other) {
    SIMPLE_ARRAY_CHECK(instance && other);
    if(instance->config != other->config || instance->count != other->count) return false;
    return instance->count == 0 ||
           memcmp(instance->data, other->data, (size_t)instance->count * instance->config->type_size) == 0;
}

uint32_t simple_array_get_count(const SimpleArray* instance) {
    SIMPLE_ARRAY_CHECK(instance);
    return instance->count;
}

SimpleArrayElement* simple_array_get(SimpleArray* instance, uint32_t index) {
    SIMPLE_ARRAY_CHECK(instance && index < instance->count);
    return instance->data + (size_t)index * instance->config->type_size;
}

const SimpleArrayElement* simple_array_cget(const SimpleArray* instance, uint32_t index) {
    SIMPLE_ARRAY_CHECK(instance && index < instance->count);
    return instance->data + (size_t)index * instance->config->type_size;
}

SimpleArrayData* simple_array_get_data(SimpleArray* instance) {
    SIMPLE_ARRAY_CHECK(instance);
    return instance->data;
}

const SimpleArrayData* simple_array_cget_data(const SimpleArray* instance) {
    SIMPLE_ARRAY_CHECK(instance);
    return instance->data;
}

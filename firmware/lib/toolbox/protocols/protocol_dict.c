#include "protocol_dict.h"

#include <stdlib.h>
#include <string.h>

struct ProtocolDict {
    const ProtocolBase* const* base;
    size_t count;
    void* data[];
};

#define DICT_CHECK(condition) \
    do {                      \
        if(!(condition)) {    \
            abort();          \
        }                     \
    } while(0)

ProtocolDict* protocol_dict_alloc(const ProtocolBase* const* protocols, size_t count) {
    DICT_CHECK(protocols);
    ProtocolDict* dict = malloc(sizeof(ProtocolDict) + sizeof(void*) * count);
    DICT_CHECK(dict);
    dict->base = protocols;
    dict->count = count;
    for(size_t i = 0; i < count; i++) {
        dict->data[i] = protocols[i]->alloc();
    }
    return dict;
}

void protocol_dict_free(ProtocolDict* dict) {
    DICT_CHECK(dict);
    for(size_t i = 0; i < dict->count; i++) {
        dict->base[i]->free(dict->data[i]);
    }
    free(dict);
}

static const ProtocolBase* base_of(ProtocolDict* dict, size_t index) {
    DICT_CHECK(dict && index < dict->count);
    return dict->base[index];
}

void protocol_dict_set_data(ProtocolDict* dict, size_t index, const uint8_t* data, size_t data_size) {
    const ProtocolBase* base = base_of(dict, index);
    DICT_CHECK(base->get_data && data_size >= base->data_size);
    memcpy(base->get_data(dict->data[index]), data, base->data_size);
}

void protocol_dict_get_data(ProtocolDict* dict, size_t index, uint8_t* data, size_t data_size) {
    const ProtocolBase* base = base_of(dict, index);
    DICT_CHECK(base->get_data && data_size >= base->data_size);
    memcpy(data, base->get_data(dict->data[index]), base->data_size);
}

size_t protocol_dict_get_data_size(ProtocolDict* dict, size_t index) {
    return base_of(dict, index)->data_size;
}

size_t protocol_dict_get_max_data_size(ProtocolDict* dict) {
    DICT_CHECK(dict);
    size_t max = 0;
    for(size_t i = 0; i < dict->count; i++) {
        if(dict->base[i]->data_size > max) {
            max = dict->base[i]->data_size;
        }
    }
    return max;
}

const char* protocol_dict_get_name(ProtocolDict* dict, size_t index) {
    return base_of(dict, index)->name;
}

const char* protocol_dict_get_manufacturer(ProtocolDict* dict, size_t index) {
    return base_of(dict, index)->manufacturer;
}

void protocol_dict_decoders_start(ProtocolDict* dict) {
    DICT_CHECK(dict);
    for(size_t i = 0; i < dict->count; i++) {
        if(dict->base[i]->decoder.start) {
            dict->base[i]->decoder.start(dict->data[i]);
        }
    }
}

uint32_t protocol_dict_get_features(ProtocolDict* dict, size_t index) {
    return base_of(dict, index)->features;
}

ProtocolId protocol_dict_decoders_feed_by_feature(ProtocolDict* dict, uint32_t feature, bool level, uint32_t duration) {
    DICT_CHECK(dict);
    ProtocolId ready = PROTOCOL_NO;
    for(size_t i = 0; i < dict->count; i++) {
        const ProtocolBase* base = dict->base[i];
        if((base->features & feature) == 0 || !base->decoder.feed) {
            continue;
        }
        /* Every decoder sees every level; the first to finish wins. */
        if(base->decoder.feed(dict->data[i], level, duration) && ready == PROTOCOL_NO) {
            ready = (ProtocolId)i;
        }
    }
    return ready;
}

ProtocolId protocol_dict_decoders_feed(ProtocolDict* dict, bool level, uint32_t duration) {
    return protocol_dict_decoders_feed_by_feature(dict, PROTOCOL_ALL_FEATURES, level, duration);
}

ProtocolId protocol_dict_decoders_feed_by_id(ProtocolDict* dict, size_t index, bool level, uint32_t duration) {
    const ProtocolBase* base = base_of(dict, index);
    if(base->decoder.feed && base->decoder.feed(dict->data[index], level, duration)) {
        return (ProtocolId)index;
    }
    return PROTOCOL_NO;
}

bool protocol_dict_encoder_start(ProtocolDict* dict, size_t index) {
    const ProtocolBase* base = base_of(dict, index);
    return base->encoder.start ? base->encoder.start(dict->data[index]) : false;
}

LevelDuration protocol_dict_encoder_yield(ProtocolDict* dict, size_t index) {
    const ProtocolBase* base = base_of(dict, index);
    return base->encoder.yield ? base->encoder.yield(dict->data[index]) : level_duration_reset();
}

void protocol_dict_render_uid(ProtocolDict* dict, FuriString* result, size_t index) {
    const ProtocolBase* base = base_of(dict, index);
    if(base->render_uid) {
        base->render_uid(dict->data[index], result);
    }
}

void protocol_dict_render_data(ProtocolDict* dict, FuriString* result, size_t index) {
    const ProtocolBase* base = base_of(dict, index);
    if(base->render_data) {
        base->render_data(dict->data[index], result);
    }
}

void protocol_dict_render_brief_data(ProtocolDict* dict, FuriString* result, size_t index) {
    const ProtocolBase* base = base_of(dict, index);
    if(base->render_brief_data) {
        base->render_brief_data(dict->data[index], result);
    }
}

uint32_t protocol_dict_get_validate_count(ProtocolDict* dict, size_t index) {
    return base_of(dict, index)->validate_count;
}

ProtocolId protocol_dict_get_protocol_by_name(ProtocolDict* dict, const char* name) {
    DICT_CHECK(dict && name);
    for(size_t i = 0; i < dict->count; i++) {
        if(strcmp(name, dict->base[i]->name) == 0) {
            return (ProtocolId)i;
        }
    }
    return PROTOCOL_NO;
}

bool protocol_dict_get_write_data(ProtocolDict* dict, size_t index, void* data) {
    const ProtocolBase* base = base_of(dict, index);
    return base->write_data ? base->write_data(dict->data[index], data) : false;
}

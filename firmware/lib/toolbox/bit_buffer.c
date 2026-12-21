#include "bit_buffer.h"

#include <stdlib.h>
#include <string.h>

/* Data bytes, and one parity bit per byte packed LSB first in `parity`. */
struct BitBuffer {
    uint8_t* data;
    uint8_t* parity;
    size_t capacity_bytes;
    size_t size_bits;
};

#define BIT_BUFFER_CHECK(condition) \
    do {                            \
        if(!(condition)) abort();   \
    } while(0)

static size_t parity_bytes(size_t capacity_bytes) {
    return (capacity_bytes + 7) / 8;
}

BitBuffer* bit_buffer_alloc(size_t capacity_bytes) {
    BIT_BUFFER_CHECK(capacity_bytes > 0);
    BitBuffer* buf = calloc(1, sizeof(BitBuffer));
    BIT_BUFFER_CHECK(buf);
    buf->data = calloc(capacity_bytes, 1);
    buf->parity = calloc(parity_bytes(capacity_bytes), 1);
    BIT_BUFFER_CHECK(buf->data && buf->parity);
    buf->capacity_bytes = capacity_bytes;
    return buf;
}

void bit_buffer_free(BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    free(buf->data);
    free(buf->parity);
    free(buf);
}

void bit_buffer_reset(BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    memset(buf->data, 0, buf->capacity_bytes);
    memset(buf->parity, 0, parity_bytes(buf->capacity_bytes));
    buf->size_bits = 0;
}

static bool get_parity_bit(const BitBuffer* buf, size_t index) {
    return (buf->parity[index / 8] >> (index % 8)) & 1;
}

static void set_parity_bit(BitBuffer* buf, size_t index, bool bit) {
    if(bit) {
        buf->parity[index / 8] |= (uint8_t)(1u << (index % 8));
    } else {
        buf->parity[index / 8] &= (uint8_t)~(1u << (index % 8));
    }
}

void bit_buffer_copy(BitBuffer* buf, const BitBuffer* other) {
    BIT_BUFFER_CHECK(buf && other);
    if(buf == other) return;
    const size_t bytes = bit_buffer_get_size_bytes(other);
    BIT_BUFFER_CHECK(bytes <= buf->capacity_bytes);
    memcpy(buf->data, other->data, bytes);
    for(size_t i = 0; i < bytes; i++) set_parity_bit(buf, i, get_parity_bit(other, i));
    buf->size_bits = other->size_bits;
}

void bit_buffer_copy_right(BitBuffer* buf, const BitBuffer* other, size_t start_index) {
    BIT_BUFFER_CHECK(buf && other && buf != other);
    const size_t bytes = bit_buffer_get_size_bytes(other);
    BIT_BUFFER_CHECK(start_index <= bytes && bytes - start_index <= buf->capacity_bytes);
    bit_buffer_reset(buf);
    memcpy(buf->data, other->data + start_index, bytes - start_index);
    for(size_t i = start_index; i < bytes; i++) set_parity_bit(buf, i - start_index, get_parity_bit(other, i));
    buf->size_bits = other->size_bits - start_index * 8;
}

void bit_buffer_copy_left(BitBuffer* buf, const BitBuffer* other, size_t end_index) {
    BIT_BUFFER_CHECK(buf && other && buf != other);
    BIT_BUFFER_CHECK(end_index <= bit_buffer_get_size_bytes(other) && end_index <= buf->capacity_bytes);
    bit_buffer_reset(buf);
    memcpy(buf->data, other->data, end_index);
    for(size_t i = 0; i < end_index; i++) set_parity_bit(buf, i, get_parity_bit(other, i));
    buf->size_bits = end_index * 8;
}

void bit_buffer_copy_bytes(BitBuffer* buf, const uint8_t* data, size_t size_bytes) {
    BIT_BUFFER_CHECK(buf && (data || size_bytes == 0) && size_bytes <= buf->capacity_bytes);
    bit_buffer_reset(buf);
    if(size_bytes) memcpy(buf->data, data, size_bytes);
    buf->size_bits = size_bytes * 8;
}

void bit_buffer_copy_bits(BitBuffer* buf, const uint8_t* data, size_t size_bits) {
    BIT_BUFFER_CHECK(buf && (data || size_bits == 0) && (size_bits + 7) / 8 <= buf->capacity_bytes);
    bit_buffer_reset(buf);
    if(size_bits) memcpy(buf->data, data, (size_bits + 7) / 8);
    buf->size_bits = size_bits;
}

void bit_buffer_copy_bytes_with_parity(BitBuffer* buf, const uint8_t* data, size_t size_bits) {
    BIT_BUFFER_CHECK(buf && data);
    bit_buffer_reset(buf);
    /* Whole bytes take 9 bits; what is left (fewer than 9) is a partial byte without parity. */
    const size_t whole = size_bits / 9;
    const size_t rest = size_bits % 9 > 8 ? 8 : size_bits % 9;
    BIT_BUFFER_CHECK(whole + (rest ? 1 : 0) <= buf->capacity_bytes);
    size_t bit = 0;
    for(size_t byte = 0; byte < whole + (rest ? 1 : 0); byte++) {
        const size_t count = byte < whole ? 9 : rest;
        uint16_t word = 0;
        for(size_t b = 0; b < count; b++, bit++) {
            if(data[bit / 8] & (1u << (bit % 8))) word |= (uint16_t)(1u << b);
        }
        buf->data[byte] = (uint8_t)word;
        set_parity_bit(buf, byte, (word >> 8) & 1);
        buf->size_bits += count > 8 ? 8 : count;
    }
}

void bit_buffer_write_bytes(const BitBuffer* buf, void* dest, size_t size_bytes) {
    BIT_BUFFER_CHECK(buf && dest && size_bytes >= bit_buffer_get_size_bytes(buf));
    memcpy(dest, buf->data, bit_buffer_get_size_bytes(buf));
}

void bit_buffer_write_bytes_with_parity(const BitBuffer* buf, void* dest, size_t size_bytes, size_t* bits_written) {
    BIT_BUFFER_CHECK(buf && dest && bits_written);
    uint8_t* out = dest;
    const size_t bytes = bit_buffer_get_size_bytes(buf);
    size_t bit = 0;
    memset(out, 0, size_bytes);
    for(size_t i = 0; i < bytes; i++) {
        const uint16_t word = (uint16_t)(buf->data[i] | (get_parity_bit(buf, i) << 8));
        for(int b = 0; b < 9; b++, bit++) {
            BIT_BUFFER_CHECK(bit / 8 < size_bytes);
            if(word & (1u << b)) out[bit / 8] |= (uint8_t)(1u << (bit % 8));
        }
    }
    *bits_written = bit;
}

void bit_buffer_write_bytes_mid(const BitBuffer* buf, void* dest, size_t start_index, size_t size_bytes) {
    BIT_BUFFER_CHECK(buf && dest && start_index + size_bytes <= bit_buffer_get_size_bytes(buf));
    memcpy(dest, buf->data + start_index, size_bytes);
}

bool bit_buffer_has_partial_byte(const BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    return buf->size_bits % 8 != 0;
}

bool bit_buffer_starts_with_byte(const BitBuffer* buf, uint8_t byte) {
    BIT_BUFFER_CHECK(buf);
    return buf->size_bits >= 8 && buf->data[0] == byte;
}

size_t bit_buffer_get_capacity_bytes(const BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    return buf->capacity_bytes;
}

size_t bit_buffer_get_size(const BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    return buf->size_bits;
}

size_t bit_buffer_get_size_bytes(const BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    return (buf->size_bits + 7) / 8;
}

uint8_t bit_buffer_get_byte(const BitBuffer* buf, size_t index) {
    BIT_BUFFER_CHECK(buf && index < buf->capacity_bytes);
    return buf->data[index];
}

uint8_t bit_buffer_get_byte_from_bit(const BitBuffer* buf, size_t index_bits) {
    BIT_BUFFER_CHECK(buf);
    const size_t byte = index_bits / 8;
    const size_t shift = index_bits % 8;
    BIT_BUFFER_CHECK(byte < buf->capacity_bytes);
    uint16_t value = buf->data[byte] >> shift;
    if(shift && byte + 1 < buf->capacity_bytes) value |= (uint16_t)(buf->data[byte + 1] << (8 - shift));
    return (uint8_t)value;
}

const uint8_t* bit_buffer_get_data(const BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    return buf->data;
}

const uint8_t* bit_buffer_get_parity(const BitBuffer* buf) {
    BIT_BUFFER_CHECK(buf);
    return buf->parity;
}

void bit_buffer_set_byte(BitBuffer* buf, size_t index, uint8_t byte) {
    BIT_BUFFER_CHECK(buf && index < bit_buffer_get_size_bytes(buf));
    buf->data[index] = byte;
}

void bit_buffer_set_byte_with_parity(BitBuffer* buff, size_t index, uint8_t byte, bool parity) {
    BIT_BUFFER_CHECK(buff && index < bit_buffer_get_size_bytes(buff));
    buff->data[index] = byte;
    set_parity_bit(buff, index, parity);
}

void bit_buffer_set_size(BitBuffer* buf, size_t new_size) {
    BIT_BUFFER_CHECK(buf && new_size <= buf->capacity_bytes * 8);
    buf->size_bits = new_size;
}

void bit_buffer_set_size_bytes(BitBuffer* buf, size_t new_size_bytes) {
    BIT_BUFFER_CHECK(buf && new_size_bytes <= buf->capacity_bytes);
    buf->size_bits = new_size_bytes * 8;
}

void bit_buffer_append(BitBuffer* buf, const BitBuffer* other) {
    bit_buffer_append_right(buf, other, 0);
}

void bit_buffer_append_right(BitBuffer* buf, const BitBuffer* other, size_t start_index) {
    BIT_BUFFER_CHECK(buf && other && buf != other && !bit_buffer_has_partial_byte(buf));
    const size_t other_bytes = bit_buffer_get_size_bytes(other);
    BIT_BUFFER_CHECK(start_index <= other_bytes);
    const size_t at = bit_buffer_get_size_bytes(buf);
    const size_t count = other_bytes - start_index;
    BIT_BUFFER_CHECK(at + count <= buf->capacity_bytes);
    memcpy(buf->data + at, other->data + start_index, count);
    for(size_t i = 0; i < count; i++) set_parity_bit(buf, at + i, get_parity_bit(other, start_index + i));
    buf->size_bits += other->size_bits - start_index * 8;
}

void bit_buffer_append_byte(BitBuffer* buf, uint8_t byte) {
    BIT_BUFFER_CHECK(buf && !bit_buffer_has_partial_byte(buf));
    const size_t at = bit_buffer_get_size_bytes(buf);
    BIT_BUFFER_CHECK(at < buf->capacity_bytes);
    buf->data[at] = byte;
    buf->size_bits += 8;
}

void bit_buffer_append_bytes(BitBuffer* buf, const uint8_t* data, size_t size_bytes) {
    BIT_BUFFER_CHECK(buf && (data || size_bytes == 0) && !bit_buffer_has_partial_byte(buf));
    const size_t at = bit_buffer_get_size_bytes(buf);
    BIT_BUFFER_CHECK(at + size_bytes <= buf->capacity_bytes);
    if(size_bytes) memcpy(buf->data + at, data, size_bytes);
    buf->size_bits += size_bytes * 8;
}

void bit_buffer_append_bit(BitBuffer* buf, bool bit) {
    BIT_BUFFER_CHECK(buf && buf->size_bits < buf->capacity_bytes * 8);
    const size_t index = buf->size_bits;
    if(bit) {
        buf->data[index / 8] |= (uint8_t)(1u << (index % 8));
    } else {
        buf->data[index / 8] &= (uint8_t)~(1u << (index % 8));
    }
    buf->size_bits++;
}

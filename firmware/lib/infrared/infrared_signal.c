#include "infrared_signal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <flipper_format/flipper_format.h>

/* ---- pulse-distance protocols: NEC and Samsung32 ----
 * Both send a long header, then 32 bits least significant first. Every bit
 * is a short mark followed by a short (0) or long (1) space. */

typedef struct {
    uint32_t header_mark;
    uint32_t header_space;
    uint32_t bit_mark;
    uint32_t space_zero;
    uint32_t space_one;
} PulseDistance;

static const PulseDistance timing_nec = {9000, 4500, 560, 560, 1690};
static const PulseDistance timing_samsung = {4500, 4500, 550, 550, 1650};

#define FRAME_BITS 32
#define FRAME_TIMINGS (2 + FRAME_BITS * 2 + 1) /* header, bits, closing mark */

static bool within(int32_t value, uint32_t target) {
    /* 25 % either way, and at least 150 us: receivers stretch marks and shrink spaces. */
    uint32_t tolerance = target / 4;
    if(tolerance < 150) {
        tolerance = 150;
    }
    const uint32_t magnitude = (uint32_t)(value < 0 ? -value : value);
    return magnitude + tolerance > target && magnitude < target + tolerance;
}

static bool decode_pulse_distance(const PulseDistance* timing, const int32_t* timings, size_t count, uint32_t* data) {
    if(count < FRAME_TIMINGS || timings[0] <= 0 || !within(timings[0], timing->header_mark) ||
       timings[1] >= 0 || !within(timings[1], timing->header_space)) {
        return false;
    }
    uint32_t value = 0;
    for(size_t bit = 0; bit < FRAME_BITS; bit++) {
        const int32_t mark = timings[2 + bit * 2];
        const int32_t space = timings[3 + bit * 2];
        if(mark <= 0 || space >= 0 || !within(mark, timing->bit_mark)) {
            return false;
        }
        if(within(space, timing->space_one)) {
            value |= 1u << bit;
        } else if(!within(space, timing->space_zero)) {
            return false;
        }
    }
    if(timings[2 + FRAME_BITS * 2] <= 0) {
        return false;
    }
    *data = value;
    return true;
}

static size_t encode_pulse_distance(const PulseDistance* timing, uint32_t data, int32_t* timings, size_t max) {
    if(max < FRAME_TIMINGS) {
        return 0;
    }
    size_t count = 0;
    timings[count++] = (int32_t)timing->header_mark;
    timings[count++] = -(int32_t)timing->header_space;
    for(size_t bit = 0; bit < FRAME_BITS; bit++) {
        timings[count++] = (int32_t)timing->bit_mark;
        timings[count++] = -(int32_t)((data >> bit) & 1 ? timing->space_one : timing->space_zero);
    }
    timings[count++] = (int32_t)timing->bit_mark;
    return count;
}

bool infrared_decode(const int32_t* timings, size_t count, InfraredMessage* message) {
    uint32_t data = 0;
    memset(message, 0, sizeof(*message));
    if(decode_pulse_distance(&timing_nec, timings, count, &data)) {
        const uint8_t address = (uint8_t)data;
        const uint8_t address_inverse = (uint8_t)(data >> 8);
        const uint8_t command = (uint8_t)(data >> 16);
        const uint8_t command_inverse = (uint8_t)(data >> 24);
        if(address == (uint8_t)~address_inverse && command == (uint8_t)~command_inverse) {
            strcpy(message->protocol, "NEC");
            message->address = address;
            message->command = command;
        } else {
            /* Extended NEC: 16 address bits and 16 command bits, nothing inverted. */
            strcpy(message->protocol, "NECext");
            message->address = data & 0xFFFF;
            message->command = data >> 16;
        }
        return true;
    }
    if(decode_pulse_distance(&timing_samsung, timings, count, &data)) {
        const uint8_t address = (uint8_t)data;
        const uint8_t command = (uint8_t)(data >> 16);
        /* The address is sent twice, the command with its inverse. */
        if(address == (uint8_t)(data >> 8) && command == (uint8_t)~(uint8_t)(data >> 24)) {
            strcpy(message->protocol, "Samsung32");
            message->address = address;
            message->command = command;
            return true;
        }
    }
    return false;
}

size_t infrared_encode(const InfraredMessage* message, int32_t* timings, size_t max) {
    const uint32_t address = message->address;
    const uint32_t command = message->command;
    if(strcmp(message->protocol, "NEC") == 0) {
        const uint32_t data = (address & 0xFF) | ((~address & 0xFF) << 8) | ((command & 0xFF) << 16) |
                              ((~command & 0xFF) << 24);
        return encode_pulse_distance(&timing_nec, data, timings, max);
    }
    if(strcmp(message->protocol, "NECext") == 0) {
        return encode_pulse_distance(&timing_nec, (address & 0xFFFF) | ((command & 0xFFFF) << 16), timings, max);
    }
    if(strcmp(message->protocol, "Samsung32") == 0) {
        const uint32_t data = (address & 0xFF) | ((address & 0xFF) << 8) | ((command & 0xFF) << 16) |
                              ((~command & 0xFF) << 24);
        return encode_pulse_distance(&timing_samsung, data, timings, max);
    }
    return 0;
}

bool infrared_signal_from_capture(InfraredSignal* signal, const int32_t* timings, size_t count) {
    /* A capture may end with the silence that closed it: drop that. */
    while(count > 0 && timings[count - 1] < 0) {
        count--;
    }
    if(count < 8 || count > INFRARED_RAW_MAX || timings[0] <= 0) {
        return false;
    }
    signal->name[0] = '\0';
    signal->frequency = INFRARED_CARRIER_HZ;
    signal->duty_percent = INFRARED_DUTY_PERCENT;
    signal->timings_count = 0;
    signal->is_raw = !infrared_decode(timings, count, &signal->message);
    if(signal->is_raw) {
        memcpy(signal->timings, timings, count * sizeof(int32_t));
        signal->timings_count = count;
    }
    return true;
}

size_t infrared_signal_get_timings(const InfraredSignal* signal, int32_t* timings, size_t max) {
    if(!signal->is_raw) {
        return infrared_encode(&signal->message, timings, max);
    }
    if(signal->timings_count == 0 || signal->timings_count > max) {
        return 0;
    }
    memcpy(timings, signal->timings, signal->timings_count * sizeof(int32_t));
    return signal->timings_count;
}

/* ---- .ir files ---- */

#define FILETYPE "IR signals file"

static bool name_is_valid(const char* name) {
    return name[0] != '\0' && strlen(name) <= INFRARED_NAME_MAX && !strpbrk(name, ":\r\n");
}

static bool write_signal(FlipperFormat* file, const InfraredSignal* signal) {
    if(!flipper_format_write_comment(file, "") || !flipper_format_write_string(file, "name", signal->name)) {
        return false;
    }
    if(!signal->is_raw) {
        const uint8_t address[4] = {
            (uint8_t)signal->message.address, (uint8_t)(signal->message.address >> 8),
            (uint8_t)(signal->message.address >> 16), (uint8_t)(signal->message.address >> 24)};
        const uint8_t command[4] = {
            (uint8_t)signal->message.command, (uint8_t)(signal->message.command >> 8),
            (uint8_t)(signal->message.command >> 16), (uint8_t)(signal->message.command >> 24)};
        return flipper_format_write_string(file, "type", "parsed") &&
               flipper_format_write_string(file, "protocol", signal->message.protocol) &&
               flipper_format_write_hex(file, "address", address, sizeof(address)) &&
               flipper_format_write_hex(file, "command", command, sizeof(command));
    }
    /* Raw data is stored unsigned: mark, space, mark, ... */
    uint32_t* data = malloc(signal->timings_count * sizeof(uint32_t));
    if(!data) {
        return false;
    }
    for(size_t i = 0; i < signal->timings_count; i++) {
        data[i] = (uint32_t)(signal->timings[i] < 0 ? -signal->timings[i] : signal->timings[i]);
    }
    char duty[16];
    snprintf(duty, sizeof(duty), "0.%02u0000", (unsigned)(signal->duty_percent % 100));
    const bool ok = flipper_format_write_string(file, "type", "raw") &&
                    flipper_format_write_uint32(file, "frequency", signal->frequency) &&
                    flipper_format_write_string(file, "duty_cycle", duty) &&
                    flipper_format_write_uint32_array(file, "data", data, signal->timings_count);
    free(data);
    return ok;
}

/* Reads the next button after the cursor. `signal` may be NULL to only skip it. */
static bool read_signal(FlipperFormat* file, char* name, InfraredSignal* signal) {
    char type[12];
    if(!flipper_format_read_string(file, "name", name, INFRARED_NAME_MAX + 1) ||
       !flipper_format_read_string(file, "type", type, sizeof(type))) {
        return false;
    }
    if(!signal) {
        return true;
    }
    memset(signal, 0, offsetof(InfraredSignal, timings));
    strcpy(signal->name, name);
    if(strcmp(type, "parsed") == 0) {
        uint8_t address[4];
        uint8_t command[4];
        if(!flipper_format_read_string(file, "protocol", signal->message.protocol, sizeof(signal->message.protocol)) ||
           !flipper_format_read_hex(file, "address", address, sizeof(address)) ||
           !flipper_format_read_hex(file, "command", command, sizeof(command))) {
            return false;
        }
        signal->message.address = (uint32_t)address[0] | ((uint32_t)address[1] << 8) | ((uint32_t)address[2] << 16) |
                                  ((uint32_t)address[3] << 24);
        signal->message.command = (uint32_t)command[0] | ((uint32_t)command[1] << 8) | ((uint32_t)command[2] << 16) |
                                  ((uint32_t)command[3] << 24);
        return true;
    }
    if(strcmp(type, "raw") != 0) {
        return false;
    }
    char duty[16];
    uint32_t* data = malloc(INFRARED_RAW_MAX * sizeof(uint32_t));
    if(!data) {
        return false;
    }
    size_t count = 0;
    const bool ok = flipper_format_read_uint32(file, "frequency", &signal->frequency) &&
                    flipper_format_read_string(file, "duty_cycle", duty, sizeof(duty)) &&
                    flipper_format_read_uint32_array(file, "data", data, INFRARED_RAW_MAX, &count);
    if(ok) {
        const double fraction = strtod(duty, NULL);
        signal->duty_percent = fraction > 0.05 && fraction < 0.95 ? (uint8_t)(fraction * 100 + 0.5) : INFRARED_DUTY_PERCENT;
        signal->is_raw = true;
        signal->timings_count = count;
        for(size_t i = 0; i < count; i++) {
            const int32_t value = data[i] > 0x3FFFFFFF ? 0x3FFFFFFF : (int32_t)data[i];
            signal->timings[i] = (i % 2 == 0) ? value : -value;
        }
    }
    free(data);
    return ok;
}

static bool open_remote(FlipperFormat* file, const char* path) {
    char filetype[24];
    uint32_t version = 0;
    return flipper_format_load(file, path) && flipper_format_read_header(file, filetype, sizeof(filetype), &version) &&
           strcmp(filetype, FILETYPE) == 0 && version == 1;
}

bool infrared_file_append(const char* path, const InfraredSignal* signal) {
    if(!name_is_valid(signal->name)) {
        return false;
    }
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return false;
    }
    bool ok = true;
    if(!flipper_format_load(file, path)) {
        flipper_format_set_text(file, "");
        ok = flipper_format_write_header(file, FILETYPE, 1);
    } else {
        ok = open_remote(file, path);
    }
    ok = ok && write_signal(file, signal) && flipper_format_save(file, path);
    flipper_format_free(file);
    return ok;
}

int infrared_file_list(const char* path, char names[][INFRARED_NAME_MAX + 1], size_t max) {
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return -1;
    }
    int count = -1;
    if(open_remote(file, path)) {
        char name[INFRARED_NAME_MAX + 1];
        count = 0;
        while((size_t)count < max && read_signal(file, name, NULL)) {
            strcpy(names[count++], name);
        }
    }
    flipper_format_free(file);
    return count;
}

bool infrared_file_read(const char* path, size_t index, InfraredSignal* signal) {
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return false;
    }
    bool ok = open_remote(file, path);
    char name[INFRARED_NAME_MAX + 1];
    for(size_t i = 0; ok && i < index; i++) {
        ok = read_signal(file, name, NULL);
    }
    ok = ok && read_signal(file, name, signal);
    flipper_format_free(file);
    return ok;
}

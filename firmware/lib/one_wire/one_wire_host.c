#include "one_wire_host.h"

#include <stdlib.h>
#include <string.h>

#define ONEWIRE_CMD_SEARCH_ROM 0xF0
#define ONEWIRE_CMD_CONDITIONAL_SEARCH 0xEC

struct OneWireHost {
    const OneWireHostBus* bus;
    void* context;
    /* search state */
    uint8_t rom[8];
    int last_discrepancy;
    int last_family_discrepancy;
    bool last_device_flag;
};

OneWireHost* onewire_host_alloc_bus(const OneWireHostBus* bus, void* context) {
    if(!bus || !bus->reset || !bus->write_bit || !bus->read_bit) {
        abort();
    }
    OneWireHost* host = calloc(1, sizeof(OneWireHost));
    if(!host) {
        abort();
    }
    host->bus = bus;
    host->context = context;
    return host;
}

void onewire_host_free(OneWireHost* host) {
    free(host);
}

bool onewire_host_reset(OneWireHost* host) {
    return host->bus->reset(host->context);
}

bool onewire_host_read_bit(OneWireHost* host) {
    return host->bus->read_bit(host->context);
}

uint8_t onewire_host_read(OneWireHost* host) {
    uint8_t value = 0;
    for(int i = 0; i < 8; i++) {
        if(onewire_host_read_bit(host)) {
            value |= (uint8_t)(1u << i); /* least significant bit first */
        }
    }
    return value;
}

void onewire_host_read_bytes(OneWireHost* host, uint8_t* buffer, uint16_t count) {
    for(uint16_t i = 0; i < count; i++) {
        buffer[i] = onewire_host_read(host);
    }
}

void onewire_host_write_bit(OneWireHost* host, bool value) {
    host->bus->write_bit(host->context, value);
}

void onewire_host_write(OneWireHost* host, uint8_t value) {
    for(int i = 0; i < 8; i++) {
        onewire_host_write_bit(host, (value >> i) & 1);
    }
}

void onewire_host_write_bytes(OneWireHost* host, const uint8_t* buffer, uint16_t count) {
    for(uint16_t i = 0; i < count; i++) {
        onewire_host_write(host, buffer[i]);
    }
}

void onewire_host_start(OneWireHost* host) {
    if(host->bus->start) {
        host->bus->start(host->context);
    }
}

void onewire_host_stop(OneWireHost* host) {
    if(host->bus->stop) {
        host->bus->stop(host->context);
    }
}

void onewire_host_delay_us(OneWireHost* host, uint32_t us) {
    if(host->bus->delay_us) {
        host->bus->delay_us(host->context, us);
    }
}

void onewire_host_reset_search(OneWireHost* host) {
    memset(host->rom, 0, sizeof(host->rom));
    host->last_discrepancy = 0;
    host->last_family_discrepancy = 0;
    host->last_device_flag = false;
}

void onewire_host_target_search(OneWireHost* host, uint8_t family_code) {
    memset(host->rom, 0, sizeof(host->rom));
    host->rom[0] = family_code;
    host->last_discrepancy = 64;
    host->last_family_discrepancy = 0;
    host->last_device_flag = false;
}

/* The ROM search: every device sends each ROM bit and its complement, the
 * master answers with the branch it follows; devices on the other branch drop
 * out. Where both values were seen (a discrepancy), the next search takes the
 * other branch, until there are none left. */
bool onewire_host_search(OneWireHost* host, uint8_t* new_addr, OneWireHostSearchMode mode) {
    if(host->last_device_flag || !onewire_host_reset(host)) {
        onewire_host_reset_search(host);
        return false;
    }
    onewire_host_write(host, mode == OneWireHostSearchModeNormal ? ONEWIRE_CMD_SEARCH_ROM : ONEWIRE_CMD_CONDITIONAL_SEARCH);

    int last_zero = 0;
    int bit_number = 1;
    for(; bit_number <= 64; bit_number++) {
        const int byte = (bit_number - 1) / 8;
        const uint8_t mask = (uint8_t)(1u << ((bit_number - 1) % 8));
        const bool id_bit = onewire_host_read_bit(host);
        const bool complement = onewire_host_read_bit(host);
        bool direction;
        if(id_bit && complement) {
            break; /* nobody answered */
        } else if(id_bit != complement) {
            direction = id_bit; /* everybody agrees */
        } else {
            if(bit_number < host->last_discrepancy) {
                direction = (host->rom[byte] & mask) != 0;
            } else {
                direction = bit_number == host->last_discrepancy;
            }
            if(!direction) {
                last_zero = bit_number;
                if(last_zero < 9) {
                    host->last_family_discrepancy = last_zero;
                }
            }
        }
        if(direction) {
            host->rom[byte] |= mask;
        } else {
            host->rom[byte] &= (uint8_t)~mask;
        }
        onewire_host_write_bit(host, direction);
    }

    if(bit_number <= 64 || host->rom[0] == 0) {
        onewire_host_reset_search(host);
        return false;
    }
    host->last_discrepancy = last_zero;
    host->last_device_flag = last_zero == 0;
    memcpy(new_addr, host->rom, sizeof(host->rom));
    return true;
}

void onewire_host_set_overdrive(OneWireHost* host, bool set) {
    (void)host;
    (void)set;
}

void onewire_host_set_timings_default(OneWireHost* host) {
    (void)host;
}

void onewire_host_set_timings_tm01x(OneWireHost* host) {
    (void)host;
}

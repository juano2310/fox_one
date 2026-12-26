#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1-Wire master, as Flipper's lib/one_wire/one_wire_host.h. The byte level
 * (and search) is portable; the bit level comes from a OneWireHostBus, so
 * the same code runs on the iButton contacts (onewire_host_alloc, compiled
 * with the applications in applications/drivers/one_wire) and against a
 * simulated key in the tests (onewire_host_alloc_bus). */

typedef struct GpioPin GpioPin;

typedef enum {
    OneWireHostSearchModeConditional = 0, /**< Search for alarmed device */
    OneWireHostSearchModeNormal = 1, /**< Search all devices */
} OneWireHostSearchMode;

typedef struct OneWireHost OneWireHost;

/** Fox One: the bit level of a 1-Wire master, standard speed. */
typedef struct {
    /** Reset pulse; true if a device answered with a presence pulse. */
    bool (*reset)(void* context);
    void (*write_bit)(void* context, bool value);
    bool (*read_bit)(void* context);
    /** Wait, for the blanks' programming pulses (milliseconds of them). */
    void (*delay_us)(void* context, uint32_t us);
    /** Optional: take the line (power the contacts) / give it back. */
    void (*start)(void* context);
    void (*stop)(void* context);
} OneWireHostBus;

/**
 * Flipper's constructor. On Fox One the iButton contacts are the only
 * 1-Wire line, so `gpio_pin` is not used (NULL is fine).
 */
OneWireHost* onewire_host_alloc(const GpioPin* gpio_pin);
/** Fox One: a master over any bit level. `bus` must outlive the host. */
OneWireHost* onewire_host_alloc_bus(const OneWireHostBus* bus, void* context);
void onewire_host_free(OneWireHost* host);

bool onewire_host_reset(OneWireHost* host);
bool onewire_host_read_bit(OneWireHost* host);
uint8_t onewire_host_read(OneWireHost* host);
void onewire_host_read_bytes(OneWireHost* host, uint8_t* buffer, uint16_t count);
void onewire_host_write_bit(OneWireHost* host, bool value);
void onewire_host_write(OneWireHost* host, uint8_t value);
void onewire_host_write_bytes(OneWireHost* host, const uint8_t* buffer, uint16_t count);
void onewire_host_start(OneWireHost* host);
void onewire_host_stop(OneWireHost* host);

void onewire_host_reset_search(OneWireHost* host);
void onewire_host_target_search(OneWireHost* host, uint8_t family_code);
/** The next ROM on the line into new_addr (8 bytes); false when there are no more. */
bool onewire_host_search(OneWireHost* host, uint8_t* new_addr, OneWireHostSearchMode mode);

/** Overdrive is not supported on Fox One (the bit level is standard speed only): no-op. */
void onewire_host_set_overdrive(OneWireHost* host, bool set);
/** Flipper switches timing sets for TM01x blanks; Fox One has one set: no-op. */
void onewire_host_set_timings_default(OneWireHost* host);
void onewire_host_set_timings_tm01x(OneWireHost* host);

/** Fox One: wait on the bus's clock (used by the blank writers). */
void onewire_host_delay_us(OneWireHost* host, uint32_t us);

#ifdef __cplusplus
}
#endif

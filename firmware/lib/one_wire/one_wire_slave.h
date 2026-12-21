#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1-Wire slave (a key being read), as Flipper's lib/one_wire/one_wire_slave.h.
 *
 * A reader's falling edge calls the slave from an interrupt; the whole
 * exchange (reset, presence pulse, command, answer) then runs inside that
 * interrupt by polling the line against a microsecond clock, the way Flipper
 * does it. Normal speed only: overdrive resets are reported as long ones.
 *
 * The line and the clock come from a OneWireSlaveBus, so the same code runs
 * on the iButton contacts (onewire_slave_alloc, compiled with the
 * applications) and against a scripted reader in the tests. */

typedef struct GpioPin GpioPin;
typedef struct OneWireSlave OneWireSlave;

typedef bool (*OneWireSlaveResetCallback)(bool is_short, void* context);
typedef bool (*OneWireSlaveCommandCallback)(uint8_t command, void* context);
typedef void (*OneWireSlaveResultCallback)(void* context);

/** Fox One: called by the bus on a falling edge of the line, in interrupt context. */
typedef void (*OneWireSlaveEdgeCallback)(void* slave);

/** Fox One: the line of a 1-Wire slave. */
typedef struct {
    /** The line's level. */
    bool (*read)(void* context);
    /** false pulls the line low, true releases it (open drain). */
    void (*write)(void* context, bool level);
    /** A free-running microsecond clock (wraps). */
    uint32_t (*time_us)(void* context);
    /** Release the line and call `edge(slave)` on each falling edge until stop. */
    void (*start)(void* context, OneWireSlaveEdgeCallback edge, void* slave);
    void (*stop)(void* context);
} OneWireSlaveBus;

/** Flipper's constructor; on Fox One `gpio_pin` is not used (the iButton contacts). */
OneWireSlave* onewire_slave_alloc(const GpioPin* gpio_pin);
/** Fox One: a slave on any line. `bus` must outlive the slave. */
OneWireSlave* onewire_slave_alloc_bus(const OneWireSlaveBus* bus, void* context);
void onewire_slave_free(OneWireSlave* bus);

void onewire_slave_start(OneWireSlave* bus);
void onewire_slave_stop(OneWireSlave* bus);

/* For the command callback, during an exchange. */
bool onewire_slave_receive_bit(OneWireSlave* bus);
bool onewire_slave_send_bit(OneWireSlave* bus, bool value);
bool onewire_slave_send(OneWireSlave* bus, const uint8_t* data, size_t data_size);
bool onewire_slave_receive(OneWireSlave* bus, uint8_t* data, size_t data_size);

/** Overdrive is not supported: no-op. */
void onewire_slave_set_overdrive(OneWireSlave* bus, bool set);

void onewire_slave_set_reset_callback(OneWireSlave* bus, OneWireSlaveResetCallback callback, void* context);
void onewire_slave_set_command_callback(OneWireSlave* bus, OneWireSlaveCommandCallback callback, void* context);
/** Called (in interrupt context) after an exchange that ended without an error. */
void onewire_slave_set_result_callback(OneWireSlave* bus, OneWireSlaveResultCallback result_cb, void* context);

/** Fox One: the edge handler, for a bus implementation or a test to call. */
void onewire_slave_on_edge(void* slave);

#ifdef __cplusplus
}
#endif

#include <furi.h>
#include <furi_hal_ibutton.h>

#include <one_wire/one_wire_host.h>
#include <one_wire/one_wire_slave.h>

/* Flipper's onewire_host_alloc / onewire_slave_alloc on the iButton
 * contacts: the portable 1-Wire code in lib/one_wire over the HAL's line. */

static bool host_reset(void* context) {
    UNUSED(context);
    return furi_hal_ibutton_onewire_reset();
}

static void host_write_bit(void* context, bool value) {
    UNUSED(context);
    furi_hal_ibutton_onewire_write_bit(value);
}

static bool host_read_bit(void* context) {
    UNUSED(context);
    return furi_hal_ibutton_onewire_read_bit();
}

static void host_delay_us(void* context, uint32_t us) {
    UNUSED(context);
    if(us >= 2000) {
        furi_delay_ms((us + 999) / 1000); /* the blanks' programming pauses: let other threads run */
    } else {
        furi_delay_us(us);
    }
}

static void host_start(void* context) {
    UNUSED(context);
    furi_hal_ibutton_pin_configure();
}

static void host_stop(void* context) {
    UNUSED(context);
    furi_hal_ibutton_pin_reset();
}

static const OneWireHostBus host_bus = {
    .reset = host_reset,
    .write_bit = host_write_bit,
    .read_bit = host_read_bit,
    .delay_us = host_delay_us,
    .start = host_start,
    .stop = host_stop,
};

OneWireHost* onewire_host_alloc(const GpioPin* gpio_pin) {
    UNUSED(gpio_pin);
    return onewire_host_alloc_bus(&host_bus, NULL);
}

static bool slave_read(void* context) {
    UNUSED(context);
    return furi_hal_ibutton_pin_read();
}

static void slave_write(void* context, bool level) {
    UNUSED(context);
    furi_hal_ibutton_pin_write(level);
}

static uint32_t slave_time_us(void* context) {
    UNUSED(context);
    return furi_hal_ibutton_time_us();
}

static void slave_start(void* context, OneWireSlaveEdgeCallback edge, void* slave) {
    UNUSED(context);
    furi_hal_ibutton_slave_start(edge, slave);
}

static void slave_stop(void* context) {
    UNUSED(context);
    furi_hal_ibutton_slave_stop();
}

static const OneWireSlaveBus slave_bus = {
    .read = slave_read,
    .write = slave_write,
    .time_us = slave_time_us,
    .start = slave_start,
    .stop = slave_stop,
};

OneWireSlave* onewire_slave_alloc(const GpioPin* gpio_pin) {
    UNUSED(gpio_pin);
    return onewire_slave_alloc_bus(&slave_bus, NULL);
}

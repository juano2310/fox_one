#include "one_wire_slave.h"

#include <stdlib.h>

/* Normal-speed 1-Wire slave timings, microseconds (Maxim's DS1990A figures,
 * the ones Flipper uses). */
#define TRSTL_MIN 270 /* shortest low that counts as a reset */
#define TRSTL_MAX 1200 /* longer than this, the line is held low */
#define TPDH 20 /* wait after the reset before the presence pulse */
#define TPDL 120 /* presence pulse (60..240) */
#define TPDL_MAX 480
#define TW1L_MAX 20 /* a master's 1 is a low shorter than this */
#define TMSR 30 /* where a master's bit is sampled */
#define TRDV 35 /* how long a 0 is held when sending */
#define SLOT_WAIT_MAX 2000 /* the longest pause between slots of one exchange */

typedef enum {
    OneWireSlaveErrorNone = 0,
    OneWireSlaveErrorResetInProgress,
    OneWireSlaveErrorPresenceConflict,
    OneWireSlaveErrorTimeout,
} OneWireSlaveError;

struct OneWireSlave {
    const OneWireSlaveBus* bus;
    void* context;
    volatile bool running;
    volatile bool busy;
    OneWireSlaveError error;

    OneWireSlaveResetCallback reset_callback;
    void* reset_context;
    OneWireSlaveCommandCallback command_callback;
    void* command_context;
    OneWireSlaveResultCallback result_callback;
    void* result_context;
};

OneWireSlave* onewire_slave_alloc_bus(const OneWireSlaveBus* bus, void* context) {
    if(!bus || !bus->read || !bus->write || !bus->time_us) {
        abort();
    }
    OneWireSlave* slave = calloc(1, sizeof(OneWireSlave));
    if(!slave) {
        abort();
    }
    slave->bus = bus;
    slave->context = context;
    return slave;
}

void onewire_slave_free(OneWireSlave* slave) {
    if(slave) {
        onewire_slave_stop(slave);
        free(slave);
    }
}

void onewire_slave_start(OneWireSlave* slave) {
    slave->bus->write(slave->context, true);
    slave->running = true;
    if(slave->bus->start) {
        slave->bus->start(slave->context, onewire_slave_on_edge, slave);
    }
}

void onewire_slave_stop(OneWireSlave* slave) {
    if(slave->running && slave->bus->stop) {
        slave->bus->stop(slave->context);
    }
    slave->running = false;
    slave->bus->write(slave->context, true);
}

static inline bool line(OneWireSlave* slave) {
    return slave->bus->read(slave->context);
}

static inline uint32_t now(OneWireSlave* slave) {
    return slave->bus->time_us(slave->context);
}

/* Wait while the line is at `level`; true if it changed within `timeout`. */
static bool wait_while(OneWireSlave* slave, bool level, uint32_t timeout) {
    const uint32_t start = now(slave);
    do {
        if(line(slave) != level) {
            return true;
        }
    } while(now(slave) - start < timeout);
    return false;
}

static void wait_until(OneWireSlave* slave, uint32_t start, uint32_t us) {
    while(now(slave) - start < us) {
    }
}

/* The start of the next slot: the master pulls the line low. */
static bool wait_slot(OneWireSlave* slave) {
    if(!wait_while(slave, true, SLOT_WAIT_MAX)) {
        slave->error = OneWireSlaveErrorTimeout;
        return false;
    }
    return true;
}

/* The end of a slot that started at `start`: the line is released. A low
 * as long as a reset is one. */
static bool end_slot(OneWireSlave* slave, uint32_t start) {
    if(!wait_while(slave, false, TRSTL_MAX)) {
        slave->error = OneWireSlaveErrorTimeout;
        return false;
    }
    if(now(slave) - start >= TRSTL_MIN) {
        slave->error = OneWireSlaveErrorResetInProgress;
        return false;
    }
    return true;
}

bool onewire_slave_receive_bit(OneWireSlave* slave) {
    if(slave->error != OneWireSlaveErrorNone || !wait_slot(slave)) {
        return false;
    }
    const uint32_t start = now(slave);
    /* A 1 is released before the sample point, a 0 is still low. */
    if(wait_while(slave, false, TMSR)) {
        return true;
    }
    end_slot(slave, start);
    return false;
}

bool onewire_slave_send_bit(OneWireSlave* slave, bool value) {
    if(slave->error != OneWireSlaveErrorNone || !wait_slot(slave)) {
        return false;
    }
    const uint32_t start = now(slave);
    if(!value) {
        slave->bus->write(slave->context, false);
        wait_until(slave, start, TRDV);
        slave->bus->write(slave->context, true);
    }
    return end_slot(slave, start);
}

bool onewire_slave_send(OneWireSlave* slave, const uint8_t* data, size_t data_size) {
    for(size_t i = 0; i < data_size; i++) {
        for(int bit = 0; bit < 8; bit++) {
            if(!onewire_slave_send_bit(slave, (data[i] >> bit) & 1)) {
                return false;
            }
        }
    }
    return true;
}

bool onewire_slave_receive(OneWireSlave* slave, uint8_t* data, size_t data_size) {
    for(size_t i = 0; i < data_size; i++) {
        uint8_t value = 0;
        for(int bit = 0; bit < 8; bit++) {
            if(onewire_slave_receive_bit(slave)) {
                value |= (uint8_t)(1u << bit);
            }
            if(slave->error != OneWireSlaveErrorNone) {
                return false;
            }
        }
        data[i] = value;
    }
    return true;
}

/* After a reset low has ended: wait, then answer with a presence pulse. */
static bool presence(OneWireSlave* slave) {
    const uint32_t start = now(slave);
    wait_until(slave, start, TPDH);
    slave->bus->write(slave->context, false);
    wait_until(slave, start, TPDH + TPDL);
    slave->bus->write(slave->context, true);
    if(!wait_while(slave, false, TPDL_MAX - TPDL)) {
        slave->error = OneWireSlaveErrorPresenceConflict;
        return false;
    }
    return true;
}

void onewire_slave_on_edge(void* context) {
    OneWireSlave* slave = context;
    if(!slave->running || slave->busy || line(slave)) {
        return; /* an edge we already handled, or a glitch */
    }
    slave->busy = true;
    const uint32_t start = now(slave);
    /* The interrupt came a few microseconds after the edge, so the low
     * measured here is that much short: TRSTL_MIN leaves room for it. */
    if(wait_while(slave, false, TRSTL_MAX) && now(slave) - start >= TRSTL_MIN) {
        slave->error = OneWireSlaveErrorResetInProgress;
        while(slave->error == OneWireSlaveErrorResetInProgress) {
            slave->error = OneWireSlaveErrorNone;
            if(!slave->reset_callback || !slave->reset_callback(false, slave->reset_context)) {
                break;
            }
            if(!presence(slave)) {
                break;
            }
            uint8_t command;
            while(onewire_slave_receive(slave, &command, 1) && slave->command_callback &&
                  slave->command_callback(command, slave->command_context)) {
            }
        }
        if(slave->error == OneWireSlaveErrorNone && slave->result_callback) {
            slave->result_callback(slave->result_context);
        }
    }
    slave->busy = false;
}

void onewire_slave_set_overdrive(OneWireSlave* slave, bool set) {
    (void)slave;
    (void)set;
}

void onewire_slave_set_reset_callback(OneWireSlave* slave, OneWireSlaveResetCallback callback, void* context) {
    slave->reset_callback = callback;
    slave->reset_context = context;
}

void onewire_slave_set_command_callback(OneWireSlave* slave, OneWireSlaveCommandCallback callback, void* context) {
    slave->command_callback = callback;
    slave->command_context = context;
}

void onewire_slave_set_result_callback(OneWireSlave* slave, OneWireSlaveResultCallback result_cb, void* context) {
    slave->result_callback = result_cb;
    slave->result_context = context;
}

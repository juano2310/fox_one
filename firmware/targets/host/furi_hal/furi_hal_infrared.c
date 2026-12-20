#include <string.h>

#include <furi.h>
#include <furi_hal_infrared.h>

#include <infrared/infrared_signal.h>

/* A pretend remote: 0.7 s after each capture starts, one button "is pressed".
 * The first press is NEC, the second a signal of no known protocol, the third
 * Samsung32, and so on round. What would be sent is written to the log. */

#define SIM_PRESS_DELAY_MS 700u

static bool capturing;
static bool delivered;
static uint32_t capture_started;
static unsigned presses;

bool furi_hal_infrared_rx_start(void) {
    capturing = true;
    delivered = false;
    capture_started = furi_get_tick();
    return true;
}

size_t furi_hal_infrared_rx_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    static const int32_t unknown[] = {2400, -600, 1200, -600, 600, -600, 1200, -600, 600, -600, 600, -600, 1200};
    static int32_t signal[80];
    static size_t signal_size;
    static size_t signal_position;
    if(!capturing || delivered || furi_get_tick() - capture_started < SIM_PRESS_DELAY_MS) {
        furi_delay_ms(timeout_ms < 20 ? timeout_ms : 20);
        return 0;
    }
    if(signal_position == 0) {
        switch(presses++ % 3) {
        case 0:
            signal_size = infrared_encode(&(InfraredMessage){.protocol = "NEC", .address = 0x04, .command = 0x08}, signal, 79);
            break;
        case 1:
            signal_size = COUNT_OF(unknown);
            memcpy(signal, unknown, sizeof(unknown));
            break;
        default:
            signal_size = infrared_encode(&(InfraredMessage){.protocol = "Samsung32", .address = 0x07, .command = 0x02}, signal, 79);
            break;
        }
        signal[signal_size++] = -FURI_HAL_INFRARED_SILENCE_US;
    }
    /* Handed over in whatever pieces the caller has room for. */
    size_t count = signal_size - signal_position;
    if(count > max) {
        count = max;
    }
    memcpy(timings, signal + signal_position, count * sizeof(int32_t));
    signal_position += count;
    if(signal_position == signal_size) {
        signal_position = 0;
        delivered = true;
    }
    return count;
}

void furi_hal_infrared_rx_stop(void) {
    capturing = false;
}

bool furi_hal_infrared_tx(const int32_t* timings, size_t count, uint32_t carrier_hz, uint8_t duty_percent) {
    if(!timings || count == 0 || carrier_hz < 20000 || carrier_hz > 60000 || duty_percent == 0 || duty_percent > 50) {
        return false;
    }
    furi_hal_infrared_rx_stop();
    InfraredMessage message;
    if(infrared_decode(timings, count, &message)) {
        FURI_LOG_I("FuriHalInfrared", "TX %s address=%02lX command=%02lX", message.protocol,
            (unsigned long)message.address, (unsigned long)message.command);
    } else {
        FURI_LOG_I("FuriHalInfrared", "TX raw %u timings at %lu Hz", (unsigned)count, (unsigned long)carrier_hz);
    }
    furi_delay_ms(70);
    return true;
}

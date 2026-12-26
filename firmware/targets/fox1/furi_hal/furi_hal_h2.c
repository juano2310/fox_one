#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_h2.h>
#include <furi_hal_usb_cdc.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "furi_hal_resources.h"

#define TAG "FuriHalH2"

#define H2_UART UART_NUM_1
#define H2_BAUD 115200
#define H2_LINE_MAX 128
#define H2_BOOT_TIMEOUT_MS 2000
#define BRIDGE_CHUNK 256

static bool uart_ready;
static char version[24];

static volatile bool bridge_run;
static FuriThread* bridge_thread;

static void uart_open(void) {
    if(uart_ready) {
        return;
    }
    const uart_config_t config = {
        .baud_rate = H2_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    furi_check(uart_driver_install(H2_UART, 2048, 0, 0, NULL, 0) == ESP_OK);
    furi_check(uart_param_config(H2_UART, &config) == ESP_OK);
    furi_check(uart_set_pin(H2_UART, FOX_PIN_H2_UART_TX, FOX_PIN_H2_UART_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) == ESP_OK);
    uart_ready = true;
}

/* Restart the radio. With its boot pin held low through the reset it stays in
 * the ROM boot loader; otherwise it runs its firmware. */
static void reset_radio(bool into_loader) {
    gpio_set_level(FOX_PIN_H2_EN, 0);
    if(into_loader) {
        gpio_set_level(FOX_PIN_H2_BOOT, 0);
        gpio_set_direction(FOX_PIN_H2_BOOT, GPIO_MODE_OUTPUT);
    } else {
        gpio_set_direction(FOX_PIN_H2_BOOT, GPIO_MODE_INPUT);
        gpio_set_pull_mode(FOX_PIN_H2_BOOT, GPIO_PULLUP_ONLY);
    }
    furi_delay_ms(50);
    uart_flush_input(H2_UART);
    gpio_set_level(FOX_PIN_H2_EN, 1);
    if(into_loader) {
        furi_delay_ms(100); /* the pin is sampled as the chip leaves reset */
        gpio_set_direction(FOX_PIN_H2_BOOT, GPIO_MODE_INPUT);
        gpio_set_pull_mode(FOX_PIN_H2_BOOT, GPIO_PULLUP_ONLY);
    }
}

/* One line from the radio, without the line end. False on timeout. */
static bool read_line(char* line, size_t size, uint32_t deadline) {
    size_t length = 0;
    for(;;) {
        const uint32_t now = furi_get_tick();
        if((int32_t)(deadline - now) <= 0) {
            return false;
        }
        uint8_t byte;
        if(uart_read_bytes(H2_UART, &byte, 1, pdMS_TO_TICKS(deadline - now)) != 1) {
            return false;
        }
        if(byte == '\n') {
            line[length] = '\0';
            return true;
        }
        if(byte != '\r' && length < size - 1) {
            line[length++] = (char)byte;
        }
    }
}

static void remember_version(const char* line, void* context) {
    UNUSED(context);
    if(strncmp(line, "pong ", 5) == 0) {
        strlcpy(version, line + 5, sizeof(version));
    }
}

bool furi_hal_h2_command(const char* command, FuriHalH2LineCallback callback, void* context, uint32_t timeout_ms) {
    if(!uart_ready || bridge_run) {
        return false;
    }
    char line[H2_LINE_MAX];
    uart_flush_input(H2_UART);
    uart_write_bytes(H2_UART, command, strlen(command));
    uart_write_bytes(H2_UART, "\n", 1);
    const uint32_t deadline = furi_get_tick() + timeout_ms;
    while(read_line(line, sizeof(line), deadline)) {
        if(line[0] != '$') {
            continue; /* boot messages and the like */
        }
        if(strcmp(line, "$done") == 0) {
            return true;
        }
        if(callback) {
            callback(line + 1, context);
        }
        if(strncmp(line, "$pong", 5) == 0) {
            return true;
        }
        if(strncmp(line, "$error", 6) == 0) {
            return false;
        }
    }
    return false;
}

bool furi_hal_h2_start(void) {
    uart_open();
    version[0] = '\0';
    reset_radio(false);
    const uint32_t deadline = furi_get_tick() + H2_BOOT_TIMEOUT_MS;
    while((int32_t)(deadline - furi_get_tick()) > 0) {
        if(furi_hal_h2_command("ping", remember_version, NULL, 250)) {
            FURI_LOG_I(TAG, "Radio up: %s", version);
            return true;
        }
    }
    FURI_LOG_W(TAG, "Radio does not answer: has firmware/h2 been loaded?");
    gpio_set_level(FOX_PIN_H2_EN, 0);
    return false;
}

void furi_hal_h2_stop(void) {
    furi_hal_h2_bridge_stop();
    gpio_set_level(FOX_PIN_H2_EN, 0);
}

const char* furi_hal_h2_get_version(void) {
    return version;
}

/* ---- flashing bridge ----
 *
 * The bridge takes the board's USB serial port (furi_hal_usb_cdc.h) like any
 * app: the log stops reaching it until the bridge closes. The computer's DTR
 * and RTS do not reach the radio (the bridge holds it in its boot loader
 * already), so esptool's reset attempts do nothing. */

#define BRIDGE_CDC_IF 0

/* No callbacks: the worker polls. Setting them is what takes the port. */
static CdcCallbacks bridge_callbacks;

static int32_t bridge_worker(void* context) {
    UNUSED(context);
    uint8_t* buffer = malloc(BRIDGE_CHUNK);
    furi_check(buffer);
    while(bridge_run) {
        int32_t count = furi_hal_cdc_receive(BRIDGE_CDC_IF, buffer, BRIDGE_CHUNK);
        if(count > 0) {
            uart_write_bytes(H2_UART, buffer, (size_t)count);
        }
        count = uart_read_bytes(H2_UART, buffer, BRIDGE_CHUNK, pdMS_TO_TICKS(2));
        if(count > 0) {
            furi_hal_cdc_send(BRIDGE_CDC_IF, buffer, (uint16_t)count);
        }
    }
    free(buffer);
    return 0;
}

bool furi_hal_h2_bridge_start(void) {
    if(bridge_run) {
        return true;
    }
    uart_open();
    FURI_LOG_W(TAG, "Flashing bridge on: this log stops until it is closed");
    furi_hal_cdc_set_callbacks(BRIDGE_CDC_IF, &bridge_callbacks, NULL);
    reset_radio(true);
    bridge_run = true;
    bridge_thread = furi_thread_alloc_ex("H2Bridge", 3072, bridge_worker, NULL);
    furi_thread_set_priority(bridge_thread, FuriThreadPriorityHigh);
    furi_thread_start(bridge_thread);
    return true;
}

void furi_hal_h2_bridge_stop(void) {
    if(!bridge_run) {
        return;
    }
    bridge_run = false;
    furi_thread_join(bridge_thread);
    furi_thread_free(bridge_thread);
    bridge_thread = NULL;
    furi_hal_cdc_set_callbacks(BRIDGE_CDC_IF, NULL, NULL); /* the port goes back to the log */
    FURI_LOG_I(TAG, "Flashing bridge off");
    reset_radio(false);
}

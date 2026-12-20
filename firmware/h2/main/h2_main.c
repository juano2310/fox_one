/* Fox One 802.15.4 radio (ESP32-H2).
 *
 * The main processor sends one command per line on UART0 (115200 8N1) and
 * this firmware answers with lines that start with '$', ending in "$done":
 *
 *   ping     $pong fox-h2 <version>
 *   scan     one "$beacon ch=<n> pan=<hex> addr=<hex> rssi=<dBm> lqi=<n>
 *            permit=<0|1> proto=<zigbee|thread|other>" per network that
 *            answers a beacon request on channels 11 to 26, then "$done"
 *   energy   one "$energy ch=<n> dbm=<n>" per channel, then "$done"
 *
 * Anything else gets "$error unknown command". Lines that do not start with
 * '$' (the boot ROM's banner, for one) are not part of the protocol.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "esp_ieee802154.h"
#include "esp_phy_init.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "soc/uart_pins.h"

#define H2_VERSION "0.1.0"
#define LINK_UART UART_NUM_0
#define LINK_BAUD 115200
#define CHANNEL_FIRST 11
#define CHANNEL_LAST 26
#define BEACON_WAIT_MS 150
#define ENERGY_SYMBOLS 1250 /* 20 ms at 16 us per symbol */
#define NETWORKS_MAX 32

typedef struct {
    uint8_t channel;
    uint16_t pan;
    uint8_t address[8];
    uint8_t address_size; /* 2 or 8 */
    int8_t rssi;
    uint8_t lqi;
    bool permit_join;
    uint8_t protocol; /* the first byte of the beacon payload; 0xFF if there is none */
} Beacon;

static QueueHandle_t beacon_queue;
static SemaphoreHandle_t energy_done;
static volatile int8_t energy_dbm;

/* ---- radio callbacks (interrupt context) ---- */

/* frame[0] is the length of what follows, including the two checksum bytes. */
static bool parse_beacon(const uint8_t* frame, Beacon* beacon) {
    const uint8_t length = frame[0];
    if(length < 9) {
        return false;
    }
    const uint16_t control = (uint16_t)(frame[1] | (frame[2] << 8));
    const uint8_t type = control & 0x07;
    const uint8_t destination_mode = (control >> 10) & 0x03;
    const uint8_t source_mode = (control >> 14) & 0x03;
    if(type != 0 || destination_mode != 0 || (source_mode != 2 && source_mode != 3)) {
        return false; /* not a beacon, or not one with a source address */
    }
    const uint8_t* payload_end = frame + 1 + length - 2;
    const uint8_t* cursor = frame + 4; /* past control and sequence number */
    beacon->pan = (uint16_t)(cursor[0] | (cursor[1] << 8));
    cursor += 2;
    beacon->address_size = source_mode == 2 ? 2 : 8;
    if(cursor + beacon->address_size + 2 > payload_end) {
        return false;
    }
    for(uint8_t i = 0; i < beacon->address_size; i++) {
        beacon->address[i] = cursor[beacon->address_size - 1 - i]; /* most significant byte first */
    }
    cursor += beacon->address_size;
    const uint16_t superframe = (uint16_t)(cursor[0] | (cursor[1] << 8));
    beacon->permit_join = (superframe >> 15) & 1;
    cursor += 2;
    /* Guaranteed time slots, then pending addresses: both are lists with a one-byte header. */
    beacon->protocol = 0xFF;
    if(cursor < payload_end) {
        const uint8_t slots = cursor[0] & 0x07;
        cursor += 1 + (slots ? 1 + slots * 3 : 0);
    }
    if(cursor < payload_end) {
        const uint8_t pending = cursor[0];
        cursor += 1 + (pending & 0x07) * 2 + ((pending >> 4) & 0x07) * 8;
    }
    if(cursor < payload_end) {
        beacon->protocol = cursor[0];
    }
    return true;
}

void esp_ieee802154_receive_done(uint8_t* frame, esp_ieee802154_frame_info_t* frame_info) {
    Beacon beacon = {0};
    BaseType_t woken = pdFALSE;
    if(parse_beacon(frame, &beacon)) {
        beacon.channel = frame_info->channel;
        beacon.rssi = frame_info->rssi;
        beacon.lqi = frame_info->lqi;
        xQueueSendFromISR(beacon_queue, &beacon, &woken);
    }
    esp_ieee802154_receive_handle_done(frame);
    portYIELD_FROM_ISR(woken);
}

void esp_ieee802154_energy_detect_done(int8_t power) {
    BaseType_t woken = pdFALSE;
    energy_dbm = power;
    xSemaphoreGiveFromISR(energy_done, &woken);
    portYIELD_FROM_ISR(woken);
}

/* ---- link ---- */

static void reply(const char* format, ...) __attribute__((format(printf, 1, 2)));

static void reply(const char* format, ...) {
    char line[128];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof(line) - 1, format, args);
    va_end(args);
    if(length < 0) {
        return;
    }
    if(length > (int)sizeof(line) - 2) {
        length = sizeof(line) - 2;
    }
    line[length++] = '\n';
    uart_write_bytes(LINK_UART, line, (size_t)length);
}

/* ---- commands ---- */

static void command_scan(void) {
    static Beacon found[NETWORKS_MAX];
    static uint8_t sequence;
    size_t count = 0;
    Beacon beacon;
    for(uint8_t channel = CHANNEL_FIRST; channel <= CHANNEL_LAST; channel++) {
        /* A beacon request: MAC command 0x07 to every device on every network. */
        uint8_t request[] = {10, 0x03, 0x08, sequence++, 0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0, 0};
        xQueueReset(beacon_queue);
        esp_ieee802154_set_channel(channel);
        esp_ieee802154_transmit(request, false);
        const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(BEACON_WAIT_MS);
        for(;;) {
            const TickType_t now = xTaskGetTickCount();
            if(now >= deadline || xQueueReceive(beacon_queue, &beacon, deadline - now) != pdTRUE) {
                break;
            }
            bool known = false;
            for(size_t i = 0; i < count && !known; i++) {
                known = found[i].channel == beacon.channel && found[i].pan == beacon.pan &&
                        memcmp(found[i].address, beacon.address, sizeof(beacon.address)) == 0;
            }
            if(!known && count < NETWORKS_MAX) {
                found[count++] = beacon;
            }
        }
    }
    esp_ieee802154_sleep();
    for(size_t i = 0; i < count; i++) {
        const Beacon* b = &found[i];
        char address[17];
        for(uint8_t j = 0; j < b->address_size; j++) {
            snprintf(address + j * 2, 3, "%02X", b->address[j]);
        }
        const char* protocol = b->protocol == 0x00 ? "zigbee" : (b->protocol == 0x03 ? "thread" : "other");
        reply("$beacon ch=%u pan=%04X addr=%s rssi=%d lqi=%u permit=%u proto=%s", b->channel, b->pan, address, b->rssi,
            b->lqi, b->permit_join ? 1 : 0, protocol);
    }
    reply("$done");
}

static void command_energy(void) {
    for(uint8_t channel = CHANNEL_FIRST; channel <= CHANNEL_LAST; channel++) {
        esp_ieee802154_set_channel(channel);
        xSemaphoreTake(energy_done, 0);
        if(esp_ieee802154_energy_detect(ENERGY_SYMBOLS) == ESP_OK && xSemaphoreTake(energy_done, pdMS_TO_TICKS(200)) == pdTRUE) {
            reply("$energy ch=%u dbm=%d", channel, energy_dbm);
        }
    }
    esp_ieee802154_sleep();
    reply("$done");
}

static void handle_command(const char* command) {
    if(strcmp(command, "ping") == 0) {
        reply("$pong fox-h2 " H2_VERSION);
    } else if(strcmp(command, "scan") == 0) {
        command_scan();
    } else if(strcmp(command, "energy") == 0) {
        command_energy();
    } else if(command[0] != '\0') {
        reply("$error unknown command");
    }
}

void app_main(void) {
    esp_err_t err = nvs_flash_init(); /* the radio keeps its calibration there */
    if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    const uart_config_t uart_config = {
        .baud_rate = LINK_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(LINK_UART, 1024, 1024, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(LINK_UART, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(LINK_UART, U0TXD_GPIO_NUM, U0RXD_GPIO_NUM, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    beacon_queue = xQueueCreate(16, sizeof(Beacon));
    energy_done = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(esp_ieee802154_enable());
    esp_ieee802154_set_promiscuous(true); /* beacons from any network */
    esp_ieee802154_set_rx_when_idle(true); /* listen as soon as the request has gone out */
    esp_ieee802154_set_txpower(10);
    esp_ieee802154_sleep();

    char line[32];
    size_t length = 0;
    for(;;) {
        uint8_t byte;
        if(uart_read_bytes(LINK_UART, &byte, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if(byte == '\n' || byte == '\r') {
            line[length] = '\0';
            handle_command(line);
            length = 0;
        } else if(length < sizeof(line) - 1) {
            line[length++] = (char)byte;
        } else {
            length = 0; /* too long to be a command */
        }
    }
}

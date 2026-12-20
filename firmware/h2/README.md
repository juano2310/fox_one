# Fox One 802.15.4 radio (ESP32-H2)

A small firmware for the board's ESP32-H2. It has no logic of its own: the main
processor sends one text command per line over a UART and reads the answers.
The Zigbee / Thread app (`../applications/main/ieee802154`) is the user of it,
through `furi_hal_h2`.

| Command | Answer |
|---|---|
| `ping` | `$pong fox-h2 <version>` |
| `scan` | A beacon request on each of channels 11 to 26. One `$beacon ch= pan= addr= rssi= lqi= permit= proto=` line per network that answers, then `$done` |
| `energy` | One `$energy ch= dbm=` line per channel, then `$done` |

UART0 (GPIO24 TX, GPIO23 RX), 115200 8N1. Logging is switched off so nothing
else appears on that line.

## Build and load

Requires ESP-IDF v5.5. The module has no USB connection on the board, so it is
loaded through the main processor's bridge: see "The second radio" in
`../README.md`.

```
idf.py set-target esp32h2
idf.py -p <port> -b 115200 flash
```

The build was verified with ESP-IDF v5.5.6. It has not run on hardware.

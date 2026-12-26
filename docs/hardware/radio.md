# Sub-GHz, 125 kHz RFID and iButton

This page covers the firmware's radio and contact interfaces: the two CC1101
Sub-GHz radios, the EM4095 125 kHz reader and the iButton 1-Wire contacts. It
describes what is implemented, how close each part is to Flipper Zero's API,
what the hardware cannot do, and what still has to be checked on a board.

The APIs use Flipper's names, signatures, enums and behaviour wherever the
hardware allows it, so Flipper code ports with few changes. Additions that
exist only on Fox One are marked "Fox". Code that needs furi or the HAL lives
in `firmware/applications/drivers/`. Headers sit at Flipper's paths under
`firmware/lib/`. Portable code (presets, the TX shaper, T5577 sequences,
ProtocolDict, 1-Wire byte level, slave and blank procedures, file formats)
lives in `firmware/lib/` and has unit tests.

**Nothing on this page has run on a board yet.** Everything below was tested
in the host build only: unit tests and the simulated hardware in
`firmware/targets/host`.

## Sub-GHz

### Hardware

| | 433 radio | 915 radio |
|---|---|---|
| Chip | CC1101 | CC1101 |
| Bands covered | 300–348 and 387–464 MHz | 779–928 MHz |
| GDO0 (async data) | GPIO4 | GPIO6 |
| CS | GPIO10 | GPIO9 |

Flipper's API assumes one radio, and Fox One has two. The HAL hides the
difference:

- Presets, register tables and the PATABLE are written to both radios.
- `set_frequency` picks the radio whose band holds the frequency and idles
  the other.
- Every later call (rx, tx, packets, RSSI, async) goes to the selected radio.
- `furi_hal_subghz_get_radio()` (Fox) reports which radio is selected.

Transmitting is limited by `furi_hal_subghz_is_tx_allowed()` (Fox) to
304.10–321.95, 433.05–434.79, 868.00–868.60 and 902–928 MHz. Flipper uses a
region table here. `is_frequency_valid` only checks that a radio can tune to
the frequency.

### `furi_hal_subghz` compatibility

| Flipper function | Fox One |
|---|---|
| `init`, `sleep`, `reset`, `idle`, `shutdown` | Same. Both radios |
| `load_custom_preset` (pairs, `0,0`, 8-byte PATABLE) | Same format. Both radios |
| `load_registers`, `load_patable` | Same. Both radios |
| `set_frequency`, `set_frequency_and_path`, `is_frequency_valid` | Same. Also selects the radio |
| `set_path` | Accepted, no effect: each radio has a single fixed antenna path |
| `rx`, `tx` (returns bool) | Same. `tx` refuses frequencies outside the TX bands |
| `get_rssi` (float dBm), `get_lqi` | Same |
| `write_packet`, `read_packet`, `rx_pipe_not_empty`, `is_rx_data_crc_valid`, `flush_rx`, `flush_tx` | Same. Packets are 1–63 bytes with a length byte |
| `start_async_rx(callback, ctx)`, `stop_async_rx` | Same callback (`level`, `duration` µs). Called from a thread that empties the RMT capture of GDO0, not from an interrupt |
| `start_async_tx(callback, ctx)`, `is_async_tx_complete`, `stop_async_tx` | Same `LevelDuration` callback, called from the RMT refill interrupt. Flipper's rules apply: leading lows are dropped, `wait` holds 999 µs, `reset` ends the signal |
| `dump_state` | Logs both radios' part and version |
| `set_async_mirror_pin`, `get_data_gpio` | Accepted, return nothing (`NULL`). The data pins belong to the RMT |
| Fox: `probe`, `get_radio`, `is_tx_allowed` | Radio check, selected radio, TX band check |
| Fox: `capture_start/read/stop`, `tx_timings` | The built-in Sub-GHz app's capture and send helpers |

All 7 of Flipper's presets are available (`lib/subghz/devices/cc1101_configs.c`):

- OOK 270 and OOK 650 kHz bandwidth
- 2-FSK with 2.38 and 47.6 kHz deviation
- MSK 99.97 kb/s
- GFSK 9.99 kb/s

`subghz_device_cc1101_preset_by_name()` maps Flipper's `.sub` preset names to
these tables.

### `subghz_devices_*`

| Name | Result |
|---|---|
| `"cc1101_int"` | Both CC1101s behind the HAL above |
| `"cc1101_ext"` | `NULL`: there is no external module port |

Every `subghz_devices_*` call accepts `NULL` and does nothing, returning
false, 0 or `NULL`. A Flipper app can therefore probe
`subghz_devices_is_connect(subghz_devices_get_by_name("cc1101_ext"))` without
crashing.

### Not done

- Flipper's protocol decoders/encoders (`lib/subghz/protocols`) and the
  `SubGhzWorker`/`SubGhzTxRxWorker` are not ported. Fox's own Princeton decoder
  is what the built-in app uses.
- RAW recording is not implemented.
- The Flipper-style async RX callback runs from a thread. Each level arrives
  a few milliseconds late, but the durations are exact (RMT timestamps).

## 125 kHz RFID

### Hardware

The front end is an EM4095 on its own 5 V supply. It makes the field at the
antenna's resonance (125 kHz) and outputs the tag's demodulated signal
(DEMOD_OUT). Its MOD input switches the field off.

| Can | Cannot |
|---|---|
| Read ASK tags (EM4100 family) | Emulate a tag: the EM4095 drives a field, it cannot load another reader's |
| Write T5577 tags by field gaps | Sense another reader's field (no pickup coil) |
| | Run at another frequency (no 134.2 kHz FDX-B tuning, no 62.5 kHz PSK carrier) |
| | Demodulate PSK or FSK (the EM4095 output is AM only) |

### `furi_hal_rfid` compatibility

| Flipper function | Fox One |
|---|---|
| `init`, `pins_reset` | Field off, front end powered down |
| `tim_read_start(freq, duty)` | Field on, 125 kHz. Logs a warning if `freq` is more than 2 kHz off. Blocks about 70 ms while the supply settles |
| `tim_read_pause`, `tim_read_continue` | MOD keys the field off and on |
| `tim_read_stop` | Field off |
| `tim_read_capture_start(cb, ctx)`, `tim_read_capture_stop` | DEMOD_OUT levels and durations, from a capture thread |
| `pin_pull_release`, `pin_pull_pulldown`, `set_read_period`, `set_read_pulse` | Accepted, no effect |
| `field_detect_start/stop`, `field_is_present` | Always "no field", frequency 0 |
| `tim_emulate*`, `comp_*`, DMA emulate | Not provided |
| Fox: `modulate(timings, count)` | Plays a field sequence on MOD with the RMT (1 µs resolution) |
| Fox: `read_start/read/read_stop` | The built-in app's raw capture |

### Library

| Flipper API | Fox One |
|---|---|
| `t5577_write`, `t5577_write_with_pass`, `t5577_write_with_mask` | Same. The whole write is built as one field sequence, using Flipper's timings (Tc = 8 µs: start gap 30, write gap 18, 0 = 24, 1 = 56, program 700, wait 400), and played by the RMT |
| `protocol_dict_*` | Same API. Every decoder sees every level; the first to finish wins |
| `lfrfid_protocols[]` (26 protocols, Flipper's order and ids) | EM4100, EM4100/32, EM4100/16: decode, encode, render, T5577 write data. The other 23: name, manufacturer and data size only, so their files load and save but they do not decode or write |
| `lfrfid_dict_file_save/load` | Flipper's `.rfid` format (`Key type`, `Data`). Format 1 only, as on Flipper |
| `LFRFIDWorker` read | ASK, Flipper's validation count (3 identical reads). `PSKOnly` reports `ReadStartPSK` and then reads nothing. `Auto` stays on ASK |
| `LFRFIDWorker` write | T5577 write, then read back for up to 2 s, with Flipper's callbacks (`OK`, `FobCannotBeWritten` after 5 bad reads, `TooLongToWrite` after 10 s). EM4305 requests are skipped |
| `LFRFIDWorker` emulate | Logs that it is not possible and waits for stop |
| `LFRFIDWorker` read raw / emulate raw | The callback is called with `FileError` |

The RFID app can write a saved tag to a T5577 (Saved, then a tag, then
Write).

## iButton

### Hardware

The iButton contact is GPIO44, open drain with an external pull-up. It
carries standard-speed 1-Wire only.

### Compatibility

| Flipper API | Fox One |
|---|---|
| `furi_hal_ibutton_init`, `pin_configure`, `pin_reset`, `pin_write` | Same |
| `furi_hal_ibutton_emulate_start/set_next/stop` (timer emulation for Cyfral/Metakom) | Not provided |
| Fox: `pin_read`, `onewire_reset/write_bit/read_bit`, `slave_start/stop`, `time_us`, `read_rom` | The line primitives the 1-Wire library runs on |
| `onewire_host_*` | Same API, including search and target search. `set_overdrive` and `set_timings_tm01x` have no effect. `onewire_host_alloc` ignores the pin |
| `onewire_slave_*` | Same API, standard speed. `set_overdrive` has no effect |
| `maxim_crc8` | Same |
| `rw1990_write_v1/v2`, `tm2004_write` | Same procedures and timings |
| `ibutton_key_*` | Same |
| `ibutton_protocols_*` | See below |
| `ibutton_worker_*` | Same modes and callbacks. `write_copy` reports `CannotWrite` |

| Protocol (Flipper id) | Read | Write | Emulate | File |
|---|---|---|---|---|
| DS1990 (0) | Yes | RW1990 v1, RW1990 v2, RW2004/TM2004 blanks, tried in Flipper's order | READ ROM (0x33, 0x0F), SEARCH ROM (0xF0) | Load and save |
| DS1992 (1), DS1996 (2), DS1971 (3) | As DSGeneric (ROM only) | No | No | Not loaded (memory dumps) |
| DSGeneric (4) | Any other family code | No | Like a DS1990 | Load and save |
| Cyfral (5), Metakom (6) | No | No | No | Not loaded |

The `.ibtn` format is format 2 (`Protocol`, `Rom Data`) when saving. Loading
also accepts format 1 (`Key type: Dallas`, `Data`). TM01x blanks are not
tried, because they need Flipper's other timing set.

The iButton app reads a key and offers Save (to `/ext/ibutton/`), Write and
Emulate.

### Emulation timing risk

Emulation follows Flipper's design:

1. A falling edge on the contact triggers an interrupt.
2. The handler times the reset pulse and sends the presence pulse.
3. It then runs the whole exchange (command, ROM or search bits) inside the
   interrupt, polling the line against `esp_timer`.

A READ ROM takes about 5 ms and a SEARCH ROM about 15 ms. For that long, the
core that installed the GPIO interrupt service runs nothing else. Risks:

- **Interrupt latency.** On the ESP32-S3 the GPIO interrupt arrives a few
  microseconds after the edge. This only shortens the measured reset pulse
  (the threshold is 270 µs, a reset lasts at least 480 µs). After that,
  everything is polled.
- **Higher-priority interrupts.** Wi-Fi or Bluetooth on the same core, or the
  flash cache being disabled during flash writes, can stall the poll for tens
  of microseconds. A 0 bit sent to the reader is held for 35 µs and must
  cover its sample point at about 15 µs, so a stall of more than about 15 µs
  at the start of a slot corrupts that bit. If readers reject the key, move
  the GPIO interrupt service to the core that is not running the radio stack,
  or put the slave code in IRAM.
- **Other interrupts.** They are delayed by up to one exchange (about 15 ms),
  which is well under the interrupt watchdog's limit.

## What needs a board

| Item | What to check |
|---|---|
| CC1101 presets on both radios | Register writes read back. RSSI and LQI are sensible on both bands |
| Radio selection | `set_frequency` at 315, 433.92 and 868.35 MHz selects the expected chip. The other chip is idle |
| Packet mode | `write_packet`/`read_packet` between two boards (or a Flipper) with the GFSK and MSK presets |
| Async RX | Durations match a known remote (compare with the built-in Princeton read) |
| Async TX | The RMT simple-encoder refill keeps up at short durations (under 100 µs) with no gaps. Output matches on a logic analyser |
| EM4095 field | Settle time (70 ms), DEMOD_OUT polarity, read range |
| T5577 writes | MOD inversion (GPIO high = field on), gap depth and length on a scope. A blank T5577 takes an EM4100 config and reads back. Field gaps of 144 µs (18 Tc) may need tuning for this antenna's Q |
| iButton master | RW1990 v1/v2 and TM2004 blanks take a ROM. 5 V or 3.3 V supply on the contact as the blanks need |
| iButton slave | An intercom or a Flipper reads the emulated key with READ ROM and SEARCH ROM. Watch the timing risks above |

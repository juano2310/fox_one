# Fox One firmware

Firmware for the Fox One board (ESP32-S3-MINI-1), built on ESP-IDF. It follows
the architecture and the application structure of
[flipperzero-firmware](https://github.com/flipperdevices/flipperzero-firmware),
with one change: nothing draws. Every view is described to the phone app and the
phone sends back what the user did. The link is specified in
[`../docs/PROTOCOL.md`](../docs/PROTOCOL.md).

## Layout

| Path | Flipper equivalent | What it holds |
|---|---|---|
| `furi/` | `furi/` | Core: threads, mutexes, queues, timers, pubsub, records, strings. On the board it wraps FreeRTOS |
| `targets/furi_hal_include/` | `targets/furi_hal_include/` | The hardware API every target implements |
| `targets/fox1/furi_hal/` | `targets/f7/furi_hal/` | The board: pin map, buses, BLE, USB, both CC1101s, PN532, SD card, fuel gauge |
| `targets/host/` | none | A PC build with simulated hardware, for tests |
| `lib/` | `lib/` | Hardware-independent code: CC1101 and PN532 drivers, the Flipper file format, Sub-GHz, infrared and RFID protocols, JSON and frame codec |
| `applications/services/` | `applications/services/` | `bt`, `rpc`, `gui`, `storage`, `power`, `notification`, `loader` |
| `applications/main/` | `applications/main/` | `subghz`, `nfc`, `lfrfid`, `infrared`, `ibutton`, `ieee802154`, `archive` |
| `applications/settings/` | `applications/settings/` | `about` |
| `applications/debug/` | `applications/debug/` | `view_gallery`, `bt_hid` (Bluetooth Keyboard) |
| `scripts/fam.py` | `scripts/fbt` (the manifest part) | Turns the `application.fam` files into the app registry |
| `main/` | `targets/f7/src/main.c` | `app_main`: `furi_init`, `furi_hal_init`, `flipper_init` |
| `h2/` | none | A second ESP-IDF project: the firmware of the ESP32-H2 radio |

## What replaces the screen

In Flipper, a view module draws on a canvas and handles key presses. Here a view
module has two callbacks instead:

- **serialize** writes the view as JSON (`{"type":"submenu","items":[...]}`).
- **event** receives what the user did (`select`, `button`, `text`, `change`,
  `ok`, `back`).

Two small extensions: `variable_item_list_set_header`, and
`variable_item_set_values_text_callback`, which names all of a settings row's
values so the phone can offer them in one list.

Everything above the view modules is used the way it is in Flipper:
`ViewDispatcher`, `SceneManager`, `Submenu`, `DialogEx`, `Popup`, `TextInput`,
`VariableItemList`, `TextBox`, `Loading`. An app written against them does not
know it has no screen.

The `gui` service forwards the current view to the `rpc` service, which frames
it and hands it to `bt`. The `loader` service starts one application at a time
and reports the app list, so the phone's launcher is built from the firmware.

## Build and flash

Requires ESP-IDF v5.5. The build was verified with v5.5.6.

```
cd firmware
idf.py set-target esp32s3
idf.py build
```

The USB-C port is the firmware's own USB device (TinyUSB): a serial port that
carries the log, and a keyboard/mouse for apps. See
[`../docs/hardware/usb.md`](../docs/hardware/usb.md). That serial port cannot
reset the chip, so esptool's automatic reset does not work and flashing needs
the ROM download mode:

1. Hold BOOT, press and release RESET, release BOOT. The board appears as the
   ESP32-S3's "USB JTAG/serial debug unit" (`303A:1001`), on another port than
   Fox One's serial port.
2. `idf.py -p <download port> flash`. esptool restarts the chip when it is
   done (or press RESET).
3. `idf.py -p <Fox One port> monitor` shows the log, starting with the last
   2 KB printed before the terminal opened.

A build directory made before the switch to TinyUSB keeps the old console
setting in `sdkconfig`: delete `sdkconfig` (or run `idf.py fullclean` and delete
it) so `sdkconfig.defaults` applies again.

## Test without the board

`targets/host` compiles the same furi API on POSIX threads, the same services
and the same applications, with simulated hardware and a TCP socket on
`127.0.0.1:7341` in place of BLE. It needs a C compiler, `make` and `python3` on
Linux or macOS (WSL on Windows). The host build closes an app left without a
phone after 3 s instead of 5 minutes, so the test can check it.

```
make -C targets/host test     # unit tests, then the end-to-end test
make -C targets/host run      # leave it running to poke at it
```

`scripts/host_test.py` connects the way the phone does and walks through every
application: framing errors, the app list, each view type, text round trips, a
simulated remote, IR remote, RFID tag, NFC card and iButton key, saving and
deleting files and checking them byte for byte against Flipper's formats,
sending, the 802.15.4 scan, reconnecting while an app runs, and fast start and
stop cycles. The unit tests cover the decoders and encoders with skewed timing,
noise and damaged files.

## Bluetooth pairing

The link is encrypted and a phone has to pair before the firmware accepts
anything from it. The board makes a six-digit pairing code on first boot, keeps
it in flash and prints it on the USB log at every start:

```
W FuriHalBt: Bluetooth pairing code: 493027
```

The phone asks for that code the first time it connects and stores the bond, so
later connections need nothing. A paired phone can read the code in About, for
adding a second phone. A computer that uses Fox One as a Bluetooth keyboard
(an app running the HID profile) pairs with the same code. `idf.py erase-flash`
forgets every bond and makes a new code.

## The second radio (ESP32-H2)

`h2/` is the firmware of the board's ESP32-H2, which gives the Zigbee / Thread
app its 802.15.4 radio. The module is empty when new and has no USB port of its
own, so it is loaded through the main processor:

1. On the phone, open Zigbee / Thread, Radio firmware, Open bridge.
2. On the computer, on Fox One's serial port (the one that shows the log):

   ```
   cd firmware/h2
   idf.py set-target esp32h2
   idf.py -p <port> -b 115200 flash
   ```

3. Press Done on the phone.

While the bridge is open the serial port carries the H2's boot loader instead of
the board's log. The speed must stay at 115200. The radio is already in its boot
loader, so esptool's reset attempts have no effect and are not needed.

## Status

| Part | State |
|---|---|
| Link, `rpc`, `gui`, `loader`, view modules | Working in the host build |
| Bluetooth | Passkey pairing, bonding, encrypted link. HID profile (keyboard, mouse, media keys) for a second device while the phone stays linked: [docs/hardware/bluetooth.md](../docs/hardware/bluetooth.md) |
| Sub-GHz | Read decodes Princeton keys (PT2262, EV1527 and the like). Save, Saved, Send and Delete on `.sub` files. RSSI meter and radio probe. Flipper's `furi_hal_subghz` API (presets, custom presets, packets, async RX/TX) and `subghz_devices` over both radios |
| Infrared | Learn, save to `.ir` remote files, send. NEC, NECext and Samsung32 are decoded; other signals are kept and sent raw |
| 125 kHz RFID | Reads EM4100 tags, keeps them as `.rfid` files and writes them to T5577 tags. Flipper's `furi_hal_rfid`, `t5577`, ProtocolDict and `LFRFIDWorker` APIs |
| NFC | Reads the UID, ATQA and SAK of an ISO 14443-A card through the PN532 |
| iButton | Reads a 1-Wire key, saves it as a `.ibtn` file, writes it to RW1990/RW2004/TM2004 blanks and emulates a DS1990. Flipper's `one_wire`, `ibutton_protocols` and `iButtonWorker` APIs |
| Zigbee / Thread | Lists the networks that answer a beacon request and measures channel energy |
| Files | Browses the SD card |
| USB | Serial port with the log, keyboard, mouse and media keys for apps (Flipper's `furi_hal_usb*` API) |

Saved files use Flipper's formats and folders (`/subghz`, `/infrared`,
`/lfrfid`, `/ibutton`), so cards can be swapped with a Flipper. Files of a kind this
firmware does not handle yet are listed and refused with a message.

### What works where

The board build compiles without warnings and the libraries and applications
pass the host tests, but **nothing has run on the board yet**. Everything in
`targets/fox1` is untested against the real parts: BLE and pairing, the pulse
capture and playback on the RMT peripheral that Sub-GHz, infrared and RFID
share, the CC1101 and EM4095 settings, the H2 link and its flashing bridge, the USB
device and the log on its serial port.
Expect to tune timing and levels at bring-up.

### Limits

- Sub-GHz knows one protocol and one modulation (on/off keying). Rolling codes,
  FSK and raw recordings are not handled.
- Sending is limited to 304.10 to 321.95, 433.05 to 434.79, 868.00 to 868.60
  and 902 to 928 MHz. Which of those you may use depends on where you are.
- The RFID front end is a reader. Tags are read, stored and written to
  T5577s, not emulated; only the EM4100 family is decoded.
- iButton handles Dallas ROMs (DS1990 and compatibles), not memory keys or
  Cyfral/Metakom.

What the radio and contact APIs cover, how they map to Flipper's and what
needs checking on a board: [docs/hardware/radio.md](../docs/hardware/radio.md).
- Infrared has no universal remotes library.
- NFC stops at the card's identity; it does not read or emulate card contents.
- The Zigbee / Thread app observes. It does not join networks or decode traffic.

## Adding an application

1. Create `applications/main/<appid>/` with the sources and an `application.fam`:

   ```python
   App(
       appid="myapp",
       name="My App",
       apptype=FlipperAppType.APP,
       entry_point="myapp_app",
       requires=["gui"],
       stack_size=4 * 1024,
       icon="myapp",
       order=70,
   )
   ```

2. Write `int32_t myapp_app(void* p)`. Open the `gui` record, allocate a
   `ViewDispatcher` and the view modules, attach, switch to a view and call
   `view_dispatcher_run`. `applications/main/lfrfid/lfrfid.c` is the smallest
   example, `applications/main/subghz/` shows scenes split across files.
3. Build. Sources are found by globbing and the manifest adds the app to the
   registry, so no build file needs editing. The phone lists it on the next
   connection, with no app update.

`apptype` is `SERVICE` (started at boot in `order`), `APP`, `SETTINGS` or
`DEBUG`. `python3 scripts/fam.py --applications applications --list` prints the
registry.

A new kind of view needs a module in `applications/services/gui/modules/`, a row
in `docs/PROTOCOL.md` and a renderer in the app's `lib/gui/`.

## Adding a board

Copy `targets/fox1` to `targets/<name>`, implement the functions declared in
`targets/furi_hal_include/`, and build with `idf.py -D FOX_TARGET=<name> build`.

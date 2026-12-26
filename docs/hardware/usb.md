# USB

The board's USB-C port goes to the ESP32-S3's own USB pins (GPIO19 and 20).
The firmware runs TinyUSB on the S3's USB-OTG controller
(`espressif/esp_tinyusb` 2.4.0) and is always the same composite device, from
boot on:

| Interface | Class | What it is |
|---|---|---|
| 0, 1 | CDC-ACM | "Fox One Serial": the firmware log, or an app's serial port |
| 2 | HID | "Fox One HID": keyboard, mouse and media keys in one interface, report IDs 1 (keyboard), 2 (mouse), 3 (consumer) |

USB identity: VID `0x303A` (Espressif), PID `0x4005`, manufacturer and
product "Fox One", serial number the chip's MAC address in hex. `0x4005` is the
PID esp_tinyusb gives a device with one CDC and one HID interface; Espressif
keeps `0x4000` to `0x4007` for TinyUSB devices made with its VID. That is
fine for development and personal use. A product sold in numbers needs its own
PID from Espressif (github.com/espressif/usb-pids).

The code: `targets/fox1/furi_hal/furi_hal_usb.c` (device, descriptors,
configuration bookkeeping), `furi_hal_usb_cdc.c` (serial port and log),
`furi_hal_usb_hid.c` (reports). The report contents come from `lib/hid`, the
configuration lock and serial-port ownership rules from `lib/usb`, both shared
with the host build.

## One serial port, not two

The S3's USB-OTG controller runs at most four IN endpoints besides endpoint 0
(TinyUSB enforces this: `ep_in_count = 5` in its ESP32 port). A CDC-ACM port
uses two (data and notification) and HID one. Two serial ports and HID would
need five, so the device has one serial port.

Flipper's interface numbers 0 (the CLI port) and 1 (the second port of
`usb_cdc_dual`) both name that port. By default it carries the log. An app that
sets callbacks on either number takes it over, and the log stops reaching the
computer until the app clears its callbacks. Apps that used port 1 next to
Flipper's CLI therefore work, but the log is muted while they run.

## The log

ESP-IDF's console is off (`CONFIG_ESP_CONSOLE_NONE`): GPIO43 and 44, the UART0
pins, are used by the board, and the USB-Serial-JTAG port the board used before
disappears once TinyUSB takes the USB pins. `furi_hal_usb_cdc.c` installs an
`esp_log` output function that writes every log line (`FURI_LOG_*`,
`ESP_LOG*`) to the serial port, with CR LF line ends.

- The log starts with `furi_hal_init`, the first thing after `furi_init`. Lines
  from the second-stage boot loader and ESP-IDF's start-up are not shown.
- With no terminal open, TinyUSB keeps the last 2 KB of output
  (`CONFIG_TINYUSB_CDC_TX_BUFSIZE`), and a terminal gets them when it opens. So
  the Bluetooth pairing code printed at start is usually still there.
- The log never waits for the computer. A terminal that reads too slowly loses
  lines.
- Panic messages and backtraces are printed by ESP-IDF's console, which is now
  off, so a crash shows no message. A core dump to flash would be the way to
  keep them; it is not configured.
- `printf` goes nowhere.

The H2 flashing bridge (`furi_hal_h2_bridge_start`) takes the serial port the
same way an app does. While it is open the port carries the radio's boot
loader instead of the log.

## Flashing

The serial port is the firmware's, not the chip's, so esptool cannot reset the
board into its boot loader through it: DTR and RTS are only values the
firmware reads, and nothing is wired to EN or GPIO0. Flashing needs the ROM
download mode:

1. Hold BOOT, press and release RESET, release BOOT.
2. The board now enumerates as the S3's built-in "USB JTAG/serial debug unit"
   (`303A:1001`), on a different port than Fox One's serial port (another COM
   number on Windows, another `/dev/ttyACM*` on Linux, another
   `/dev/cu.usbmodem*` on macOS).
3. `idf.py -p <that port> flash`. At the end esptool resets the chip through
   that port and the firmware starts; if it does not, press RESET.
4. Read the log on Fox One's serial port: `idf.py -p <Fox One port> monitor`.
   The monitor's reset on open does nothing here, so you see the tail of the
   log first, then new lines.

Not done: a software way into download mode, such as Arduino's "1200 baud
touch" (the firmware restarts into the ROM loader when a terminal opens the
port at 1200 baud and closes it). Even with it, the loader appears as the
`303A:1001` device, so the flash command needs the other port.

## Flipper compatibility

Headers: `targets/furi_hal_include/furi_hal_usb.h`, `furi_hal_usb_hid.h`,
`furi_hal_usb_cdc.h`. Names and signatures are Flipper's. "Differs" means it
compiles and works, with the difference given.

### furi_hal_usb.h

| Function or symbol | Status | Notes |
|---|---|---|
| `furi_hal_usb_init` | Supported | Called by `furi_hal_init`; apps do not call it |
| `furi_hal_usb_set_config` | Differs | Nothing re-enumerates. `usb_cdc_single`, `usb_cdc_dual`, `usb_hid` and `NULL` return true and are only recorded for `get_config`; `NULL` does not detach the device. Refused (false) while locked, as on Flipper |
| `furi_hal_usb_get_config` | Supported | The last configuration set; `usb_cdc_single` at start |
| `furi_hal_usb_lock`, `furi_hal_usb_unlock`, `furi_hal_usb_is_locked` | Supported | |
| `furi_hal_usb_disable`, `furi_hal_usb_enable` | Supported | Soft detach and attach. The log's serial port goes with it |
| `furi_hal_usb_reinit` | Supported | Detach, 500 ms, attach |
| `furi_hal_usb_set_state_callback` | Differs | Only `Wakeup` (configured or resumed) and `Suspend` (suspended, unplugged or disabled). No `Reset` or `DescriptorRequest`. Runs in a thread, not an interrupt |
| `usb_cdc_single`, `usb_cdc_dual`, `usb_hid` | Supported | Compared by address. `usb_cdc_dual`'s second port is the same port as the first |
| `FuriHalUsbHidConfig` (custom VID, PID, names) | Not supported | Accepted and ignored: the USB identity is fixed |
| `usb_hid_u2f` | Not supported | `set_config` returns false. A FIDO U2F interface would need its own endpoints, which the S3 does not have left |
| `usb_ccid` | Not supported | `set_config` returns false, same reason |
| An app's own `FuriHalUsbInterface` (with `init`, `deinit` and `usbd_*` calls) | Not supported | Fox One has no libusb_stm32. The struct and `usbd_device` are declared so such code compiles up to its `usbd_*` calls; `set_config` refuses it |

### furi_hal_usb_hid.h

| Function | Status | Notes |
|---|---|---|
| `furi_hal_hid_is_connected` | Supported | True while a host has configured the device and not suspended it, whatever `set_config` was given |
| `furi_hal_hid_get_led_state` | Supported | Num, Caps and Scroll Lock bits |
| `furi_hal_hid_set_state_callback` | Supported | Called with true at once if connected, as on Flipper. Runs in a thread, not an interrupt |
| `furi_hal_hid_kb_press`, `_kb_release`, `_kb_release_all` | Supported | Pressing a key that is already down does not take a second slot (Flipper's does) |
| `furi_hal_hid_mouse_move`, `_mouse_press`, `_mouse_release`, `_mouse_scroll` | Supported | Movement and scrolling are sent once, then cleared |
| `furi_hal_hid_consumer_key_press`, `_release`, `_release_all` | Supported | Two keys at a time |
| Boot protocol | Supported | A BIOS gets the keyboard; mouse and consumer calls return false meanwhile, as on Flipper |
| `hid_asciimap`, `HID_ASCII_TO_KEY`, `HID_KEYBOARD_*`, `HID_CONSUMER_*`, `KEY_MOD_*` | Supported | |

Each call sends one report and first waits for the previous one to have gone
out, up to 50 ms. It returns false if no host is connected or the wait ran out.

### furi_hal_usb_cdc.h

| Function or symbol | Status | Notes |
|---|---|---|
| `furi_hal_cdc_set_callbacks` | Differs | Numbers 0 and 1 are the same port. Setting callbacks takes it from the log, `NULL` gives it back. Callbacks run in the USB task (on Flipper, in the USB interrupt) |
| `furi_hal_cdc_get_port_settings` | Supported | 115200 8N1 until the computer sets a line coding (Flipper: zeros) |
| `furi_hal_cdc_get_ctrl_line_state` | Supported | `CdcCtrlLineDTR`, `CdcCtrlLineRTS` |
| `furi_hal_cdc_send` | Differs | Queues all of `len` (Flipper: one packet of at most 64 bytes) and waits up to 100 ms for room; the rest is dropped. `tx_ep_callback` follows when data has gone out |
| `furi_hal_cdc_receive` | Supported | What has arrived, up to `max_len`; 0 when nothing has |
| `CdcCallbacks`, `CdcState`, `CdcCtrlLine`, `CDC_DATA_SZ`, `struct usb_cdc_line_coding`, `USB_CDC_*_STOP_BITS`, `USB_CDC_*_PARITY` | Supported | |

### Not in the HAL

- `cli_vcp_enable` and `cli_vcp_disable` (`RECORD_CLI_VCP`), which Flipper apps
  call around taking port 0, belong to Flipper's CLI service. Fox One has no
  CLI, so they do not exist; taking the port with `furi_hal_cdc_set_callbacks`
  is enough.
- `furi_hal_usb_ccid_*` and the U2F HAL (`furi_hal_hid_u2f_*`): not provided.

## Host build

`targets/host/furi_hal/furi_hal_usb*.c` simulate the device. A pretend
computer configures it 300 ms after start, with its terminal open (DTR and RTS
on), and never types. What the firmware sends is logged:

```
I FuriHalHid: USB HID keyboard 02 00 04 00 00 00 00 00
I FuriHalHid: USB HID mouse 00 05 FB 00
I FuriHalHid: USB HID consumer E9 00 00 00
I FuriHalCdc: USB CDC send 68 69 0D 0A
I FuriHalUsb: USB config hid
```

Report bytes are shown without the report ID. `lib/usb/test/test_usb.c` covers
the configuration lock and serial-port ownership rules.

## To check on the board

Nothing here has run on a Fox One yet. To validate:

- Enumeration on Windows 10/11, macOS and Linux: one serial port and a
  keyboard/mouse appear, without driver prompts.
- The log on the serial port, including the tail kept from before a terminal
  opened, and that it keeps up during heavy logging.
- Keyboard, mouse and media keys, and the Caps Lock LED state
  (`furi_hal_hid_get_led_state`), on each OS; the boot protocol in a BIOS.
- Suspend and resume (computer sleep), unplug and replug on battery, and
  `furi_hal_usb_disable`/`enable`/`reinit`.
- Flashing with BOOT and RESET, and that esptool's reset after flashing starts
  the firmware.
- The H2 flashing bridge over the new serial port.

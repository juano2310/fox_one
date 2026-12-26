# NFC on Fox One

Fox One reads and writes 13.56 MHz contactless cards with an NXP **PN532**
controller on the I2C bus (address `0x24`). The firmware exposes a
Flipper-compatible NFC library (`lib/nfc`) so that code written against the
Flipper Zero NFC API mostly compiles and runs here unchanged. This document
describes what is implemented, how closely each function matches Flipper, and
what still needs to be checked on real hardware.

## How it is put together

```
applications/            apps call lib/nfc (Nfc, NfcPoller, NfcScanner, NfcDevice)
lib/nfc/                 portable protocol library (pollers, listeners, .nfc format)
lib/nfc/nfc_platform.h   the seam: the library asks the HAL for a PN532 and threads
targets/*/furi_hal/      furi_hal_nfc.c registers the platform and owns the chip
lib/drivers/pn532.c      the PN532 command set (UM0701-02)
lib/drivers/pn532_sim.c  a simulated PN532 for the PC build and the unit tests
```

The library never talks to the chip directly. At start-up `furi_hal_nfc_init()`
registers an `NfcPlatform` that hands the library a `Pn532*` and starts worker
threads. On the board the platform drives the real PN532 over I2C; on the PC it
drives `pn532_sim`, a byte-level model of the chip with a few built-in cards.
This is what lets the whole protocol stack run in host unit tests.

Unlike the Flipper (ST25R3916, a bit-level NFC frontend), the PN532 runs the
RF protocols in firmware on the chip:

- `InListPassiveTarget` does anticollision and, for ISO 14443-4 cards, RATS or
  ATTRIB.
- `InDataExchange` runs the ISO-DEP block protocol and MIFARE Classic Crypto1.
- `InCommunicateThru` sends a raw frame, with CRC and parity controlled through
  the CIU registers, for the commands the higher layers need to build by hand.

That difference is the source of almost every entry in the table below.

## Supported cards

| Card family | Read | Emulate | Notes |
|---|---|---|---|
| ISO 14443-3A (NXP anticollision) | yes | partial | UID, ATQA, SAK, cascade levels 4/7/10-byte |
| ISO 14443-4A (ISO-DEP, APDUs) | yes | yes | RATS/ATS, T=CL, APDU exchange via the chip |
| MIFARE Ultralight / NTAG | yes | no | UL, UL-EV1, NTAG21x: read, write, version, signature, counters, password. UL-C is recognised but its 3DES authentication is not implemented |
| MIFARE Classic 1K/4K/Mini | yes | no | Crypto1 auth, read and write through the chip. The driver has the value-block commands, but the poller API does not expose them yet |
| ISO 14443-3B / 4B | yes | no | PUPI, ATTRIB, APDU exchange |
| FeliCa | partial | no | IDm, PMm, system code from polling only |
| ISO 15693 (NfcV) | no | no | the PN532 has no NfcV mode (see below) |

## Function compatibility with Flipper

"Supported" means it behaves as the Flipper API documents. "Differs" means the
call exists and works but with a caveat worth knowing. "Not supported" means the
call is absent or always returns an error, with the reason given.

### Core, pollers, device

| Flipper function | Status | Notes |
|---|---|---|
| `nfc_alloc` / `nfc_free` | Supported | returns `NULL` if no PN532 is present |
| `nfc_poller_alloc` / `_start` / `_stop` / `_free` | Supported | poller chain built from the protocol tree |
| `nfc_poller_start_ex` | Supported | callback also sees the parent poller event |
| `nfc_poller_detect` | Supported | blocking presence check |
| `nfc_scanner_alloc` / `_start` / `_stop` | Supported | classifies A (by SAK), then B, then FeliCa |
| `nfc_device_alloc` / `save` / `load` | Supported | reads and writes the `.nfc` file format (v4) |
| `nfc_device_is_equal`, `get_uid`, `get_protocol` | Supported | |
| `nfc_data_generator_fill_data` | Supported | NTAG and MIFARE Classic test cards |
| `nfc_listener_alloc` | Differs | returns `NULL` for any protocol the PN532 cannot emulate |

### Low-level transceive (`Nfc*`)

| Flipper function | Status | Notes |
|---|---|---|
| `nfc_poller_trx` (raw frame) | Differs | runs as `InCommunicateThru`; timing (FWT/FDT) is the chip's, not ours |
| `nfc_iso14443a_poller_trx_custom_parity` | Supported | parity carried in the buffer, chip parity off |
| short frame / SDD frame helpers | Supported | REQA/WUPA/anticollision through the CIU |
| `nfc_set_fdt_poll_fc`, `nfc_set_fdt_listen_fc`, `nfc_set_mask_receive_time_fc`, `nfc_set_fdt_poll_poll_us`, `nfc_set_guard_time_us` | Differs | accepted and ignored: the PN532 sets its own frame timing |
| `nfc_iso14443a_listener_set_col_res_data`, `nfc_iso14443a_listener_tx_custom_parity`, `nfc_felica_listener_set_sensf_res_data` | Not supported | return `NfcErrorInternal`: in target mode the chip runs anticollision and parity itself |

### ISO 14443-3A / 4A

| Flipper function | Status | Notes |
|---|---|---|
| `iso14443_3a_poller_activate` | Supported | re-runs anticollision, fills the data |
| `iso14443_3a_poller_txrx` / `send_standard_frame` | Supported | raw / CRC-checked frames |
| `iso14443_3a_poller_sync_read` | Supported | blocking one-shot read |
| `iso14443_4a_poller_send_block` | Supported | ISO-DEP I-block via `InDataExchange`, with chaining |
| `iso14443_4a_poller_read_ats` | Differs | ATS is the RATS answer the chip kept at activation |
| chaining / R(ACK) / S-block helpers | Differs | the chip runs T=CL; these are thin shims over `InDataExchange` |

### MIFARE Ultralight

| Flipper function | Status | Notes |
|---|---|---|
| `mf_ultralight_poller` read state machine | Supported | version, feature set, signature, auth, pages |
| `mf_ultralight_poller_sync_read_page` / `write_page` | Supported | |
| `_sync_read_version` / `_signature` / `_counter` / `_tearing` | Supported | |
| PWD_AUTH (password) | Supported | password supplied in the auth-request event |
| raw command passthrough | Differs | sent via `InCommunicateThru` |

### MIFARE Classic

| Flipper function | Status | Notes |
|---|---|---|
| `mf_classic_poller` read mode | Supported | reads every sector with the keys supplied per request |
| value-block operations (increment, decrement, restore, transfer) | Not supported yet | the driver has the commands; the poller API does not expose them |
| MIFARE Ultralight C 3DES authentication | Not supported yet | UL-C is recognised, but only its unprotected pages can be read |
| `mf_classic_poller_sync_auth` / `read_block` / `write_block` | Supported | Crypto1 is run by the chip |
| `mf_classic_poller_sync_detect_type` | Supported | Mini / 1K / 4K |
| `mf_classic_poller_sync_read` (dictionary) | Supported | with `MfClassicDeviceKeys` |
| nested / darkside / hardnested key recovery | Not supported | needs bit-level nonce access the PN532 does not expose |
| raw Crypto1 (encrypted frame) access | Not supported | Crypto1 state stays inside the chip |

### ISO 14443-B, FeliCa, ISO 15693

| Flipper function | Status | Notes |
|---|---|---|
| `iso14443_3b` / `iso14443_4b` poller | Supported | PUPI, ATTRIB, APDU exchange |
| `felica_poller` | Differs | identification only (IDm, PMm, system code); no block read |
| ISO 15693 (`iso15693_3`) poller/listener | Not supported | the PN532 has no NfcV (15693) modulation; `nfc_poller_alloc` returns `NULL` |

### Emulation (listener)

| Flipper function | Status | Notes |
|---|---|---|
| `nfc_listener_alloc(Iso14443_4a)` | Supported | `TgInitAsTarget` as an ISO-DEP (type 4) tag |
| `nfc_listener_alloc(Iso14443_3a)` | Differs | UID is forced to start `08` by the chip in target mode |
| `iso14443_4a_listener_send_block`, `_3a_listener_tx` | Supported | responses via `TgSetData` |
| `nfc_listener_alloc(MfUltralight)` | Not supported | the PN532 cannot emulate Ultralight at the low level |
| `nfc_listener_alloc(MfClassic)` | Not supported | no Crypto1 as a target |

## Known differences from Flipper, in one place

- **Frame timing is the chip's.** The FDT and guard-time setters exist so that
  Flipper code compiles, but they do nothing; the PN532 applies its own timeouts.
- **Target-mode UID.** When emulating, the PN532 forces the first UID byte to
  `08` (a random-UID marker). Code that needs a fixed UID in emulation cannot
  get one.
- **No bit-level Crypto1.** MIFARE Classic key-recovery attacks (nested,
  hardnested, darkside) are not possible; only known keys work.
- **No ISO 15693.** The chip has no NfcV modulation.
- **FeliCa is identification only.** Polling returns IDm/PMm/system code; there
  is no FeliCa block read/write yet.

## What still needs checking on real hardware

Host unit tests against the simulated PN532 (`make -C firmware/targets/host
test`) cover the ISO 14443-3A/4A, Ultralight and Classic pollers, the scanner
and the `.nfc` format (`lib/nfc/test/test_nfc.c`). ISO 14443-B, FeliCa and
target mode are tested only at the driver level (`lib/drivers/test/test_pn532.c`);
the library's B, FeliCa and listener paths have no tests yet. The simulator
models the chip as the datasheet describes it, not as this board behaves. Before
trusting NFC on a real Fox One, confirm on the bench:

1. **I2C bring-up.** The PN532 answers `GetFirmwareVersion` on `0x24` after the
   RST line (GPIO15) is toggled, and SAM configuration succeeds.
2. **Field and presence.** `furi_hal_nfc_field_is_present` reflects the CIU
   `Status1` RFOn bit with a real reader nearby.
3. **A real NTAG21x read.** UID, version, signature and every page, compared
   against a known tag.
4. **A real MIFARE Classic 1K.** Auth with transport keys, read and write a data
   block, and confirm a wrong key fails cleanly (status `0x14`, re-select).
5. **A real ISO-DEP (type 4) card.** RATS, ATS, and an APDU round trip (for
   example a `SELECT AID` to a payment or transit applet).
6. **ISO 14443-B.** PUPI and ATTRIB against an available B card.
7. **Emulation.** Present Fox One as a type-4 tag and read it with a phone;
   confirm the `08`-prefixed UID limitation is acceptable for the use case.
8. **Timing margins.** Because the chip owns frame timing, check that slower or
   marginal cards still enumerate; there is no software knob to widen the window.

If a card type fails, the first thing to capture is the raw PN532 exchange
(command code, status byte, response) so it can be compared against the
simulator's model in `lib/drivers/pn532_sim.c`.

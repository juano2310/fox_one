# Bluetooth: the phone link and the HID profile

Fox One has one radio and up to two Bluetooth LE links:

1. **The phone.** The Fox One app links over the serial service
   (Nordic UART layout, [PROTOCOL.md](../PROTOCOL.md)). It carries the whole
   user interface, so it is never dropped, paused or changed for anything else.
2. **A HID host**, only while an app runs the HID profile: a computer, tablet
   or another phone that uses Fox One as a Bluetooth keyboard, mouse and media
   remote (HID over GATT).

Apps use Flipper's API for the second link, so ports from Flipper's catalog
compile unchanged:

```c
#include <bt/bt_service/bt.h>
#include <extra_profiles/hid_profile.h>

Bt* bt = furi_record_open(RECORD_BT);
FuriHalBleProfileBase* hid = bt_profile_start(bt, ble_profile_hid, NULL);
furi_hal_bt_start_advertising();
bt_set_status_changed_callback(bt, status_changed, app); /* BtStatusConnected... */
ble_profile_hid_kb_press(hid, HID_KEYBOARD_A | KEY_MOD_LEFT_SHIFT);
ble_profile_hid_kb_release_all(hid);
...
bt_set_status_changed_callback(bt, NULL, NULL);
bt_disconnect(bt);
bt_profile_restore_default(bt);
```

Key codes, modifiers and consumer usages are the ones in `furi_hal_usb_hid.h`.
The report state and descriptor are shared with USB HID (`lib/hid`).

## How it works

### Links and roles

`CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2`. A new link is *unknown* until it shows
what it is:

| A link that... | is |
|---|---|
| subscribes to the serial service's notifications | the phone |
| subscribes to a HID input report, or encrypts with a bond Fox One recorded as a HID host's | the HID host |

Only the phone's link may write to the serial service, and reports are
notified only to the HID host's link (`ble_gatts_notify_custom` on that
connection handle). A second phone or a second HID host is disconnected. A
link that first looked like a HID host and then subscribes to the serial
service is the phone (its own system looked at the HID service first).

Bonded peers that are HID hosts are kept in a list in NVS (`fox/hidhosts`,
up to 8, `lib/bt_link`). It is how `bt_forget_bonded_devices` tells them from
the phone, and how a computer that reconnects by itself while no app uses
HID is recognised and disconnected, so it never holds the link the phone may
need.

### The HID service exists only while an app runs the profile

`bt_profile_start(bt, ble_profile_hid, ...)` adds three services with NimBLE's
dynamic services (`CONFIG_BT_NIMBLE_DYNAMIC_SERVICE`,
`ble_gatts_add_dynamic_svcs`); `bt_profile_restore_default` disconnects the
HID host and deletes them (`ble_gatts_delete_svc`). NimBLE sends Service
Changed for each change (to every subscribed link, and later to bonded peers
that were away). Without an app using HID there is no HID service, so the
phone's system never sees Fox One as a keyboard.

| Service | Characteristics |
|---|---|
| HID (0x1812) | HID Information (1.11, normally connectable), Report Map (`hid_report_descriptor`), HID Control Point, Protocol Mode, Report ×3 input (IDs 1 keyboard, 2 mouse, 3 consumer; notify) and ×1 output (ID 1, keyboard LEDs), each with its Report Reference |
| Device Information (0x180A) | Manufacturer "Fox One", PnP ID (Bluetooth SIG source, Espressif 0x02E5, product 1, version 1.0) |
| Battery (0x180F) | Battery Level, read from the fuel gauge |

Every HID value needs an encrypted link, so a host pairs before it reads
anything. While the profile runs, the phone's own link gets *Insufficient
Authorization* from every HID value: if the phone's system looks at the HID
service, it cannot set Fox One up as its keyboard (which would hide its
on-screen keyboard while the app is open).

The GAP appearance is set to keyboard (0x03C1) while the profile runs, and
back to unknown after.

### Advertising

One legacy advertisement serves both links (`bt_adv_plan` and `bt_adv_build`
in `lib/bt_link`, unit tested). What it offers depends on who is missing:

| Phone | HID profile | HID host | Advertisement (31 bytes max) |
|---|---|---|---|
| away | not running | – | flags, serial service UUID (128-bit): 21 bytes, as before |
| linked | not running | – | none, as before |
| linked | running | away | flags, HID UUID 0x1812, appearance keyboard: 11 bytes |
| away | running | away | flags, HID UUID, serial service UUID, appearance: 29 bytes |
| away | running | linked | flags, serial service UUID |
| linked | running | linked | none (both links taken) |

The scan response is the complete name (shortened past 29 bytes). The phone
app scans with a filter on the serial service UUID
(`FlutterBluePlus.startScan(withServices: [kFoxServiceUuid])`), which stays in
the advertisement itself whenever the phone is away, so it can always find
Fox One and come back, HID or not. Computers list Fox One as a keyboard from
the HID UUID and the appearance.

Advertising is fast (20-30 ms) for 30 s after boot, a lost link, the profile
starting or `furi_hal_bt_start_advertising`, then slow (417.5 ms).

### Pairing a HID host while the phone is linked

The HID host pairs with the same security as the phone: LE Secure
Connections, passkey, bonding. Fox One "displays" its fixed six-digit pairing
code (`furi_hal_bt_get_passkey`, shown in Settings > About and by the
Bluetooth Keyboard debug app); the computer asks its user to type it. The
phone stays linked throughout: the HID host takes the second link.

1. Start an app that runs the HID profile (or Debug > Bluetooth Keyboard).
2. On the computer, add a Bluetooth device and choose Fox One (it is listed
   as a keyboard).
3. Type Fox One's pairing code on the computer.
4. The app's status callback gets `BtStatusConnected` once the link is
   encrypted.

Later the computer reconnects by itself while an app runs the profile; when
no app does, Fox One disconnects it as soon as it is recognised.

Bonds: 6 in all (`CONFIG_BT_NIMBLE_MAX_BONDS`, 32 subscriptions). When the
store is full the oldest HID host's bond goes first; the linked phone's bond
is never the one deleted.

## Flipper compatibility

| Flipper function | Fox One | Notes |
|---|---|---|
| `bt_profile_start` | differs | Only `ble_profile_hid`. No radio restart, the phone stays linked. Advertising as a keyboard starts at once, as on Flipper. |
| `ble_profile_hid` | supported | |
| `BleProfileHidParams.device_name_prefix` | supported | The name becomes "<prefix> <name>" (prefix cut to 7 characters) while the profile runs. Without it the name stays "Fox One" (Flipper's default prefix "Control" is not added, so the phone's list does not change). The phone sees the same name: there is one GAP name. |
| `BleProfileHidParams.mac_xor` | not supported | Accepted, ignored: the address is the phone link's too, and changing it would lose the phone. Apps that use it to look like a different device to the computer look like Fox One. |
| `bt_profile_restore_default` | supported | Disconnects the HID host, removes the services. The serial "profile" never stopped. |
| `bt_disconnect` | differs | Disconnects the HID host only, never the phone (on Flipper it drops the one link, the phone's included). Waits up to 1 s. |
| `bt_set_status_changed_callback` | differs | Reports the HID host's link: `BtStatusAdvertising`, `BtStatusConnected` (once encrypted, not at the first packet), `BtStatusOff`. Called in the bt service's thread. The phone's link is not reported. |
| `bt_forget_bonded_devices` | differs | Deletes the bonds of peers recorded as HID hosts and disconnects the HID host. The phone's bond is kept. A host that paired but never subscribed to a report is not recorded; its bond stays until the store makes room. |
| `bt_keys_storage_set_storage_path`, `bt_keys_storage_set_default_path` | accepted, ignored | Bonds live in NVS (NimBLE's store), not in a file. HID hosts' bonds are told apart from the phone's by the list above, so apps' separate key files are not needed. |
| `furi_hal_bt_start_advertising` | differs | Advertise as a keyboard while the profile runs and no HID host is linked. Does nothing without the profile: the phone's advertising is not the app's. |
| `furi_hal_bt_stop_advertising` | differs | Stops advertising as a keyboard only; Fox One keeps advertising for the phone while it is away. |
| `furi_hal_bt_is_active` | differs | Without the profile: true (Fox One is always linked to the phone or advertising for it). With it: a HID host linked, or advertising as a keyboard. |
| `ble_profile_hid_kb_press`, `_kb_release`, `_kb_release_all` | supported | Up to 6 keys; pressing a held key does not take a second slot (lib/hid). |
| `ble_profile_hid_consumer_key_press`, `_release`, `_release_all` | supported | Two keys at once (Flipper: one). |
| `ble_profile_hid_mouse_move`, `_press`, `_release`, `_release_all`, `_scroll` | supported | Movement and wheel are sent once. |
| Return values of `ble_profile_hid_*` | differs | True when the report went out to a linked, subscribed HID host; false with none (Flipper returns true once the GATT value is updated, linked or not). The state is kept either way. |
| `bt_profile_start(bt, ble_profile_serial, ...)`, `serial_profile.h` | not supported | The serial service is the phone's. |
| Custom profiles (`FuriHalBleProfileTemplate` with `GapConfig`), `ble_gatt_*`, `ble_svc_*` | not supported | No GapConfig; `furi_ble/profile_interface.h` declares the types so headers compile. |
| `furi_hal_bt_extra_beacon_*` | not supported | |
| `furi_hal_bt_change_app`, `furi_hal_bt_start_app`, `furi_hal_bt_check_profile_type`, `furi_hal_bt_reinit`, tone and packet tests | not supported | Flipper's second-core control; nothing to map to. |

## Limits

- One HID host at a time; one phone.
- Handles move: NimBLE gives the services new handles each time the profile
  starts. Hosts learn it from Service Changed (bonded hosts that were away get
  it when they come back); a host that ignores it must forget and re-pair.
- The phone gets Service Changed indications too when the profile starts and
  stops. Its link and the serial service's handles do not change.
- An unknown link (a stranger that never subscribes to anything) holds the
  second link until it leaves, as one did the only link before.
- The phone cannot be its own HID host: its link is the phone's.
- Boot protocol is not offered (no boot keyboard/mouse characteristics);
  Protocol Mode is there and reports stay in report protocol.
- The keyboard LEDs the host sets are kept (`furi_hal_bt_hid_get_led_state`);
  Flipper's BLE API has no call for them.

## Host build

The PC build simulates all of it (`targets/host/furi_hal/furi_hal_bt.c`): it
logs each advertisement and scan response in hex, status changes and every
report (`BLE HID keyboard 02 00 0B 00 00 00 00 00`), and a simulated HID host
links 0.5 s after Fox One starts advertising as a keyboard
(`FOX_HOST_HID_HOST=0` turns it off). `scripts/host_test.py` drives the
Bluetooth Keyboard debug app through it.

## To check on a real board

- Pairing with Windows, macOS, iOS and Android hosts while the phone stays
  linked, passkey entry on each.
- The phone's system (Android and iOS) not treating Fox One as a keyboard
  while the profile runs, and the phone's on-screen keyboard staying.
- Reconnection: a bonded host coming back while an app runs the profile,
  after a profile restart (new handles, Service Changed), and being
  disconnected when no app does (and how often it retries).
- The phone reconnecting while a HID host is linked, and the HID host
  reconnecting while the phone is linked.
- Two links at once: phone at 15 ms with a HID host at 7.5-15 ms.

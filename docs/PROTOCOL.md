# Fox One link protocol (version 1)

The device has no screen. The firmware `rpc` service and the phone app talk over
one Bluetooth LE serial link, and the firmware `gui` service describes each view
it wants shown instead of drawing it.

Both sides implement this file:

- App: `lib/protocol/`, `lib/device/fox_client.dart`
- Firmware: `firmware/applications/services/rpc/`, `firmware/lib/toolbox/`

## Transport

A GATT service with the Nordic UART layout.

| Item | UUID | Use |
|---|---|---|
| Service | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` | Advertised by the device |
| RX | `6e400002-b5a3-f393-e0a9-e50e24dcca9e` | Phone writes (with or without response) |
| TX | `6e400003-b5a3-f393-e0a9-e50e24dcca9e` | Device notifies |

The link is a byte stream. Either side splits data to fit the negotiated MTU.

The link must be paired and encrypted. The device uses LE Secure Connections
with a fixed six-digit passkey (it is the "display" side, the phone types the
code) and bonding. Writes to RX are refused, and nothing is notified on TX,
until the link is encrypted with an authenticated key. Until then the device
behaves as if no phone were connected.

## Framing

```
0xF1 | length lo | length hi | payload
```

`length` is the payload size in bytes, little endian. The payload is one UTF-8
JSON object. The phone accepts payloads up to 16384 bytes; the device accepts up
to 2048 bytes and never sends more than 8192. A receiver that loses sync skips
bytes until the next `0xF1`.

## Messages

Requests go from the phone to the device and are always answered.

```
-> {"id": 12, "cmd": "app.start", "app": "subghz"}
<- {"id": 12, "ok": true}
<- {"id": 13, "ok": false, "err": "busy"}
```

Events go from the device to the phone and have no `id`.

```
<- {"evt": "app.state", "app": "subghz", "running": true}
```

Request arguments are flat: strings, integers and booleans only.

### Requests

| `cmd` | Arguments | Answer |
|---|---|---|
| `sys.ping` | none | `ok` |
| `sys.info` | none | `name`, `target`, `fw`, `api`, `sd` (bool), `batt` `{pct, mv, chg}` |
| `app.list` | none | `apps`: list of `{id, name, cat, icon, order}`. `cat` is `main`, `settings` or `debug` |
| `app.start` | `app` | `ok`, or `err`: `busy`, `unknown app` |
| `app.exit` | none | `ok`. The running app is asked to stop |
| `gui.sync` | none | `ok`, then the current `gui.view` is sent again |
| `gui.event` | `vid`, `t`, plus fields below | `ok`. Ignored if `vid` is not the view on screen |
| `storage.list` | `path` | `entries`: list of `{n, d (bool), s}` |

### Events

| `evt` | Fields |
|---|---|
| `gui.view` | `app`, `vid`, `view` (object, or `null` when nothing is shown) |
| `app.state` | `app`, `running` |
| `power` | `pct`, `mv`, `chg` |
| `notify` | `seq`: `success`, `error` or `single` |

`vid` changes every time the firmware switches to another view. It does not
change when the same view updates its content.

## Views

`view.type` selects the renderer. Each type is one firmware view module in
`firmware/applications/services/gui/modules/`.

| `type` | Fields | Input the phone sends (`t`) |
|---|---|---|
| `submenu` | `header`, `items` `[{l, i}]`, `sel` | `select` with `i` |
| `dialog` | `header`, `text`, optional `left`, `center`, `right` | `button` with `b`: `left`, `center` or `right` |
| `popup` | `header`, `text`, `icon`: `ok`, `error` or `info` | `ok` |
| `text_input` | `header`, `text`, `max` | `text` with `v` |
| `var_list` | `header`, `items` `[{l, v, n, c}]`, `sel` | `change` with `i`, `c`; `select` with `i` |
| `text_box` | `header`, `text` | none |
| `loading` | `text` | none |

Every view also accepts `back`.

In `var_list`, `n` is how many values the row has and `c` is the current one. A
row with `n` = 1 is read-only.

A phone that does not know a `type` shows a placeholder and still offers Back.

# Fox One link protocol (version 2)

The device has no screen. The firmware `rpc` service and the phone app talk over
one Bluetooth LE serial link, and the firmware `gui` service describes each view
it wants shown instead of drawing it.

Both sides implement this file:

- App: `lib/protocol/`, `lib/device/fox_client.dart`
- Firmware: `firmware/applications/services/rpc/`, `firmware/lib/toolbox/`

The version is `api` in the answer to `sys.info`. Version 2 only adds to
version 1: the `seq` answer to `gui.event` and its refusals, `in` on
`gui.view`, `vals` on settings rows, and pages in `storage.list`. An app that
knows version 2 also works with version 1 firmware, without those. A phone
that finds a newer version than it knows still links and asks the operator to
update the app.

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

### Link timing

Each tap is a request, an answer and a new view, so the connection interval is
most of the delay the operator feels. The device asks for:

| When | Interval | Latency | Supervision timeout |
|---|---|---|---|
| An app is running | 15 ms | 0 | 4 s |
| No app is running | 30 to 60 ms | 4 | 5 s |

Both are within Apple's accessory guidelines. On Android the app also asks for
high connection priority while an app runs, and balanced otherwise. On each
link the device asks for 251-byte packets (so one 244-byte notification is one
radio packet) and the 2M PHY; a phone that cannot do either keeps the defaults.

The device advertises every 20 to 30 ms for 30 s after starting or losing a
link, then every 417.5 ms. An app left running with no phone linked is closed
after 5 minutes.

## Framing

```
0xF1 | length lo | length hi | payload
```

`length` is the payload size in bytes, little endian. The payload is one UTF-8
JSON object. The phone accepts payloads up to 16384 bytes; the device accepts up
to 2048 bytes and never sends more than 8192. A receiver that loses sync skips
bytes until the next `0xF1`.

A frame whose remaining bytes stop coming is dropped, so its declared length
does not swallow the next message: by the device after 1 s with nothing more
received, by the phone when bytes arrive more than 3 s after the frame's last
ones.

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

Any request may be answered `{"ok": false, "err": "reply too large"}` when its
answer would be over 8192 bytes.

### Requests

| `cmd` | Arguments | Answer |
|---|---|---|
| `sys.ping` | none | `ok` |
| `sys.info` | none | `name`, `target`, `fw`, `api`, `sd` (bool), `batt` `{pct, mv, chg}` |
| `app.list` | none | `apps`: list of `{id, name, cat, icon, order}`. `cat` is `main`, `settings` or `debug` |
| `app.start` | `app` | `ok`, or `err`: `busy`, `unknown app` |
| `app.exit` | none | `ok`. The running app is asked to stop |
| `gui.sync` | none | `ok`, then the current `gui.view` is sent again |
| `gui.event` | `vid`, `t`, plus fields below | `seq`, the input's number. `err`: `stale view` (`vid` is not the view on screen), `no app`, `app busy` |
| `storage.list` | `path`, optional `from` | `entries`: list of `{n, d (bool), s}`; `more` (bool). `err`: `no sd card`, `bad path`, `not found` |

### Events

| `evt` | Fields |
|---|---|
| `gui.view` | `app`, `vid`, `in`, `view` (object, or `null` when nothing is shown) |
| `app.state` | `app`, `running` |
| `power` | `pct`, `mv`, `chg` |
| `notify` | `seq`: `success`, `error` or `single` |

`vid` changes every time the firmware switches to another view. It does not
change when the same view updates its content.

`in` is the `seq` of the last input the application has handled. After each
input the device sends a view, even when nothing on screen changed, so once
`in` reaches an input's `seq` the view is the one that input led to. The view
that closes an app (`null`) counts too. Otherwise a view identical to the last
one sent is not sent again; `gui.sync` always sends it.

`storage.list` paths are on the SD card: `/` is the card, and `/ext` (the card's
name on a Flipper) means the same. A folder of more entries than fit one answer
comes in pages: while `more` is true, ask again with `from` set to the number
of entries received so far.

## Views

`view.type` selects the renderer. Each type is one firmware view module in
`firmware/applications/services/gui/modules/`.

| `type` | Fields | Input the phone sends (`t`) |
|---|---|---|
| `submenu` | `header`, `items` `[{l, i}]`, `sel` | `select` with `i` |
| `dialog` | `header`, `text`, optional `left`, `center`, `right` | `button` with `b`: `left`, `center` or `right` |
| `popup` | `header`, `text`, `icon`: `ok`, `error` or `info` | `ok` |
| `text_input` | `header`, `text`, `max` | `text` with `v` |
| `var_list` | `header`, `items` `[{l, v, n, c, vals}]`, `sel` | `change` with `i`, `c`; `select` with `i` |
| `text_box` | `header`, `text` | none |
| `loading` | `text` | none |

Every view also accepts `back`.

In `var_list`, `n` is how many values the row has and `c` is the current one. A
row with `n` = 1 is read-only. A row may name all its values in `vals` (`n`
strings); the phone can then offer them in one list, and a `change` may jump to
any `c`, not only the next or previous one.

A phone that does not know a `type` shows a placeholder and still offers Back.

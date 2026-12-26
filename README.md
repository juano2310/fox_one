# Fox One

A Flipper-style multi-radio tool with no screen. The phone is the display and
the keypad.

```
fox_one/
  lib/ test/ tool/      Flutter app (this folder is the Flutter project root)
  docs/PROTOCOL.md      The link protocol both sides implement
  firmware/             ESP32-S3 firmware, laid out like flipperzero-firmware
  site/                 The site that promotes the device (GitHub Pages)
```

## How the two halves fit

Flipper apps draw on a 128x64 canvas and read five keys. Here the firmware keeps
the same app structure (services, `application.fam` manifests, scene manager,
view dispatcher, view modules), but the `gui` service does not draw. Each view
module describes itself (a submenu, a dialog, a text prompt) and the `rpc`
service sends that description to the phone over Bluetooth LE. The app renders
it with native widgets and sends back what the user did.

So the app has no knowledge of Sub-GHz, NFC or any other firmware app. It shows
the app list the firmware loader reports and renders whatever views arrive. A new
firmware app needs no app update unless it uses a new kind of view.

## Flutter app

Requires Flutter 3.47 or newer (Wingman's model runtime, flutter_edge_ai, sets
the floor).

The platform folders (`android/`, `ios/`) are in the repository with the setup
already applied: the Bluetooth permissions, what Wingman needs, the app name and
the launcher icons. Fetch the packages and run:

```
flutter pub get
flutter run
```

To rebuild a platform folder from scratch, delete it, generate it again and
reapply the setup:

```
flutter create --platforms=android,ios --org dev.foxone .
dart run tool/setup_platforms.dart
```

`flutter create .` in an existing project only adds missing files; it leaves
`lib/` and `pubspec.yaml` alone. The setup script is safe to run more than once.

Run the tests with `flutter test`.

### Pairing

The first connection to a board asks for its six-digit pairing code. The
firmware prints it on the USB log at start (`Bluetooth pairing code: ...`). The
phone remembers the board after that, and links to it again by itself when the
link drops or the app starts, until you tap **Unlink**.

### Without hardware

Tap **Demo device** on the first screen. It links to a simulated Fox One
(`lib/transport/demo_transport.dart`) that speaks the real protocol, so every
screen can be exercised on an emulator.

### Wingman (on-device AI)

Wingman is an assistant that runs entirely on the phone and works Fox One for
the operator. It is the first row under **System** on the launcher (`AI
Wingman`, 07 with the demo device). There the operator downloads a model (Gemma
4 E2B, 2.6 GB, or E4B, 3.7 GB, the same `.litertlm` files the localhost app
uses), chooses which one to use, and sets the rules of engagement. Once a model
is on the phone and chosen, a **Wingman** link appears in the top bar beside the
link status, on the launcher and on app screens.

Orders are plain language ("Measure the signal at 868.35 MHz"). The model
answers by calling tools, and each tool shows in the chat with its outcome:

| Tool | What it does |
|---|---|
| `device_status` | `sys.info`: battery, firmware, SD card, open app |
| `open_app` | Starts an app by id or name (closing any other), returns its first screen |
| `read_screen` | The current screen; with `wait_seconds`, waits for it to change first |
| `select` | Picks a menu item, settings row or button by name or number |
| `press_button` | Presses a dialog button by label or position |
| `set_option` | Sets a settings row to a value: in one step when the row lists its values, otherwise by stepping through them |
| `enter_text` | Fills a text prompt |
| `go_back`, `close_app` | Leave screens |
| `list_files` | `storage.list` on the SD card, every page of it |
| `show_device_screen` | Hides the chat so the operator sees Fox One's screen |

The device tools speak the same protocol as the screens (`docs/PROTOCOL.md`), so
any firmware app works with Wingman without changes. Each action waits for the
screen it causes and returns it in a compact form with a hint for the next step,
which is what keeps a small model on track. Fox One numbers each input and says
when it has handled it, so an action that leaves the screen as it was returns
at once instead of waiting out a timeout. Matching is forgiving (labels,
numbers, partial names; "868" finds "868.35 MHz"), failures come back as
readable errors the model can correct, and a call the model writes out as text
instead of emitting it still runs (`lib/wingman/inline_calls.dart`).

Rules of engagement: **weapons tight** (the default) stops before `select`,
`press_button`, `set_option` and `enter_text`, the actions that could make Fox
One transmit or write, and asks the operator to authorize or deny. Reading,
opening and leaving never ask. **Weapons free** acts without asking. Either way
an order stops after 12 tool calls, and **Abort** stops it at once.

Wingman keeps working when the operator leaves the chat: the top bar link shows
a dot while it works, and a strip at the foot of the launcher and app screens
says what it is doing or asking.

The model runs on [flutter_edge_ai](https://pub.dev/packages/flutter_edge_ai)
with its LiteRT-LM engine (`flutter_edge_ai_litertlm`), which downloads the
engine's native libraries during the build. flutter_edge_ai is flutter_gemma
under its new name; flutter_gemma stopped at 1.11.4.

Platform needs, already set by `tool/setup_platforms.dart`: Android has the
`INTERNET` permission (for the download in release builds) and the OpenCL
libraries (GPU; it falls back to the CPU); iOS needs 15.0. LiteRT-LM runs on
arm64 Android 11 (API 30) or newer. On iOS, larger models may also need the
`extended-virtual-addressing` and `increased-memory-limit` entitlements; see the
flutter_edge_ai README.

To add a tool, add a `WingmanTool` to `FoxToolbox.tools` in
`lib/wingman/fox_toolbox.dart`. Mark it `engages: true` if it can make the
device act. The model engine is behind `WingmanEngine`, so tests run the whole
loop against the demo device with a scripted model (`test/wingman_*`).

### Layout

| Path | What it is |
|---|---|
| `lib/protocol/` | Frame codec and message models |
| `lib/transport/` | `FoxTransport` interface, the BLE link, the demo device |
| `lib/device/` | `FoxClient` (requests and events) and `FoxController` (app state) |
| `lib/gui/` | One renderer per firmware view module |
| `lib/screens/` | Link, launcher and session screens; Wingman's chat and setup |
| `lib/wingman/` | Wingman, the on-device assistant: model engine, tools, conversation loop |
| `lib/theme/`, `lib/widgets/` | Monochrome theme and the few shared widgets |
| `assets/logo/` | The wolf logo: `wolf.svg` (the source) and the transparent mark the app shows |
| `tool/icons/` | Launcher icons made from the logo; `tool/setup_platforms.dart` installs them |

### Design

Monochrome, hairline rules, tight sans-serif headlines, small uppercase
monospace labels, square outlined buttons. Colour appears only as status (a green
or orange dot). All of it lives in `lib/theme/fox_theme.dart`.

The style itself is written up in `docs/DESIGN.md` so other apps and websites
can match it; `docs/design/tokens.css` is the same thing as a stylesheet.

The logo is the low-poly wolf in `assets/logo/wolf.svg`. In the app it is the
`FoxLogo` widget (top bar and link screen), drawn from `wolf_mark.png`, which is
the same drawing with its black background removed. The launcher icons keep the
black background. To change the logo, replace the SVG and render the PNGs again
at the sizes in `assets/logo/` and `tool/icons/`.

## Firmware

ESP-IDF v5.5 project for the ESP32-S3 on the board.

```
cd firmware
idf.py set-target esp32s3
idf.py build
```

To flash, put the board in download mode (hold BOOT, press RESET) and run
`idf.py -p <port> flash` on the port that appears; the log is on Fox One's own
USB serial port (`firmware/README.md`, "Build and flash").

`firmware/h2` is a second project, for the board's ESP32-H2 radio. The main firmware
can also run on a PC with simulated hardware (`make -C firmware/targets/host test`).
Layout, status and how to add an application are in `firmware/README.md`.

## Website

`site/` is the site that promotes the device, at https://juano2310.github.io/fox_one/.
It is written in the Risso Design system, like the sites of the studio's other
products, and its pictures are renders of the case model. `python site\build.py`
writes it to `_site/`. `site/README.md` says how it is put together, how to
change it and how the pictures are made.

## Releases

GitHub Actions does the building (`.github/workflows/`):

| Workflow | When | What |
|---|---|---|
| CI | Every pull request, every change to `main` | The firmware's tests on a PC, both firmwares for the board, the app's analysis, tests and an Android build, the site |
| Release | By hand: Actions > Release > Run workflow | Runs CI, then publishes the firmware and the Android app. An empty version means the next one |
| Pages | A change to the site on `main`, and after a release | Publishes the site, with the latest release in its installer |

**Firmware updates** go over USB, from https://juano2310.github.io/fox_one/install/
in Chrome or Edge. It needs download mode (hold BOOT, press RESET, let go of
BOOT) and keeps the pairing code and paired phones unless told to erase. The
version in the source stays `0.1.0`; the Release workflow puts the real one in.

**The Android app** is only published once the repository has its signing key.
Make it once and keep a copy of the file and the password: an app signed with
another key cannot be installed over this one.

```
keytool -genkeypair -keystore foxone.jks -alias foxone -keyalg RSA -keysize 4096 -validity 10000 -dname "CN=Fox One"
[Convert]::ToBase64String([IO.File]::ReadAllBytes("$PWD\foxone.jks")) | gh secret set ANDROID_KEYSTORE_BASE64
gh secret set ANDROID_KEYSTORE_PASSWORD
```

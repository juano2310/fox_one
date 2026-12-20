import 'dart:async';
import 'dart:math';

import '../protocol/frame_codec.dart';
import 'transport.dart';

/// A simulated Fox One, speaking the same protocol as the firmware.
///
/// It exists so the app can be run, designed and tested without hardware. It
/// is deliberately small: a few apps, each a stack of screens.
class DemoTransport implements FoxTransport {
  DemoTransport() {
    _powerTimer = Timer.periodic(const Duration(seconds: 20), (_) {
      _battery = max(5, _battery - 1);
      _emit(<String, Object?>{'evt': 'power', 'pct': _battery, 'mv': 3500 + _battery * 7, 'chg': false});
    });
  }

  final StreamController<List<int>> _incoming = StreamController<List<int>>.broadcast();
  final Completer<void> _closed = Completer<void>();
  final FrameDecoder _decoder = FrameDecoder();
  final Random _random = Random(7);
  final List<_Screen> _stack = <_Screen>[];
  Timer? _powerTimer;
  Timer? _liveTimer;
  String? _app;
  int _vid = 0;
  int _battery = 87;
  int _band = 1;
  int _inputSeq = 0; // the number given to the last gui.event
  int _inputDone = 0; // the last one handled, sent with every view as "in"
  int _viewsSent = 0;

  /// What the app last asked for with [setFastLink]; null before it asked.
  bool? fastLink;

  /// Entries in one `storage.list` answer, as in the firmware.
  static const int _listPage = 64;

  static const List<Map<String, Object?>> _apps = <Map<String, Object?>>[
    <String, Object?>{'id': 'subghz', 'name': 'Sub-GHz', 'cat': 'main', 'icon': 'subghz', 'order': 10},
    <String, Object?>{'id': 'nfc', 'name': 'NFC', 'cat': 'main', 'icon': 'nfc', 'order': 20},
    <String, Object?>{'id': 'lfrfid', 'name': '125 kHz RFID', 'cat': 'main', 'icon': 'rfid', 'order': 30},
    <String, Object?>{'id': 'infrared', 'name': 'Infrared', 'cat': 'main', 'icon': 'ir', 'order': 40},
    <String, Object?>{'id': 'ibutton', 'name': 'iButton', 'cat': 'main', 'icon': 'ibutton', 'order': 50},
    <String, Object?>{'id': 'archive', 'name': 'Files', 'cat': 'main', 'icon': 'files', 'order': 60},
    <String, Object?>{'id': 'about', 'name': 'About', 'cat': 'settings', 'icon': 'about', 'order': 100},
  ];

  static const List<String> _bands = <String>['315.00 MHz', '433.92 MHz', '868.35 MHz', '915.00 MHz'];

  // The SD card, for `storage.list` and the Files app. Entries are
  // `{n: name, d: is folder, s: size in bytes}`, as in docs/PROTOCOL.md.
  static const Map<String, List<Map<String, Object?>>> _storage = <String, List<Map<String, Object?>>>{
    '/ext': <Map<String, Object?>>[
      <String, Object?>{'n': 'subghz', 'd': true, 's': 0},
      <String, Object?>{'n': 'nfc', 'd': true, 's': 0},
      <String, Object?>{'n': 'infrared', 'd': true, 's': 0},
      <String, Object?>{'n': 'apps', 'd': true, 's': 0},
    ],
    '/ext/subghz': <Map<String, Object?>>[
      <String, Object?>{'n': 'gate_433.sub', 'd': false, 's': 1834},
      <String, Object?>{'n': 'weather_station.sub', 'd': false, 's': 2210},
    ],
    '/ext/nfc': <Map<String, Object?>>[
      <String, Object?>{'n': 'office_badge.nfc', 'd': false, 's': 912},
    ],
    '/ext/infrared': <Map<String, Object?>>[
      <String, Object?>{'n': 'living_room_tv.ir', 'd': false, 's': 3488},
    ],
    '/ext/apps': <Map<String, Object?>>[],
  };

  @override
  String get label => 'DEMO';

  @override
  Stream<List<int>> get incoming => _incoming.stream;

  @override
  Future<void> get closed => _closed.future;

  @override
  Future<void> send(List<int> bytes) async {
    for (final Map<String, dynamic> message in _decoder.add(bytes)) {
      // Answer on a later turn of the event loop, as a real link would.
      scheduleMicrotask(() => _handle(message));
    }
  }

  @override
  Future<void> setFastLink(bool fast) async {
    fastLink = fast;
  }

  @override
  Future<void> close() async {
    if (_closed.isCompleted) {
      return;
    }
    _powerTimer?.cancel();
    _liveTimer?.cancel();
    _closed.complete();
    await _incoming.close();
  }

  void _emit(Map<String, Object?> message) {
    if (!_incoming.isClosed) {
      _incoming.add(encodeFrame(message));
    }
  }

  void _reply(Object? id, [Map<String, Object?> fields = const <String, Object?>{}]) {
    final Map<String, Object?> message = <String, Object?>{'id': id, 'ok': true};
    message.addAll(fields);
    _emit(message);
  }

  void _fail(Object? id, String reason) {
    _emit(<String, Object?>{'id': id, 'ok': false, 'err': reason});
  }

  void _handle(Map<String, dynamic> message) {
    final Object? id = message['id'];
    final Object? command = message['cmd'];
    if (command == 'sys.info') {
      _reply(id, <String, Object?>{
        'name': 'Fox One',
        'target': 'demo',
        'fw': '0.1.0',
        'api': 2,
        'sd': true,
        'batt': <String, Object?>{'pct': _battery, 'mv': 3500 + _battery * 7, 'chg': false},
      });
    } else if (command == 'sys.ping') {
      _reply(id);
    } else if (command == 'app.list') {
      _reply(id, <String, Object?>{'apps': _apps});
    } else if (command == 'app.start') {
      final Object? app = message['app'];
      if (_app != null) {
        _fail(id, 'busy');
      } else if (app is String && _apps.any((Map<String, Object?> a) => a['id'] == app)) {
        _reply(id);
        _start(app);
      } else {
        _fail(id, 'unknown app');
      }
    } else if (command == 'app.exit') {
      _reply(id);
      _exit();
    } else if (command == 'gui.sync') {
      _reply(id);
      _show();
    } else if (command == 'gui.event') {
      // As the firmware's gui service: refused at once when it cannot apply,
      // otherwise numbered, and the views sent after it carry the number.
      if (_app == null || _stack.isEmpty) {
        _fail(id, 'no app');
      } else if (message['vid'] != _vid) {
        _fail(id, 'stale view');
      } else {
        final int seq = ++_inputSeq;
        _reply(id, <String, Object?>{'seq': seq});
        _inputDone = seq;
        final int before = _viewsSent;
        _onGuiEvent(message);
        if (_viewsSent == before) {
          _show(); // nothing changed on screen: still say the input is done
        }
      }
    } else if (command == 'storage.list') {
      final String? key = _storageKey(message['path']);
      final List<Map<String, Object?>>? entries = key == null ? null : _storage[key];
      if (entries == null) {
        _fail(id, 'not found');
      } else {
        final Object? from = message['from'];
        final int start = from is int ? from.clamp(0, entries.length) : 0;
        final int end = min(start + _listPage, entries.length);
        _reply(id, <String, Object?>{'entries': entries.sublist(start, end), 'more': end < entries.length});
      }
    } else {
      _fail(id, 'unknown command');
    }
  }

  /// The firmware's paths: "/" is the card, and "/ext" names it too.
  static String? _storageKey(Object? path) {
    if (path is! String || !path.startsWith('/') || path.contains('..')) {
      return null;
    }
    String key = path;
    while (key.length > 1 && key.endsWith('/')) {
      key = key.substring(0, key.length - 1);
    }
    if (key == '/ext' || key.startsWith('/ext/')) {
      return key;
    }
    return key == '/' ? '/ext' : '/ext$key';
  }

  // ---- a very small "loader" and "gui"

  void _start(String app) {
    _app = app;
    _emit(<String, Object?>{'evt': 'app.state', 'app': app, 'running': true});
    _push(_rootScreen(app));
  }

  void _exit() {
    final String? app = _app;
    if (app == null) {
      return;
    }
    _liveTimer?.cancel();
    _stack.clear();
    _app = null;
    _viewsSent += 1;
    _emit(<String, Object?>{'evt': 'gui.view', 'app': app, 'vid': ++_vid, 'in': _inputDone, 'view': null});
    _emit(<String, Object?>{'evt': 'app.state', 'app': app, 'running': false});
  }

  void _push(_Screen screen) {
    _liveTimer?.cancel();
    _stack.add(screen);
    _vid += 1;
    _show();
    if (screen.live) {
      _liveTimer = Timer.periodic(const Duration(milliseconds: 700), (_) => _show());
    }
  }

  void _pop() {
    _liveTimer?.cancel();
    if (_stack.isNotEmpty) {
      _stack.removeLast();
    }
    if (_stack.isEmpty) {
      _exit();
      return;
    }
    _vid += 1;
    _show();
  }

  void _show() {
    final String? app = _app;
    if (app == null || _stack.isEmpty) {
      return;
    }
    _viewsSent += 1;
    _emit(<String, Object?>{'evt': 'gui.view', 'app': app, 'vid': _vid, 'in': _inputDone, 'view': _stack.last.build()});
  }

  void _onGuiEvent(Map<String, dynamic> event) {
    final Object? type = event['t'];
    if (type == 'back') {
      _pop();
      return;
    }
    final void Function(Map<String, dynamic> event)? handler = _stack.last.onEvent;
    if (handler != null) {
      handler(event);
    }
  }

  // ---- screens

  _Screen _menu(String header, List<String> labels, void Function(int index) onSelect) {
    return _Screen(
      build: () => <String, Object?>{
        'type': 'submenu',
        'header': header,
        'items': <Map<String, Object?>>[
          for (int i = 0; i < labels.length; i++) <String, Object?>{'l': labels[i], 'i': i},
        ],
        'sel': 0,
      },
      onEvent: (Map<String, dynamic> event) {
        final Object? index = event['i'];
        if (event['t'] == 'select' && index is int) {
          onSelect(index);
        }
      },
    );
  }

  _Screen _dialog(String header, String text) {
    return _Screen(
      build: () => <String, Object?>{'type': 'dialog', 'header': header, 'text': text, 'center': 'OK'},
      onEvent: (Map<String, dynamic> event) {
        if (event['t'] == 'button') {
          _pop();
        }
      },
    );
  }

  _Screen _rootScreen(String app) {
    if (app == 'subghz') {
      return _menu('Sub-GHz', const <String>['RSSI meter', 'Radio status', 'Read', 'Saved'], (int i) {
        if (i == 0) {
          _push(_rssiScreen());
        } else if (i == 1) {
          _push(_Screen(
            build: () => <String, Object?>{
              'type': 'text_box',
              'header': 'Radio status',
              'text': '433 MHz  CC1101  part 0x00  version 0x14  OK\n'
                  '915 MHz  CC1101  part 0x00  version 0x14  OK',
            },
          ));
        } else {
          _push(_dialog('Not in the demo', 'This screen needs a real radio.'));
        }
      });
    }
    if (app == 'nfc') {
      return _menu('NFC', const <String>['Read card', 'Reader info'], (int i) {
        if (i == 0) {
          _push(_Screen(build: () => <String, Object?>{'type': 'loading', 'text': 'Hold a card to the back of the device'}));
          Timer(const Duration(seconds: 2), () {
            if (_app == 'nfc' && _stack.length == 2) {
              _stack.removeLast();
              _emit(<String, Object?>{'evt': 'notify', 'seq': 'success'});
              _push(_Screen(
                build: () => <String, Object?>{
                  'type': 'popup',
                  'header': 'ISO 14443-A',
                  'text': 'UID 04 A2 3B 91 5C 61 80',
                  'icon': 'ok',
                },
                onEvent: (Map<String, dynamic> _) => _pop(),
              ));
            }
          });
        } else {
          _push(_dialog('PN532', 'Firmware 1.6'));
        }
      });
    }
    if (app == 'archive') {
      return _folderScreen('/ext');
    }
    if (app == 'about') {
      return _Screen(
        build: () => <String, Object?>{
          'type': 'text_box',
          'header': 'About',
          'text': 'Fox One (demo device)\nFirmware 0.1.0\nTarget demo\nProtocol 2',
        },
      );
    }
    return _menu(_nameOf(app), const <String>['Read', 'Saved'], (int i) {
      _push(_dialog('Not in the demo', 'This screen needs real hardware.'));
    });
  }

  _Screen _folderScreen(String path) {
    final List<Map<String, Object?>> entries = _storage[path] ?? const <Map<String, Object?>>[];
    final List<String> labels = <String>[
      for (final Map<String, Object?> entry in entries) entry['d'] == true ? '${entry['n']}/' : entry['n']! as String,
    ];
    return _menu(path, labels, (int i) {
      final Map<String, Object?> entry = entries[i];
      final String child = '$path/${entry['n']}';
      if (entry['d'] != true) {
        _push(_dialog(entry['n']! as String, '${entry['s']} bytes\n$child'));
      } else if ((_storage[child] ?? const <Map<String, Object?>>[]).isEmpty) {
        _push(_dialog('Empty', 'Nothing saved here yet.'));
      } else {
        _push(_folderScreen(child));
      }
    });
  }

  _Screen _rssiScreen() {
    return _Screen(
      live: true,
      build: () => <String, Object?>{
        'type': 'var_list',
        'header': 'RSSI meter',
        'items': <Map<String, Object?>>[
          <String, Object?>{'l': 'Frequency', 'v': _bands[_band], 'n': _bands.length, 'c': _band, 'vals': _bands},
          <String, Object?>{'l': 'RSSI', 'v': '${-95 + _random.nextInt(30)} dBm', 'n': 1, 'c': 0},
        ],
        'sel': 0,
      },
      onEvent: (Map<String, dynamic> event) {
        final Object? choice = event['c'];
        if (event['t'] == 'change' && event['i'] == 0 && choice is int && choice >= 0 && choice < _bands.length) {
          _band = choice;
          _show();
        }
      },
    );
  }

  String _nameOf(String app) {
    for (final Map<String, Object?> entry in _apps) {
      if (entry['id'] == app) {
        return entry['name']! as String;
      }
    }
    return app;
  }
}

class _Screen {
  _Screen({required this.build, this.onEvent, this.live = false});

  final Map<String, Object?> Function() build;
  final void Function(Map<String, dynamic> event)? onEvent;
  final bool live;
}

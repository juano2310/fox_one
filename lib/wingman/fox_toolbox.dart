import 'dart:async';
import 'dart:math';

import 'package:flutter/foundation.dart';

import '../device/fox_client.dart';
import '../device/fox_controller.dart';
import '../protocol/messages.dart';
import 'wingman_engine.dart';

/// What running a tool produced.
class ToolOutcome {
  const ToolOutcome(this.data, this.summary, {this.ok = true});

  ToolOutcome.failed(String reason)
      : data = <String, Object?>{'error': reason},
        summary = reason,
        ok = false;

  final bool ok;

  /// Sent back to the model.
  final Map<String, Object?> data;

  /// Shown to the operator under the action: a few short lines.
  final String summary;
}

/// One thing Wingman can do.
class WingmanTool {
  const WingmanTool({
    required this.name,
    required this.description,
    required this.parameters,
    required this.engages,
    required this.label,
    required this.run,
  });

  final String name;
  final String description;

  /// JSON schema of the arguments.
  final Map<String, Object?> parameters;

  /// True when the action can make Fox One do something on its own (transmit,
  /// emulate, write, delete). Under "weapons tight" these wait for the
  /// operator. Reading, opening, leaving and closing do not.
  final bool engages;

  /// The action as the operator reads it: `Select "Radio status"`.
  final String Function(Map<String, dynamic> args) label;

  final Future<ToolOutcome> Function(Map<String, dynamic> args) run;

  WingmanToolSpec get spec => WingmanToolSpec(name: name, description: description, parameters: parameters);
}

/// A step the tool cannot take, with the reason for the model.
class _Refused implements Exception {
  const _Refused(this.reason);

  final String reason;
}

/// Wingman's hands: tools that work Fox One through the same link protocol
/// the screens use (docs/PROTOCOL.md), plus one that moves this app.
///
/// Each action waits for the screen it causes and returns that screen, so
/// the model always decides its next step from what is really on Fox One.
class FoxToolbox {
  FoxToolbox(this.fox, {required this.showDeviceScreen, this.stepTimeout = const Duration(seconds: 4)});

  final FoxController fox;

  /// Hides Wingman so the operator sees Fox One's screen.
  final VoidCallback showDeviceScreen;

  /// How long an action waits for the next screen.
  final Duration stepTimeout;

  late final List<WingmanTool> tools = <WingmanTool>[
    WingmanTool(
      name: 'device_status',
      description: 'Report Fox One battery, firmware, SD card and which app is open.',
      parameters: _schema(),
      engages: false,
      label: (_) => 'Device status',
      run: (_) => _deviceStatus(),
    ),
    WingmanTool(
      name: 'open_app',
      description: 'Start an app on Fox One and return its first screen. Closes any other open app first.',
      parameters: _schema(<String, Object?>{'app': _string('App id or name, for example subghz or Sub-GHz')}, <String>['app']),
      engages: false,
      label: (Map<String, dynamic> args) => 'Open ${_findApp(_text(args['app']))?.name ?? _text(args['app'])}',
      run: _openApp,
    ),
    WingmanTool(
      name: 'read_screen',
      description: 'Return what is on Fox One\'s screen now. Pass wait_seconds to first wait for the screen to change, '
          'for example while it shows that it is working.',
      parameters: _schema(<String, Object?>{'wait_seconds': _integer('Optional. 0 to 15.')}),
      engages: false,
      label: (Map<String, dynamic> args) => _int(args['wait_seconds']) > 0 ? 'Watch the screen' : 'Read the screen',
      run: _readScreen,
    ),
    WingmanTool(
      name: 'select',
      description: 'Pick an item on the screen by its name or number: a menu entry, a settings row or a dialog button.',
      parameters: _schema(<String, Object?>{'item': _string('The item as the screen names it, for example Radio status')}, <String>['item']),
      engages: true,
      label: (Map<String, dynamic> args) => 'Select "${_text(args['item'])}"',
      run: _select,
    ),
    WingmanTool(
      name: 'press_button',
      description: 'Press a button on a dialog or result screen, by its label (for example OK) or position (left, center, right).',
      parameters: _schema(<String, Object?>{'button': _string('Button label or position')}, <String>['button']),
      engages: true,
      label: (Map<String, dynamic> args) => 'Press "${_text(args['button'])}"',
      run: _pressButton,
    ),
    WingmanTool(
      name: 'set_option',
      description: 'Change a settings row to a value, for example row Frequency, value 868.35 MHz. '
          'Use one of the row\'s choices when the screen lists them.',
      parameters: _schema(
        <String, Object?>{'row': _string('Row name'), 'value': _string('The value as Fox One writes it')},
        <String>['row', 'value'],
      ),
      engages: true,
      label: (Map<String, dynamic> args) => 'Set ${_text(args['row'])} to ${_text(args['value'])}',
      run: _setOption,
    ),
    WingmanTool(
      name: 'enter_text',
      description: 'Type text into a text prompt on Fox One and save it.',
      parameters: _schema(<String, Object?>{'text': _string('The text to enter')}, <String>['text']),
      engages: true,
      label: (Map<String, dynamic> args) => 'Enter "${_text(args['text'])}"',
      run: _enterText,
    ),
    WingmanTool(
      name: 'go_back',
      description: 'Go back one screen, like the Back key. On an app\'s first screen this closes the app.',
      parameters: _schema(),
      engages: false,
      label: (_) => 'Back',
      run: (_) async => _event(_requireView(), 'back'),
    ),
    WingmanTool(
      name: 'close_app',
      description: 'Close the app that is open on Fox One.',
      parameters: _schema(),
      engages: false,
      label: (_) => 'Close app',
      run: (_) => _closeApp(),
    ),
    WingmanTool(
      name: 'list_files',
      description: 'List the files and folders in a folder on Fox One\'s SD card. The card is /ext.',
      parameters: _schema(<String, Object?>{'path': _string('Folder, for example /ext/subghz. Default /ext')}),
      engages: false,
      label: (Map<String, dynamic> args) => 'List ${_folder(args['path'])}',
      run: _listFiles,
    ),
    WingmanTool(
      name: 'show_device_screen',
      description: 'Hide this chat and put Fox One\'s screen in front of the operator. '
          'Call it last, when the operator asked to open, show or go to something.',
      parameters: _schema(),
      engages: false,
      label: (_) => 'Show device screen',
      run: (_) async {
        final RemoteView? view = fox.view;
        final String where = view == null ? 'the app list' : _place(view);
        showDeviceScreen();
        return ToolOutcome(<String, Object?>{'shown': where}, 'Showing $where.');
      },
    ),
  ];

  Set<String> get names => <String>{for (final WingmanTool tool in tools) tool.name};

  List<WingmanToolSpec> get specs => <WingmanToolSpec>[for (final WingmanTool tool in tools) tool.spec];

  WingmanTool? find(String name) {
    for (final WingmanTool tool in tools) {
      if (tool.name == name) {
        return tool;
      }
    }
    return null;
  }

  /// Runs [tool]. Never throws: a failure comes back as an outcome the model
  /// can read and correct.
  Future<ToolOutcome> run(WingmanTool tool, Map<String, dynamic> args) async {
    try {
      return await tool.run(args);
    } on _Refused catch (e) {
      return ToolOutcome.failed(e.reason);
    } on FoxRequestError catch (e) {
      return ToolOutcome.failed(_explain(e));
    } on TimeoutException {
      return ToolOutcome.failed('Fox One did not answer in time.');
    } catch (e) {
      return ToolOutcome.failed('$e');
    }
  }

  /// The model's standing instructions. The app list is this Fox One's.
  String instructions() {
    final String apps = fox.apps.map((AppEntry app) => '${app.id} (${app.name})').join(', ');
    return '''
You are Wingman, the assistant built into the Fox One app. You run entirely on this phone.
Fox One is a pocket multi-radio tool with no screen of its own. This phone is its screen and keypad.

You work Fox One with tools, the way the operator would tap its screen:
- open_app starts an app and returns its first screen.
- select picks a menu item, settings row or button by name. set_option changes a settings row. press_button presses a dialog button. enter_text fills a text prompt.
- read_screen returns the current screen. When it says Fox One is working, call read_screen with wait_seconds 5.
- go_back and close_app leave screens.
- device_status reports battery, firmware and SD card. list_files lists the SD card.
- show_device_screen puts Fox One's screen in front of the operator. Call it last when the operator asks you to open or show something.

Rules:
- Use tools to act and to find facts. Never invent readings, IDs, files or results.
- Go one step at a time. Decide each step from the screen the last tool returned.
- Only pick items the screen lists.
- If a tool fails, read its error and fix the step once. If it fails again, tell the operator.
- If the operator denies an action, stop and ask what to do instead.
- Each order starts with a line in brackets: Fox One's state when it was given.
- Reply like a calm wingman on the radio: one to three short sentences. Quote values exactly as Fox One shows them, with units.

Apps on this Fox One: $apps.''';
  }

  /// One line on Fox One's state, put in front of each order.
  String situation() {
    final RemoteView? view = fox.view;
    final BatteryInfo? battery = fox.info?.battery;
    final String where = view == null ? 'no app open' : '${_place(view)} on screen';
    final String power = battery == null || battery.percent < 0 ? '' : ', battery ${battery.percent}%';
    return '[Fox One: $where$power]';
  }

  // ---- tools

  Future<ToolOutcome> _deviceStatus() async {
    DeviceInfo? info = fox.info;
    try {
      info = DeviceInfo.fromJson(await fox.request('sys.info'));
    } on FoxRequestError {
      if (info == null) {
        rethrow;
      }
    }
    final DeviceInfo current = info;
    final BatteryInfo? battery = current.battery;
    final int? percent = battery == null || battery.percent < 0 ? null : battery.percent;
    final String? running = fox.runningApp;
    final String open = running == null ? 'none' : fox.appName(running);
    final bool charging = battery?.charging ?? false;
    return ToolOutcome(
      <String, Object?>{
        'name': current.name,
        'firmware': current.firmware,
        'target': current.target,
        'battery_percent': percent,
        'charging': charging,
        'sd_card': current.sdPresent ? 'present' : 'none',
        'link': fox.linkLabel,
        'open_app': open,
      },
      '${current.name} · FW ${current.firmware} · ${current.target}\n'
      'Battery ${percent == null ? '--' : '$percent%'}${charging ? ' charging' : ''} · '
      'SD ${current.sdPresent ? 'ok' : 'none'}\n'
      'Open app: $open',
    );
  }

  Future<ToolOutcome> _openApp(Map<String, dynamic> args) async {
    final String query = _text(args['app']);
    final AppEntry? app = _findApp(query);
    if (app == null) {
      throw _Refused('No app called "$query". Apps: ${fox.apps.map((AppEntry a) => a.id).join(', ')}.');
    }
    if (fox.runningApp == app.id && fox.view != null) {
      return _screen(note: '${app.name} was already open.');
    }
    if (fox.runningApp != null) {
      await fox.request('app.exit');
      await _waitFor(() => fox.runningApp == null);
    }
    final int? before = fox.view?.vid;
    await fox.request('app.start', <String, Object?>{'app': app.id});
    await _waitFor(() => fox.view != null && fox.view!.vid != before);
    return _screen();
  }

  Future<ToolOutcome> _readScreen(Map<String, dynamic> args) async {
    final int seconds = _int(args['wait_seconds']).clamp(0, 15);
    if (seconds > 0) {
      final int? before = fox.view?.vid;
      await _waitFor(() => fox.view?.vid != before, Duration(seconds: seconds));
    }
    return _screen();
  }

  Future<ToolOutcome> _select(Map<String, dynamic> args) async {
    final RemoteView view = _requireView();
    final String query = _text(args['item']);
    final List<Map<String, dynamic>> items = view.items;
    final List<String> labels = <String>[for (final Map<String, dynamic> item in items) itemString(item, 'l')];
    switch (view.type) {
      case 'submenu':
        final int row = matchLabel(labels, query);
        if (row < 0) {
          throw _Refused('No item "$query" here. Items: ${labels.join(', ')}.');
        }
        return _event(view, 'select', <String, Object?>{'i': itemInt(items[row], 'i', row)});
      case 'var_list':
        final int row = matchLabel(labels, query);
        if (row < 0) {
          throw _Refused('No row "$query" here. Rows: ${labels.join(', ')}.');
        }
        return _event(view, 'select', <String, Object?>{'i': row}, const Duration(seconds: 1));
      case 'dialog':
        return _pressButton(<String, dynamic>{'button': query});
      case 'popup':
        return _event(view, 'ok');
      default:
        throw _Refused('There is nothing to select on this screen (${_kind(view)}).');
    }
  }

  Future<ToolOutcome> _pressButton(Map<String, dynamic> args) async {
    final RemoteView view = _requireView();
    final String query = _text(args['button']);
    if (view.type == 'popup') {
      return _event(view, 'ok');
    }
    if (view.type == 'text_input') {
      throw const _Refused('This is a text prompt. Use enter_text.');
    }
    if (view.type != 'dialog') {
      throw _Refused('There is no button on this screen (${_kind(view)}).');
    }
    final List<String> keys = <String>[
      for (final String key in const <String>['left', 'center', 'right'])
        if (view.stringOrNull(key) != null) key,
    ];
    if (keys.isEmpty) {
      throw const _Refused('This dialog has no buttons. Use go_back.');
    }
    final List<String> labels = <String>[for (final String key in keys) view.stringOrNull(key)!];
    int at = matchLabel(labels, query);
    if (at < 0) {
      final String position = _norm(query) == 'middle' ? 'center' : _norm(query);
      at = keys.indexOf(position);
    }
    if (at < 0) {
      throw _Refused('No button "$query". Buttons: ${labels.join(', ')}.');
    }
    return _event(view, 'button', <String, Object?>{'b': keys[at]});
  }

  Future<ToolOutcome> _setOption(Map<String, dynamic> args) async {
    final RemoteView view = _requireView();
    if (view.type != 'var_list') {
      throw _Refused('This screen has no settings rows (${_kind(view)}).');
    }
    final List<String> labels = <String>[for (final Map<String, dynamic> item in view.items) itemString(item, 'l')];
    final int row = matchLabel(labels, _text(args['row']));
    if (row < 0) {
      throw _Refused('No row "${_text(args['row'])}". Rows: ${labels.join(', ')}.');
    }
    final String name = labels[row];
    final String want = _text(args['value']);
    final int count = itemInt(view.items[row], 'n', 1);
    if (count <= 1) {
      throw _Refused('$name cannot be changed. It shows ${itemString(view.items[row], 'v')}.');
    }
    final List<String>? values = itemValues(view.items[row]);
    if (values != null) {
      // The row names its values: one step straight to the one asked for.
      int at = -1;
      for (int i = 0; i < values.length && at < 0; i++) {
        if (valueMatches(values[i], want)) {
          at = i;
        }
      }
      if (at < 0) {
        throw _Refused('$name has no value "$want". Choices: ${values.join(', ')}.');
      }
      if (itemInt(view.items[row], 'c') != at) {
        final int seq = await _send(view, 'change', <String, Object?>{'i': row, 'c': at});
        await _waitFor(() {
          final RemoteView? latest = fox.view;
          return _handled(seq, view) ||
              (latest != null && latest.items.length > row && itemInt(latest.items[row], 'c') == at);
        }, const Duration(seconds: 2));
      }
      final RemoteView? now = fox.view;
      if (now == null || now.vid != view.vid || now.items.length <= row) {
        throw _Refused('The screen changed while setting $name.');
      }
      return _screen(note: '$name is now ${itemString(now.items[row], 'v')}.');
    }
    // Firmware that does not list the values: step through them. At most one
    // full turn; the last step puts the row back where it started.
    final List<String> seen = <String>[];
    final int steps = min(count, 64);
    for (int step = 0; step <= steps; step++) {
      final RemoteView? current = fox.view;
      if (current == null || current.vid != view.vid || current.items.length <= row) {
        throw _Refused('The screen changed while setting $name.');
      }
      final Map<String, dynamic> item = current.items[row];
      final String value = itemString(item, 'v');
      if (step < steps && valueMatches(value, want)) {
        return _screen(note: '$name is now $value.');
      }
      if (step == steps) {
        break;
      }
      seen.add(value);
      final int next = (itemInt(item, 'c') + 1) % count;
      final int seq = await _send(current, 'change', <String, Object?>{'i': row, 'c': next});
      await _waitFor(() {
        final RemoteView? latest = fox.view;
        return latest == null ||
            latest.vid != current.vid ||
            (seq > 0 && fox.inputDone >= seq) ||
            (latest.items.length > row && itemInt(latest.items[row], 'c') == next);
      }, const Duration(seconds: 2));
    }
    throw _Refused('$name has no value "$want". Choices: ${seen.join(', ')}.');
  }

  Future<ToolOutcome> _enterText(Map<String, dynamic> args) async {
    final RemoteView view = _requireView();
    if (view.type != 'text_input') {
      throw _Refused('There is no text prompt on this screen (${_kind(view)}).');
    }
    final int max = view.intOf('max', 32);
    String text = _text(args['text']);
    if (max > 0 && text.length > max) {
      text = text.substring(0, max);
    }
    return _event(view, 'text', <String, Object?>{'v': text});
  }

  Future<ToolOutcome> _closeApp() async {
    final String? running = fox.runningApp;
    if (running == null) {
      return const ToolOutcome(<String, Object?>{'closed': 'none', 'note': 'No app was open.'}, 'No app was open.');
    }
    final String name = fox.appName(running);
    await fox.request('app.exit');
    await _waitFor(() => fox.runningApp == null);
    return ToolOutcome(<String, Object?>{'closed': name}, 'Closed $name.');
  }

  /// More than this many entries would crowd out the model's context.
  static const int _listMax = 200;

  Future<ToolOutcome> _listFiles(Map<String, dynamic> args) async {
    final String path = _folder(args['path']);
    final List<Map<String, Object?>> entries = <Map<String, Object?>>[];
    final List<String> lines = <String>[];
    bool more = true;
    // A long folder comes in pages ("more"); each asks from where the last stopped.
    while (more && entries.length < _listMax) {
      final Map<String, dynamic> reply = await fox.request('storage.list', <String, Object?>{
        'path': path,
        if (entries.isNotEmpty) 'from': entries.length,
      });
      final Object? raw = reply['entries'];
      final int before = entries.length;
      if (raw is List) {
        for (final Object? item in raw) {
          if (item is! Map<String, dynamic>) {
            continue;
          }
          final String name = itemString(item, 'n');
          final bool folder = item['d'] == true;
          final int bytes = itemInt(item, 's');
          entries.add(<String, Object?>{'name': name, 'type': folder ? 'folder' : 'file', if (!folder) 'bytes': bytes});
          lines.add(folder ? '$name/' : '$name  ${_size(bytes)}');
        }
      }
      more = reply['more'] == true && entries.length > before;
    }
    return ToolOutcome(
      <String, Object?>{'path': path, 'entries': entries, if (more) 'note': 'There are more than ${entries.length} entries; only these are listed.'},
      lines.isEmpty ? '$path is empty.' : <String>[...lines, if (more) '…'].join('\n'),
    );
  }

  // ---- helpers

  RemoteView _requireView() {
    final RemoteView? view = fox.view;
    if (view == null) {
      throw const _Refused('No app screen is open. Use open_app first.');
    }
    return view;
  }

  /// Sends one input to [view] and returns the number the firmware gave it,
  /// or 0 from firmware older than protocol 2.
  Future<int> _send(RemoteView view, String type, [Map<String, Object?> fields = const <String, Object?>{}]) async {
    final Map<String, Object?> args = <String, Object?>{'vid': view.vid, 't': type};
    args.addAll(fields);
    final Map<String, dynamic> reply = await fox.request('gui.event', args);
    final Object? seq = reply['seq'];
    return seq is int ? seq : 0;
  }

  /// Whether the screen now shows what input [seq] on [view] led to. Without
  /// a number (old firmware) only a change of view tells.
  bool _handled(int seq, RemoteView view) {
    final RemoteView? now = fox.view;
    if (now == null || now.vid != view.vid) {
      return true;
    }
    return seq > 0 && fox.inputDone >= seq;
  }

  /// Sends one input to [view] and returns the screen it leads to.
  Future<ToolOutcome> _event(
    RemoteView view,
    String type, [
    Map<String, Object?> fields = const <String, Object?>{},
    Duration? wait,
  ]) async {
    final int seq = await _send(view, type, fields);
    await _waitFor(() => _handled(seq, view), wait);
    if (fox.view == null && fox.runningApp != null) {
      // The app is closing: the empty view comes first, then the app.state
      // event. Wait for it, so the screen is not reported as "starting".
      await _waitFor(() => fox.runningApp == null || fox.view != null, const Duration(seconds: 1));
    }
    return _screen();
  }

  Future<void> _waitFor(bool Function() done, [Duration? timeout]) async {
    if (done()) {
      return;
    }
    final Completer<void> reached = Completer<void>();
    void check() {
      if (!reached.isCompleted && done()) {
        reached.complete();
      }
    }

    fox.addListener(check);
    try {
      await reached.future.timeout(timeout ?? stepTimeout);
    } on TimeoutException {
      // The caller reports whatever is on screen now.
    } finally {
      fox.removeListener(check);
    }
  }

  ToolOutcome _screen({String? note}) {
    final Map<String, Object?> data = describeScreen(fox);
    if (note != null) {
      data['note'] = note;
    }
    return ToolOutcome(data, screenSummary(fox));
  }

  AppEntry? _findApp(String query) {
    final List<AppEntry> apps = fox.apps;
    for (final AppEntry app in apps) {
      if (app.id.toLowerCase() == query.trim().toLowerCase()) {
        return app;
      }
    }
    int at = matchLabel(<String>[for (final AppEntry app in apps) app.name], query);
    if (at < 0) {
      at = matchLabel(<String>[for (final AppEntry app in apps) app.id], query);
    }
    return at < 0 ? null : apps[at];
  }

  String _place(RemoteView view) {
    final String app = fox.appName(view.app);
    final String header = view.header;
    return header.isEmpty || header == app ? app : '$app, $header';
  }

  static String _explain(FoxRequestError e) {
    switch (e.reason) {
      case 'not linked':
      case 'link closed':
        return 'Fox One is not linked.';
      case 'busy':
        return 'Another app is open on Fox One. Close it first.';
      case 'no answer':
        return 'Fox One did not answer.';
      case 'stale view':
        return 'The screen changed before that arrived. Call read_screen, then try again.';
      case 'no app':
        return 'No app is open on Fox One. Use open_app first.';
      case 'app busy':
        return 'Fox One is busy. Call read_screen with wait_seconds 3, then try again.';
      case 'reply too large':
        return 'Fox One\'s answer was too large to send.';
      default:
        return '${e.command} failed: ${e.reason}.';
    }
  }

  static String _folder(Object? raw) {
    String path = _text(raw);
    if (path.isEmpty) {
      return '/ext';
    }
    if (!path.startsWith('/')) {
      path = '/ext/$path';
    }
    while (path.length > 1 && path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }
    return path;
  }

  static String _size(int bytes) {
    if (bytes < 1024) {
      return '$bytes B';
    }
    if (bytes < 1024 * 1024) {
      return '${(bytes / 1024).toStringAsFixed(1)} KB';
    }
    return '${(bytes / (1024 * 1024)).toStringAsFixed(1)} MB';
  }
}

// ---- describing screens

/// The screen on Fox One, in a shape a small model reads easily. Each kind
/// carries a `next` hint: which tool moves it forward.
Map<String, Object?> describeScreen(FoxController fox) {
  final RemoteView? view = fox.view;
  if (view == null) {
    if (fox.runningApp != null) {
      return <String, Object?>{
        'screen': 'none',
        'app': fox.appName(fox.runningApp!),
        'next': 'The app is starting. Call read_screen with wait_seconds 3.',
      };
    }
    return <String, Object?>{'screen': 'none', 'note': 'No app is open. Fox One is on its app list.'};
  }
  final Map<String, Object?> out = <String, Object?>{'app': fox.appName(view.app)};
  final List<Map<String, dynamic>> items = view.items;
  switch (view.type) {
    case 'submenu':
      out['screen'] = 'menu';
      out['title'] = view.header;
      out['items'] = <String>[for (final Map<String, dynamic> item in items) itemString(item, 'l')];
      out['next'] = 'select an item by name';
    case 'var_list':
      out['screen'] = 'settings';
      out['title'] = view.header;
      out['rows'] = <Map<String, Object?>>[
        for (final Map<String, dynamic> item in items)
          <String, Object?>{
            'row': itemString(item, 'l'),
            'value': itemString(item, 'v'),
            if (itemInt(item, 'n', 1) > 1) 'adjustable': true,
            if (itemValues(item) != null) 'choices': itemValues(item),
          },
      ];
      out['next'] = 'set_option changes an adjustable row; read_screen with wait_seconds gives fresh readings';
    case 'dialog':
      out['screen'] = 'dialog';
      out['title'] = view.header;
      out['text'] = _clip(view.text);
      out['buttons'] = <String>[
        for (final String key in const <String>['left', 'center', 'right'])
          if (view.stringOrNull(key) != null) view.stringOrNull(key)!,
      ];
      out['next'] = 'press_button with one of the buttons, or go_back';
    case 'popup':
      out['screen'] = 'result';
      out['title'] = view.header;
      out['text'] = _clip(view.text);
      out['outcome'] = view.stringOrNull('icon') ?? 'info';
      out['next'] = 'press_button OK to dismiss';
    case 'text_input':
      out['screen'] = 'text prompt';
      out['title'] = view.header;
      out['text'] = view.text;
      out['max_length'] = view.intOf('max', 32);
      out['next'] = 'enter_text';
    case 'text_box':
      out['screen'] = 'text';
      out['title'] = view.header;
      out['text'] = _clip(view.text);
    case 'loading':
      out['screen'] = 'working';
      out['text'] = view.text;
      out['next'] = 'Fox One is busy. Call read_screen with wait_seconds 5 for the result.';
    default:
      out['screen'] = view.type;
      out['note'] = 'This app does not know this kind of screen. Use go_back.';
  }
  return out;
}

/// The same screen in a few lines for the operator.
String screenSummary(FoxController fox) {
  final RemoteView? view = fox.view;
  if (view == null) {
    return fox.runningApp == null ? 'No app open.' : '${fox.appName(fox.runningApp!)} is starting.';
  }
  final String app = fox.appName(view.app);
  final String title = view.header.isEmpty || view.header == app ? app : '$app · ${view.header}';
  final List<Map<String, dynamic>> items = view.items;
  switch (view.type) {
    case 'submenu':
      return '$title\n${items.map((Map<String, dynamic> i) => itemString(i, 'l')).join(' · ')}';
    case 'var_list':
      return <String>[
        title,
        for (final Map<String, dynamic> item in items) '${itemString(item, 'l')}  ${itemString(item, 'v')}',
      ].join('\n');
    case 'dialog':
    case 'text_box':
    case 'popup':
      final List<String> lines = view.text.split('\n');
      final String text = lines.length > 8 ? '${lines.take(8).join('\n')}\n…' : view.text;
      return text.isEmpty ? title : '$title\n$text';
    case 'text_input':
      return '$title\n"${view.text}"';
    case 'loading':
      return view.text.isEmpty ? '$app · working' : '$app · ${view.text}';
    default:
      return title;
  }
}

String _clip(String text) => text.length > 1500 ? '${text.substring(0, 1500)}…' : text;

/// The kind of screen, in words, for error messages.
String _kind(RemoteView view) {
  switch (view.type) {
    case 'submenu':
      return 'a menu';
    case 'var_list':
      return 'a settings list';
    case 'dialog':
      return 'a dialog';
    case 'popup':
      return 'a result';
    case 'text_input':
      return 'a text prompt';
    case 'text_box':
      return 'a page of text';
    case 'loading':
      return 'Fox One is working';
    default:
      return view.type;
  }
}

// ---- matching what the model says to what the screen shows

String _norm(String value) => value.toLowerCase().replaceAll(RegExp(r'[^a-z0-9.]'), '');

/// Index of the label [query] names, or -1. Tries an exact match, then a row
/// number ("2", "02"), then a prefix, then a part of the label.
@visibleForTesting
int matchLabel(List<String> labels, String query) {
  final String q = _norm(query);
  if (q.isEmpty) {
    return -1;
  }
  for (int i = 0; i < labels.length; i++) {
    if (_norm(labels[i]) == q) {
      return i;
    }
  }
  final RegExpMatch? number = RegExp(r'^(?:item|row|number|no\.?|#)?\s*0*(\d+)$').firstMatch(query.trim().toLowerCase());
  if (number != null) {
    final int n = int.parse(number.group(1)!);
    if (n >= 1 && n <= labels.length) {
      return n - 1;
    }
  }
  for (int i = 0; i < labels.length; i++) {
    if (_norm(labels[i]).startsWith(q)) {
      return i;
    }
  }
  for (int i = 0; i < labels.length; i++) {
    final String label = _norm(labels[i]);
    if (label.contains(q) || (label.length >= 3 && q.contains(label))) {
      return i;
    }
  }
  return -1;
}

/// Whether the value Fox One shows is the one the model asked for. Numbers
/// are compared as numbers: "868" matches "868.35 MHz", "8" does not.
@visibleForTesting
bool valueMatches(String shown, String wanted) {
  final double? a = _number(shown);
  final double? b = _number(wanted);
  if (a != null && b != null) {
    if ((a - b).abs() < 0.005) {
      return true;
    }
    return b == b.truncateToDouble() && !wanted.contains('.') && a.truncateToDouble() == b;
  }
  final String s = _norm(shown);
  final String w = _norm(wanted);
  if (w.isEmpty || s.isEmpty) {
    return false;
  }
  return s == w || (w.length >= 2 && s.startsWith(w)) || w.startsWith(s);
}

double? _number(String value) {
  final RegExpMatch? match = RegExp(r'-?\d+(?:\.\d+)?').firstMatch(value);
  return match == null ? null : double.tryParse(match.group(0)!);
}

String _text(Object? value) => value == null ? '' : '$value'.trim();

int _int(Object? value) {
  if (value is int) {
    return value;
  }
  if (value is num) {
    return value.toInt();
  }
  return int.tryParse('${value ?? ''}'.trim()) ?? 0;
}

Map<String, Object?> _schema([
  Map<String, Object?> properties = const <String, Object?>{},
  List<String> required = const <String>[],
]) {
  return <String, Object?>{'type': 'object', 'properties': properties, 'required': required};
}

Map<String, Object?> _string(String description) => <String, Object?>{'type': 'string', 'description': description};

Map<String, Object?> _integer(String description) => <String, Object?>{'type': 'integer', 'description': description};

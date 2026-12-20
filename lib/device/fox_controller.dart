import 'dart:async';

import 'package:flutter/foundation.dart';

import '../protocol/messages.dart';
import '../transport/transport.dart';
import 'fox_client.dart';

enum LinkState { disconnected, connecting, connected }

/// App state: the link, what the device reported, and the view the firmware
/// GUI service currently wants on screen.
class FoxController extends ChangeNotifier {
  LinkState link = LinkState.disconnected;
  String linkLabel = '';
  String? error;
  DeviceInfo? info;
  List<AppEntry> apps = const <AppEntry>[];

  /// The app the loader is running, or null when the device is idle.
  String? runningApp;

  /// The view to render, or null when no app is showing one.
  RemoteView? view;

  /// Called for `notify` events (the firmware notification service). The UI
  /// maps these to haptics.
  void Function(String sequence)? onNotify;

  FoxClient? _client;
  StreamSubscription<Map<String, dynamic>>? _eventSub;

  String appName(String id) {
    for (final AppEntry app in apps) {
      if (app.id == id) {
        return app.name;
      }
    }
    return id;
  }

  /// Opens a link with [open] and runs the handshake.
  Future<void> connect(Future<FoxTransport> Function() open) async {
    if (link != LinkState.disconnected) {
      return;
    }
    link = LinkState.connecting;
    error = null;
    notifyListeners();

    FoxClient? client;
    try {
      final FoxTransport transport = await open();
      client = FoxClient(transport);
      final FoxClient opened = client;
      _client = opened;
      linkLabel = transport.label;
      _eventSub = opened.events.listen(_onEvent);
      unawaited(transport.closed.then((_) => _onLinkClosed(opened)));

      info = DeviceInfo.fromJson(await opened.request('sys.info'));
      apps = _parseApps(await opened.request('app.list'));
      link = LinkState.connected;
      notifyListeners();
      // Ask for whatever is on screen now: an app may already be running.
      await opened.request('gui.sync');
    } catch (e) {
      await _teardown(client);
      error = _describe(e);
      notifyListeners();
    }
  }

  Future<void> disconnect() async {
    await _teardown(_client);
    notifyListeners();
  }

  Future<void> startApp(String id) async {
    await _run('app.start', <String, Object?>{'app': id});
  }

  /// Asks the loader to close the running app.
  Future<void> exitApp() async {
    await _run('app.exit');
  }

  /// Sends input for the view on screen: `select`, `back`, `button`, `text`
  /// or `change` (docs/PROTOCOL.md lists the fields each one takes).
  Future<void> guiEvent(String type, [Map<String, Object?> fields = const <String, Object?>{}]) async {
    final RemoteView? current = view;
    if (current == null) {
      return;
    }
    final Map<String, Object?> args = <String, Object?>{'vid': current.vid, 't': type};
    args.addAll(fields);
    await _run('gui.event', args);
  }

  void clearError() {
    if (error != null) {
      error = null;
      notifyListeners();
    }
  }

  /// Sends [command] and returns the device's answer.
  ///
  /// Unlike [startApp], [guiEvent] and the other actions, a failure is thrown
  /// as a [FoxRequestError] rather than shown in [error]: the Wingman tools
  /// (lib/wingman/) report failures to the model themselves.
  Future<Map<String, dynamic>> request(
    String command, [
    Map<String, Object?> args = const <String, Object?>{},
  ]) async {
    final FoxClient? client = _client;
    if (client == null || link != LinkState.connected) {
      throw FoxRequestError(command, 'not linked');
    }
    return client.request(command, args);
  }

  Future<void> _run(String command, [Map<String, Object?> args = const <String, Object?>{}]) async {
    final FoxClient? client = _client;
    if (client == null) {
      return;
    }
    try {
      await client.request(command, args);
    } catch (e) {
      if (identical(client, _client)) {
        error = _describe(e);
        notifyListeners();
      }
    }
  }

  void _onEvent(Map<String, dynamic> event) {
    final Object? name = event['evt'];
    if (name == 'gui.view') {
      view = RemoteView.fromEvent(event);
      final Object? app = event['app'];
      if (view != null && app is String && app.isNotEmpty) {
        runningApp = app;
      }
    } else if (name == 'app.state') {
      final Object? app = event['app'];
      if (event['running'] == true && app is String) {
        runningApp = app;
      } else {
        runningApp = null;
        view = null;
      }
    } else if (name == 'power') {
      final DeviceInfo? current = info;
      if (current != null) {
        info = current.withBattery(BatteryInfo.fromJson(event));
      }
    } else if (name == 'notify') {
      final Object? sequence = event['seq'];
      final void Function(String sequence)? handler = onNotify;
      if (sequence is String && handler != null) {
        handler(sequence);
      }
      return;
    } else {
      return;
    }
    notifyListeners();
  }

  void _onLinkClosed(FoxClient client) {
    if (!identical(client, _client)) {
      return;
    }
    final bool wasConnected = link == LinkState.connected;
    _teardown(client).then((_) {
      if (wasConnected) {
        error = 'Link lost.';
      }
      notifyListeners();
    });
  }

  Future<void> _teardown(FoxClient? client) async {
    await _eventSub?.cancel();
    _eventSub = null;
    if (identical(client, _client)) {
      _client = null;
    }
    link = LinkState.disconnected;
    linkLabel = '';
    info = null;
    apps = const <AppEntry>[];
    runningApp = null;
    view = null;
    if (client != null) {
      try {
        await client.close();
      } catch (_) {
        // The link is already gone; nothing left to release.
      }
    }
  }

  static List<AppEntry> _parseApps(Map<String, dynamic> reply) {
    final List<AppEntry> out = <AppEntry>[];
    final Object? raw = reply['apps'];
    if (raw is List) {
      for (final Object? item in raw) {
        if (item is Map<String, dynamic>) {
          out.add(AppEntry.fromJson(item));
        }
      }
    }
    out.sort((AppEntry a, AppEntry b) => a.order.compareTo(b.order));
    return out;
  }

  static String _describe(Object e) {
    if (e is FoxRequestError) {
      return e.toString();
    }
    if (e is StateError) {
      return e.message;
    }
    if (e is TimeoutException) {
      return 'Timed out.';
    }
    return e.toString();
  }

  @override
  void dispose() {
    _teardown(_client);
    super.dispose();
  }
}

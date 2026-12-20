import 'dart:async';

import 'package:fox_one/device/fox_controller.dart';
import 'package:fox_one/transport/demo_transport.dart';
import 'package:fox_one/transport/transport.dart';
import 'package:fox_one/wingman/wingman_engine.dart';
import 'package:fox_one/wingman/wingman_models.dart';

/// Lets queued microtasks and zero-delay timers run.
Future<void> settle() async {
  for (int i = 0; i < 5; i++) {
    await Future<void>.delayed(Duration.zero);
  }
}

/// A controller linked to the demo device.
Future<FoxController> linkedController() async {
  final FoxController controller = FoxController();
  await controller.connect(() async {
    final FoxTransport transport = DemoTransport();
    return transport;
  });
  await settle();
  return controller;
}

/// Waits (in real time) until [condition] holds.
Future<void> until(bool Function() condition, {Duration timeout = const Duration(seconds: 3)}) async {
  final Stopwatch watch = Stopwatch()..start();
  while (!condition()) {
    if (watch.elapsed > timeout) {
      throw TimeoutException('condition not reached', timeout);
    }
    await Future<void>.delayed(const Duration(milliseconds: 5));
  }
}

/// A model that plays a script: each turn is what one call to [respond]
/// yields. Past the end of the script it says "Done."
class ScriptedSession implements WingmanSession {
  ScriptedSession(this.turns);

  final List<List<WingmanOutput>> turns;
  final List<String> orders = <String>[];
  final List<(String, Map<String, Object?>)> results = <(String, Map<String, Object?>)>[];
  bool closed = false;
  bool stopped = false;
  int _turn = 0;

  @override
  Future<void> addOrder(String text) async => orders.add(text);

  @override
  Future<void> addToolResult(String tool, Map<String, Object?> result, {String? callId}) async {
    results.add((tool, result));
    callIds.add(callId);
  }

  /// The call id each result named, in order.
  final List<String?> callIds = <String?>[];

  @override
  Stream<WingmanOutput> respond() async* {
    if (_turn >= turns.length) {
      yield const WingmanText('Done.');
      return;
    }
    for (final WingmanOutput output in turns[_turn++]) {
      yield output;
    }
  }

  @override
  Future<void> stop() async => stopped = true;

  @override
  Future<void> close() async => closed = true;
}

/// An engine with no model behind it: downloads finish at once (or when
/// [downloadGate] completes) and sessions play [script].
class FakeEngine implements WingmanEngine {
  FakeEngine({Set<String>? installed}) : installed = installed ?? <String>{};

  final Set<String> installed;
  List<List<WingmanOutput>> script = <List<WingmanOutput>>[];
  ScriptedSession? session;
  String? instructions;
  List<WingmanToolSpec> tools = <WingmanToolSpec>[];
  Completer<void>? downloadGate;
  bool _cancelled = false;
  int sessionsOpened = 0;

  @override
  Future<Set<String>> installedModels() async => <String>{...installed};

  @override
  Future<void> download(WingmanModel model, {required void Function(int percent) onProgress}) async {
    _cancelled = false;
    onProgress(50);
    final Completer<void>? gate = downloadGate;
    if (gate != null) {
      await gate.future;
    }
    if (_cancelled) {
      throw const DownloadCancelled();
    }
    onProgress(100);
    installed.add(model.id);
  }

  @override
  void cancelDownload() {
    _cancelled = true;
    final Completer<void>? gate = downloadGate;
    if (gate != null && !gate.isCompleted) {
      gate.complete();
    }
  }

  @override
  Future<void> delete(WingmanModel model) async => installed.remove(model.id);

  @override
  Future<WingmanSession> openSession(
    WingmanModel model, {
    required String instructions,
    required List<WingmanToolSpec> tools,
  }) async {
    sessionsOpened += 1;
    this.instructions = instructions;
    this.tools = tools;
    return session = ScriptedSession(script);
  }

  @override
  Future<void> unload() async {}
}

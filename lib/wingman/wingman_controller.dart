import 'dart:async';

import 'package:flutter/foundation.dart';

import '../device/fox_controller.dart';
import 'fox_toolbox.dart';
import 'inline_calls.dart';
import 'wingman_engine.dart';
import 'wingman_models.dart';
import 'wingman_store.dart';

/// Whether Wingman asks before actions that can make Fox One do something.
enum WingmanRules {
  /// Asks before it selects, presses, sets or types.
  tight,

  /// Acts without asking.
  free,
}

enum WingmanEngineState { idle, warming, ready, fault }

enum WingmanEntryKind { order, reply, action, notice }

enum WingmanActionStatus { awaiting, running, done, failed, denied }

/// One line of the conversation as the operator sees it.
class WingmanEntry {
  WingmanEntry._(this.kind, this.text, {this.status, this.alert = false});

  factory WingmanEntry.order(String text) => WingmanEntry._(WingmanEntryKind.order, text);

  factory WingmanEntry.reply(String text) => WingmanEntry._(WingmanEntryKind.reply, text);

  factory WingmanEntry.action(String label) =>
      WingmanEntry._(WingmanEntryKind.action, label, status: WingmanActionStatus.running);

  factory WingmanEntry.notice(String text, {bool alert = false}) =>
      WingmanEntry._(WingmanEntryKind.notice, text, alert: alert);

  final WingmanEntryKind kind;

  /// The order, the reply, the action's label or the notice.
  String text;

  /// Actions only.
  WingmanActionStatus? status;

  /// Actions only: what the tool returned, in a few lines.
  String? output;

  /// Notices only: shown as a problem.
  final bool alert;
}

/// Wingman's state: which model is on the phone and chosen, the rules of
/// engagement, and the conversation, including the loop that lets the model
/// call tools until it has an answer.
///
/// It lives as long as the app, so a task keeps running while the operator
/// watches Fox One's screen instead of the chat.
class WingmanController extends ChangeNotifier {
  WingmanController({required this.engine, required this.store, this.catalog = kWingmanModels});

  final WingmanEngine engine;
  final WingmanStore store;
  final List<WingmanModel> catalog;

  /// Tool calls one order may make before Wingman stops and reports.
  static const int maxSteps = 12;

  static const String _modelKey = 'wingman.model';
  static const String _rulesKey = 'wingman.rules';

  // ---- models

  Set<String> installed = <String>{};
  String? selectedId;
  WingmanRules rules = WingmanRules.tight;

  /// The model being downloaded, if any, and how far it is.
  String? downloadingId;
  int downloadPercent = 0;

  /// The last download or model problem, for the setup screen.
  String? modelError;

  /// A model is chosen and on the phone: Wingman can be used.
  bool get armed => selectedId != null && installed.contains(selectedId);

  WingmanModel? get selectedModel => modelById(selectedId);

  WingmanModel? modelById(String? id) {
    for (final WingmanModel model in catalog) {
      if (model.id == id) {
        return model;
      }
    }
    return null;
  }

  // ---- conversation

  final List<WingmanEntry> entries = <WingmanEntry>[];
  WingmanEngineState engineState = WingmanEngineState.idle;
  String? engineError;

  /// An order is being carried out.
  bool busy = false;

  /// The action waiting for the operator's answer, under weapons tight.
  WingmanEntry? awaiting;

  /// What Wingman is doing right now, in a few words.
  String activity = '';

  /// A reply arrived while the chat was not on screen.
  bool unread = false;

  bool _chatOpen = false;
  FoxToolbox? _toolbox;
  WingmanSession? _session;
  Future<WingmanSession>? _opening;
  Completer<bool>? _authorization;
  bool _aborted = false;
  bool _disposed = false;

  /// Connects Wingman to Fox One. [onShowDevice] brings Fox One's screen to
  /// the front (the show_device_screen tool).
  void attach(FoxController fox, {required VoidCallback onShowDevice}) {
    _toolbox = FoxToolbox(fox, showDeviceScreen: onShowDevice);
  }

  FoxToolbox? get toolbox => _toolbox;

  /// Reads the settings and looks for downloaded models.
  Future<void> load() async {
    selectedId = await store.read(_modelKey);
    rules = await store.read(_rulesKey) == WingmanRules.free.name ? WingmanRules.free : WingmanRules.tight;
    await refreshInstalled();
  }

  Future<void> refreshInstalled() async {
    try {
      installed = await engine.installedModels();
    } catch (e) {
      installed = <String>{};
      modelError = 'The model runtime did not start on this phone. ${_describe(e)}';
    }
    // Something was downloaded but never chosen (or the chosen one is gone):
    // take the first one on the phone.
    if (!armed) {
      for (final WingmanModel model in catalog) {
        if (installed.contains(model.id)) {
          selectedId = model.id;
          await store.write(_modelKey, model.id);
          break;
        }
      }
    }
    _notify();
  }

  Future<void> download(WingmanModel model) async {
    if (downloadingId != null) {
      return;
    }
    downloadingId = model.id;
    downloadPercent = 0;
    modelError = null;
    _notify();
    try {
      await engine.download(model, onProgress: (int percent) {
        if (percent != downloadPercent) {
          downloadPercent = percent.clamp(0, 100);
          _notify();
        }
      });
      installed = <String>{...installed, model.id};
      if (!armed) {
        await select(model);
      }
    } on DownloadCancelled {
      // The operator stopped it; nothing to report.
    } catch (e) {
      modelError = 'The download stopped. ${_describe(e)}';
    } finally {
      downloadingId = null;
      _notify();
    }
  }

  void cancelDownload() {
    if (downloadingId != null) {
      engine.cancelDownload();
    }
  }

  Future<void> select(WingmanModel model) async {
    if (!installed.contains(model.id) || selectedId == model.id) {
      return;
    }
    await _closeSession();
    await engine.unload();
    selectedId = model.id;
    engineState = WingmanEngineState.idle;
    await store.write(_modelKey, model.id);
    if (entries.isNotEmpty) {
      entries.add(WingmanEntry.notice('Switched to ${model.name}. It starts with no memory of the orders above.'));
    }
    _notify();
  }

  Future<void> delete(WingmanModel model) async {
    if (busy && selectedId == model.id) {
      await abort();
    }
    if (selectedId == model.id) {
      await _closeSession();
      engineState = WingmanEngineState.idle;
    }
    try {
      await engine.delete(model);
    } catch (e) {
      modelError = 'Could not delete ${model.name}. ${_describe(e)}';
    }
    installed = <String>{...installed}..remove(model.id);
    if (selectedId == model.id) {
      selectedId = null;
      await store.write(_modelKey, null);
      await refreshInstalled();
    }
    _notify();
  }

  Future<void> setRules(WingmanRules value) async {
    rules = value;
    await store.write(_rulesKey, value.name);
    _notify();
  }

  void clearModelError() {
    modelError = null;
    _notify();
  }

  // ---- the chat screen tells Wingman when it is visible

  void chatOpened() {
    _chatOpen = true;
    if (unread) {
      unread = false;
      _notify();
    }
    warmUp();
  }

  void chatClosed() {
    _chatOpen = false;
  }

  /// Loads the model ahead of the first order, so the operator does not wait
  /// for it after typing.
  void warmUp() {
    if (armed && _toolbox != null && _session == null) {
      _ensureSession().then((_) {}, onError: (Object _) {});
    }
  }

  Future<WingmanSession> _ensureSession() {
    final WingmanSession? open = _session;
    if (open != null) {
      return Future<WingmanSession>.value(open);
    }
    return _opening ??= _openSession().whenComplete(() => _opening = null);
  }

  Future<WingmanSession> _openSession() async {
    final WingmanModel? model = selectedModel;
    final FoxToolbox? toolbox = _toolbox;
    if (model == null || !armed || toolbox == null) {
      throw StateError('Choose a model in Wingman setup first.');
    }
    engineState = WingmanEngineState.warming;
    engineError = null;
    _notify();
    try {
      final WingmanSession session = await engine.openSession(
        model,
        instructions: toolbox.instructions(),
        tools: toolbox.specs,
      );
      // The model changed or the link dropped while it loaded.
      if (selectedId != model.id || _disposed) {
        await session.close();
        throw StateError('The model changed while it was loading.');
      }
      _session = session;
      engineState = WingmanEngineState.ready;
      return session;
    } catch (e) {
      engineState = WingmanEngineState.fault;
      engineError = 'The model did not load. ${_describe(e)}';
      rethrow;
    } finally {
      _notify();
    }
  }

  Future<void> _closeSession() async {
    final WingmanSession? session = _session;
    _session = null;
    if (session != null) {
      await session.close();
    }
  }

  /// Carries out one order: the model answers, calling tools as it goes,
  /// until it replies in words or runs out of steps.
  Future<void> send(String order) async {
    final String text = order.trim();
    final FoxToolbox? toolbox = _toolbox;
    if (text.isEmpty || busy || !armed || toolbox == null) {
      return;
    }
    busy = true;
    _aborted = false;
    unread = false;
    activity = 'Thinking';
    entries.add(WingmanEntry.order(text));
    _notify();

    int steps = 0;
    try {
      final WingmanSession session = await _ensureSession();
      await session.addOrder('${toolbox.situation()}\n$text');
      while (!_aborted) {
        final WingmanEntry reply = WingmanEntry.reply('');
        entries.add(reply);
        final List<WingmanCall> calls = <WingmanCall>[];
        final StringBuffer said = StringBuffer();
        await for (final WingmanOutput output in session.respond()) {
          if (_aborted) {
            break;
          }
          if (output is WingmanText) {
            said.write(output.text);
            if (calls.isEmpty) {
              reply.text = stripCallSyntax(said.toString());
              _notify();
            }
          } else if (output is WingmanCall) {
            calls.add(output);
          }
        }
        if (calls.isEmpty && !_aborted) {
          calls.addAll(parseInlineCalls(said.toString(), toolbox.names));
        }
        if (calls.isEmpty || _aborted) {
          reply.text = stripCallSyntax(said.toString());
          if (reply.text.isEmpty) {
            entries.remove(reply);
          } else if (!_chatOpen) {
            unread = true;
          }
          break;
        }
        // Words in a turn that calls tools are the model thinking aloud.
        entries.remove(reply);
        if (steps + calls.length > maxSteps) {
          entries.add(WingmanEntry.notice('Stopped after $steps steps. Try a narrower order.', alert: true));
          if (!_chatOpen) {
            unread = true;
          }
          break;
        }
        for (final WingmanCall call in calls) {
          steps += 1;
          final Map<String, Object?> result = _aborted
              ? <String, Object?>{'error': 'The operator aborted the order.'}
              : await _runCall(toolbox, call);
          await session.addToolResult(call.name, result, callId: call.id);
        }
      }
    } catch (e) {
      if (!_aborted) {
        entries.add(WingmanEntry.notice(_describe(e), alert: true));
        if (!_chatOpen) {
          unread = true;
        }
      }
      // A session that failed mid-answer may be in any state. The next
      // order starts a fresh one.
      await _closeSession();
    } finally {
      if (_aborted) {
        entries.add(WingmanEntry.notice('Order aborted.'));
      }
      busy = false;
      awaiting = null;
      _authorization = null;
      activity = '';
      _notify();
    }
  }

  Future<Map<String, Object?>> _runCall(FoxToolbox toolbox, WingmanCall call) async {
    final WingmanTool? tool = toolbox.find(call.name);
    final WingmanEntry entry = WingmanEntry.action(tool?.label(call.args) ?? call.name);
    entries.add(entry);
    if (tool == null) {
      entry
        ..status = WingmanActionStatus.failed
        ..output = 'There is no such tool.';
      _notify();
      return <String, Object?>{'error': 'There is no tool called ${call.name}. Tools: ${toolbox.names.join(', ')}.'};
    }
    if (tool.engages && rules == WingmanRules.tight) {
      entry.status = WingmanActionStatus.awaiting;
      awaiting = entry;
      activity = 'Wants to ${_lower(entry.text)}';
      final Completer<bool> answer = Completer<bool>();
      _authorization = answer;
      _notify();
      final bool granted = await answer.future;
      awaiting = null;
      _authorization = null;
      if (!granted) {
        entry.status = WingmanActionStatus.denied;
        _notify();
        return <String, Object?>{
          'error': 'The operator denied this action. Do not try it again. Ask what to do instead.',
        };
      }
    }
    entry.status = WingmanActionStatus.running;
    activity = entry.text;
    _notify();
    final ToolOutcome outcome = await toolbox.run(tool, call.args);
    entry
      ..status = outcome.ok ? WingmanActionStatus.done : WingmanActionStatus.failed
      ..output = outcome.summary;
    activity = 'Thinking';
    _notify();
    return outcome.data;
  }

  /// The operator's answer to [awaiting].
  void authorize(bool granted) {
    final Completer<bool>? answer = _authorization;
    if (answer != null && !answer.isCompleted) {
      answer.complete(granted);
    }
  }

  /// Stops the order being carried out.
  Future<void> abort() async {
    if (!busy) {
      return;
    }
    _aborted = true;
    authorize(false);
    await _session?.stop();
  }

  /// Starts over: clears the conversation and the model's memory of it.
  Future<void> newSortie() async {
    if (busy) {
      return;
    }
    entries.clear();
    unread = false;
    await _closeSession();
    if (engineState != WingmanEngineState.fault) {
      engineState = WingmanEngineState.idle;
    }
    _notify();
    if (_chatOpen) {
      warmUp();
    }
  }

  /// The link to Fox One dropped. What Wingman knew about the device is out of
  /// date, so the model starts fresh next time.
  Future<void> linkLost() async {
    final bool hadSession = _session != null || busy;
    await abort();
    await _closeSession();
    if (engineState == WingmanEngineState.ready) {
      engineState = WingmanEngineState.idle;
    }
    if (hadSession && entries.isNotEmpty) {
      entries.add(WingmanEntry.notice('Link lost. Wingman starts the next order fresh.'));
    }
    _notify();
  }

  void _notify() {
    if (!_disposed) {
      notifyListeners();
    }
  }

  static String _lower(String text) => text.isEmpty ? text : text[0].toLowerCase() + text.substring(1);

  static String _describe(Object e) {
    if (e is StateError) {
      return e.message;
    }
    final String text = '$e';
    return text.startsWith('Exception: ') ? text.substring(11) : text;
  }

  @override
  void dispose() {
    _disposed = true;
    _aborted = true;
    authorize(false);
    _closeSession();
    engine.unload();
    super.dispose();
  }
}

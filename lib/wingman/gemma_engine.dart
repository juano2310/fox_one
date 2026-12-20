import 'package:flutter_edge_ai/flutter_edge_ai.dart';
import 'package:flutter_edge_ai_litertlm/flutter_edge_ai_litertlm.dart';

import 'wingman_engine.dart';
import 'wingman_models.dart';

/// Runs Wingman's model on the phone with flutter_edge_ai (flutter_gemma's
/// new name) and its LiteRT-LM engine. The only file that imports the plugin.
class GemmaEngine implements WingmanEngine {
  /// Context window in tokens. The tool declarations take about a thousand.
  static const int _maxTokens = 4096;

  Future<void>? _init;
  InferenceModel? _model;
  String? _loadedId;
  CancelToken? _cancel;

  // Started on first use (the check for downloaded models just after launch)
  // rather than before runApp, so the first frame never waits for it, and a
  // runtime that cannot start on this phone only turns Wingman off.
  Future<void> _ready() async {
    final Future<void> pending = _init ??= _initialize();
    try {
      await pending;
    } catch (_) {
      _init = null;
      rethrow;
    }
  }

  static Future<void> _initialize() async {
    FlutterEdgeAi.logLevel = EdgeAiLogLevel.none;
    await FlutterEdgeAi.initialize(inferenceEngines: const <LiteRtLmEngine>[LiteRtLmEngine()]);
  }

  static InferenceInstallationBuilder _builder(WingmanModel model) {
    return FlutterEdgeAi.installModel(modelType: ModelType.gemma4, fileType: ModelFileType.litertlm)
        .fromNetwork(model.url);
  }

  @override
  Future<Set<String>> installedModels() async {
    await _ready();
    final Set<String> installed = <String>{};
    for (final WingmanModel model in kWingmanModels) {
      if (await FlutterEdgeAi.isModelInstalled(model.id)) {
        installed.add(model.id);
      }
    }
    return installed;
  }

  @override
  Future<void> download(WingmanModel model, {required void Function(int percent) onProgress}) async {
    await _ready();
    final CancelToken token = CancelToken();
    _cancel = token;
    try {
      await _builder(model).withProgress(onProgress).withCancelToken(token).install();
    } catch (e) {
      if (token.isCancelled || CancelToken.isCancel(e)) {
        throw const DownloadCancelled();
      }
      rethrow;
    } finally {
      if (identical(_cancel, token)) {
        _cancel = null;
      }
    }
  }

  @override
  void cancelDownload() {
    _cancel?.cancel('Cancelled by the operator');
  }

  @override
  Future<void> delete(WingmanModel model) async {
    await _ready();
    if (_loadedId == model.id) {
      await unload();
    }
    await FlutterEdgeAi.uninstallModel(model.id);
  }

  @override
  Future<WingmanSession> openSession(
    WingmanModel model, {
    required String instructions,
    required List<WingmanToolSpec> tools,
  }) async {
    await _ready();
    try {
      return await _open(model, instructions, tools, PreferredBackend.gpu);
    } catch (_) {
      // Some phones have no usable GPU delegate. The CPU is slower but works
      // everywhere.
      await unload();
      return _open(model, instructions, tools, PreferredBackend.cpu);
    }
  }

  Future<WingmanSession> _open(
    WingmanModel model,
    String instructions,
    List<WingmanToolSpec> tools,
    PreferredBackend backend,
  ) async {
    InferenceModel? loaded = _loadedId == model.id ? _model : null;
    if (loaded == null) {
      await unload();
      // Makes [model] the active one. It is on the phone already, so this
      // downloads nothing.
      await _builder(model).install();
      loaded = await FlutterEdgeAi.getActiveModel(maxTokens: _maxTokens, preferredBackend: backend);
      _model = loaded;
      _loadedId = model.id;
    }
    // A chat of its own, closed by the session (createChat, the shared one,
    // is deprecated).
    final InferenceChat chat = await loaded.openChat(
      systemInstruction: instructions,
      tools: <Tool>[
        for (final WingmanToolSpec tool in tools)
          Tool(name: tool.name, description: tool.description, parameters: tool.parameters),
      ],
      supportsFunctionCalls: true,
      modelType: ModelType.gemma4,
    );
    return _GemmaSession(chat);
  }

  @override
  Future<void> unload() async {
    final InferenceModel? model = _model;
    _model = null;
    _loadedId = null;
    if (model != null) {
      try {
        await model.close();
      } catch (_) {
        // Already released.
      }
    }
  }
}

class _GemmaSession implements WingmanSession {
  _GemmaSession(this._chat);

  final InferenceChat _chat;

  @override
  Future<void> addOrder(String text) {
    return _chat.addQueryChunk(Message.text(text: text, isUser: true));
  }

  @override
  Future<void> addToolResult(String tool, Map<String, Object?> result, {String? callId}) {
    return _chat.addQueryChunk(Message.toolResponse(
      toolName: tool,
      response: Map<String, dynamic>.from(result),
      toolCallId: callId,
    ));
  }

  @override
  Stream<WingmanOutput> respond() async* {
    await for (final ModelResponse response in _chat.generateChatResponseAsync()) {
      if (response is TextResponse) {
        yield WingmanText(response.token);
      } else if (response is FunctionCallResponse) {
        yield WingmanCall(response.name, response.args, id: response.id);
      } else if (response is ParallelFunctionCallResponse) {
        for (final FunctionCallResponse call in response.calls) {
          yield WingmanCall(call.name, call.args, id: call.id);
        }
      }
      // ThinkingResponse: thinking mode is off, and it is not for the operator anyway.
    }
  }

  @override
  Future<void> stop() async {
    try {
      await _chat.stopGeneration();
    } catch (_) {
      // Nothing was running.
    }
  }

  @override
  Future<void> close() async {
    try {
      await _chat.close();
    } catch (_) {
      // Already closed.
    }
  }
}

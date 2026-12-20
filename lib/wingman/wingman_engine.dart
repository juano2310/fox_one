import 'wingman_models.dart';

/// A tool as the model sees it: a name, what it does, and a JSON schema for
/// its arguments.
class WingmanToolSpec {
  const WingmanToolSpec({required this.name, required this.description, required this.parameters});

  final String name;
  final String description;
  final Map<String, Object?> parameters;
}

/// One piece of a model's answer.
sealed class WingmanOutput {
  const WingmanOutput();
}

/// Text for the operator, a few characters at a time.
class WingmanText extends WingmanOutput {
  const WingmanText(this.text);

  final String text;
}

/// The model wants a tool run.
class WingmanCall extends WingmanOutput {
  const WingmanCall(this.name, this.args, {this.id});

  final String name;
  final Map<String, dynamic> args;

  /// The engine's id for this call, if it gives one; the result names it.
  final String? id;
}

/// Thrown by [WingmanEngine.download] when [WingmanEngine.cancelDownload]
/// stopped it.
class DownloadCancelled implements Exception {
  const DownloadCancelled();

  @override
  String toString() => 'Download cancelled.';
}

/// One conversation with a loaded model. It keeps its own history.
abstract class WingmanSession {
  /// Adds an order from the operator to the history.
  Future<void> addOrder(String text);

  /// Adds the result of a tool the model called. [callId] is the call's
  /// [WingmanCall.id].
  Future<void> addToolResult(String tool, Map<String, Object?> result, {String? callId});

  /// Generates the model's next turn: text, tool calls, or both.
  Stream<WingmanOutput> respond();

  /// Stops [respond] early.
  Future<void> stop();

  Future<void> close();
}

/// Downloads, stores and runs models on the phone.
///
/// [GemmaEngine] is the real one; tests use a scripted fake. Nothing outside
/// gemma_engine.dart imports flutter_edge_ai.
abstract class WingmanEngine {
  /// Ids of the [kWingmanModels] entries that are on the phone.
  Future<Set<String>> installedModels();

  /// Downloads [model]. [onProgress] gets 0 to 100. Throws
  /// [DownloadCancelled] if [cancelDownload] is called first.
  Future<void> download(WingmanModel model, {required void Function(int percent) onProgress});

  void cancelDownload();

  Future<void> delete(WingmanModel model);

  /// Loads [model] if it is not loaded yet and starts a conversation.
  Future<WingmanSession> openSession(
    WingmanModel model, {
    required String instructions,
    required List<WingmanToolSpec> tools,
  });

  /// Frees the loaded model's memory.
  Future<void> unload();
}

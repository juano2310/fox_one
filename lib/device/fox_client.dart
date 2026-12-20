import 'dart:async';

import '../protocol/frame_codec.dart';
import '../transport/transport.dart';

/// A request the device rejected, or that never got an answer.
class FoxRequestError implements Exception {
  FoxRequestError(this.command, this.reason);

  final String command;
  final String reason;

  @override
  String toString() => '$command: $reason';
}

/// Request/response and event plumbing on top of a [FoxTransport].
///
/// Requests are `{"id": n, "cmd": "...", ...}` and are answered with
/// `{"id": n, "ok": true|false, ...}`. Anything the device sends without an
/// `id` is an event and is published on [events].
class FoxClient {
  FoxClient(this.transport) {
    _subscription = transport.incoming.listen(_onBytes, onError: (Object _) {});
  }

  final FoxTransport transport;
  final FrameDecoder _decoder = FrameDecoder();
  final Map<int, Completer<Map<String, dynamic>>> _pending = <int, Completer<Map<String, dynamic>>>{};
  final StreamController<Map<String, dynamic>> _events = StreamController<Map<String, dynamic>>.broadcast();
  StreamSubscription<List<int>>? _subscription;
  int _nextId = 1;
  bool _closed = false;

  Stream<Map<String, dynamic>> get events => _events.stream;

  Future<Map<String, dynamic>> request(
    String command, [
    Map<String, Object?> args = const <String, Object?>{},
    Duration timeout = const Duration(seconds: 5),
  ]) async {
    if (_closed) {
      throw FoxRequestError(command, 'link closed');
    }
    final int id = _nextId++;
    final Completer<Map<String, dynamic>> completer = Completer<Map<String, dynamic>>();
    _pending[id] = completer;
    try {
      final Map<String, Object?> message = <String, Object?>{'id': id, 'cmd': command};
      message.addAll(args);
      await transport.send(encodeFrame(message));
      final Map<String, dynamic> reply = await completer.future.timeout(timeout);
      if (reply['ok'] != true) {
        final Object? reason = reply['err'];
        throw FoxRequestError(command, reason is String ? reason : 'failed');
      }
      return reply;
    } on TimeoutException {
      throw FoxRequestError(command, 'no answer');
    } finally {
      _pending.remove(id);
    }
  }

  void _onBytes(List<int> bytes) {
    for (final Map<String, dynamic> message in _decoder.add(bytes)) {
      final Object? id = message['id'];
      if (id is int) {
        final Completer<Map<String, dynamic>>? completer = _pending[id];
        if (completer != null && !completer.isCompleted) {
          completer.complete(message);
        }
      } else if (message['evt'] is String && !_events.isClosed) {
        _events.add(message);
      }
    }
  }

  Future<void> close() async {
    if (_closed) {
      return;
    }
    _closed = true;
    await _subscription?.cancel();
    // Answer whatever is still waiting, so no caller hangs until its timeout.
    for (final Completer<Map<String, dynamic>> completer in _pending.values) {
      if (!completer.isCompleted) {
        completer.complete(<String, dynamic>{'ok': false, 'err': 'link closed'});
      }
    }
    await _events.close();
    await transport.close();
  }
}

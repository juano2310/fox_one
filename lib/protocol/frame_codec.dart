import 'dart:convert';
import 'dart:typed_data';

/// Wire framing shared with the firmware (see docs/PROTOCOL.md):
///
///     0xF1 | length lo | length hi | payload
///
/// The payload is one UTF-8 JSON object. Frames are split across BLE packets
/// as needed, so the decoder works on an arbitrary byte stream.
const int kFrameMagic = 0xF1;
const int kFrameHeaderSize = 3;
const int kFrameMaxPayload = 16384;

/// Encodes one message as a single frame.
Uint8List encodeFrame(Map<String, Object?> message) {
  final List<int> payload = utf8.encode(jsonEncode(message));
  if (payload.length > kFrameMaxPayload) {
    throw ArgumentError('frame payload too large: ${payload.length} bytes');
  }
  final Uint8List out = Uint8List(kFrameHeaderSize + payload.length);
  out[0] = kFrameMagic;
  out[1] = payload.length & 0xFF;
  out[2] = (payload.length >> 8) & 0xFF;
  out.setRange(kFrameHeaderSize, out.length, payload);
  return out;
}

/// Incremental frame decoder. Feed it whatever the transport delivers and it
/// returns the complete messages found so far.
///
/// A frame whose end does not arrive within [staleAfter] of its last bytes is
/// dropped when the next bytes come in: the device stopped sending it (a link
/// hiccup, a send that failed half way), and its declared length would
/// otherwise swallow the next message.
class FrameDecoder {
  FrameDecoder({this.staleAfter = const Duration(seconds: 3), DateTime Function()? clock})
      : _clock = clock ?? DateTime.now;

  /// The firmware retries a stalled notification for up to 2 s, so a pause
  /// longer than that inside a frame means the rest is lost.
  final Duration staleAfter;
  final DateTime Function() _clock;
  final List<int> _buffer = <int>[];
  DateTime? _lastBytes;

  /// Incomplete frames dropped because the rest never came.
  int staleFrames = 0;

  /// Bytes skipped while looking for a frame start.
  int droppedBytes = 0;

  /// Frames that had a valid header but an invalid payload.
  int badFrames = 0;

  List<Map<String, dynamic>> add(List<int> chunk) {
    final DateTime now = _clock();
    final DateTime? last = _lastBytes;
    if (_buffer.isNotEmpty && last != null && now.difference(last) > staleAfter) {
      staleFrames += 1;
      _buffer.clear();
    }
    _lastBytes = now;
    _buffer.addAll(chunk);
    final List<Map<String, dynamic>> messages = <Map<String, dynamic>>[];

    while (true) {
      final int start = _buffer.indexOf(kFrameMagic);
      if (start < 0) {
        droppedBytes += _buffer.length;
        _buffer.clear();
        break;
      }
      if (start > 0) {
        droppedBytes += start;
        _buffer.removeRange(0, start);
      }
      if (_buffer.length < kFrameHeaderSize) {
        break;
      }
      final int length = _buffer[1] | (_buffer[2] << 8);
      if (length > kFrameMaxPayload) {
        // Not a real header: skip this byte and look for the next start.
        _buffer.removeAt(0);
        droppedBytes += 1;
        badFrames += 1;
        continue;
      }
      final int end = kFrameHeaderSize + length;
      if (_buffer.length < end) {
        break;
      }
      final List<int> payload = _buffer.sublist(kFrameHeaderSize, end);
      _buffer.removeRange(0, end);
      try {
        final Object? decoded = jsonDecode(utf8.decode(payload));
        if (decoded is Map<String, dynamic>) {
          messages.add(decoded);
        } else {
          badFrames += 1;
        }
      } on FormatException {
        badFrames += 1;
      }
    }
    return messages;
  }

  void reset() {
    _buffer.clear();
  }
}

import 'dart:convert';

import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/protocol/frame_codec.dart';

void main() {
  group('encodeFrame', () {
    test('writes magic, little-endian length and the JSON payload', () {
      // Same vector as firmware/lib/toolbox/test/test_toolbox.c.
      final List<int> frame = encodeFrame(<String, Object?>{'id': 1, 'cmd': 'sys.ping'});
      const String json = '{"id":1,"cmd":"sys.ping"}';
      expect(frame.sublist(0, 3), <int>[0xF1, 0x19, 0x00]);
      expect(utf8.decode(frame.sublist(3)), json);
      expect(frame.length, 3 + json.length);
    });

    test('rejects payloads over the limit', () {
      final String big = 'x' * (kFrameMaxPayload + 1);
      expect(() => encodeFrame(<String, Object?>{'v': big}), throwsArgumentError);
    });
  });

  group('FrameDecoder', () {
    test('decodes a frame delivered in one piece', () {
      final FrameDecoder decoder = FrameDecoder();
      final List<Map<String, dynamic>> out = decoder.add(encodeFrame(<String, Object?>{'id': 7, 'ok': true}));
      expect(out, hasLength(1));
      expect(out.first['id'], 7);
      expect(out.first['ok'], true);
    });

    test('reassembles a frame split into BLE-sized chunks', () {
      final FrameDecoder decoder = FrameDecoder();
      final List<int> frame = encodeFrame(<String, Object?>{
        'evt': 'gui.view',
        'app': 'subghz',
        'vid': 3,
        'view': <String, Object?>{
          'type': 'submenu',
          'header': 'Sub-GHz',
          'items': <Map<String, Object?>>[
            <String, Object?>{'l': 'Read', 'i': 0},
            <String, Object?>{'l': 'Saved', 'i': 1},
          ],
        },
      });
      final List<Map<String, dynamic>> out = <Map<String, dynamic>>[];
      for (int i = 0; i < frame.length; i += 20) {
        final int end = i + 20 < frame.length ? i + 20 : frame.length;
        out.addAll(decoder.add(frame.sublist(i, end)));
      }
      expect(out, hasLength(1));
      expect((out.first['view'] as Map<String, dynamic>)['type'], 'submenu');
    });

    test('decodes two frames that arrive back to back', () {
      final FrameDecoder decoder = FrameDecoder();
      final List<int> both = <int>[
        ...encodeFrame(<String, Object?>{'id': 1, 'ok': true}),
        ...encodeFrame(<String, Object?>{'id': 2, 'ok': false, 'err': 'busy'}),
      ];
      final List<Map<String, dynamic>> out = decoder.add(both);
      expect(out.map((Map<String, dynamic> m) => m['id']).toList(), <int>[1, 2]);
    });

    test('skips noise before a frame and counts it', () {
      final FrameDecoder decoder = FrameDecoder();
      final List<int> noisy = <int>[0x00, 0x41, 0x42, ...encodeFrame(<String, Object?>{'id': 9, 'ok': true})];
      final List<Map<String, dynamic>> out = decoder.add(noisy);
      expect(out, hasLength(1));
      expect(decoder.droppedBytes, 3);
    });

    test('drops a frame whose payload is not a JSON object', () {
      final FrameDecoder decoder = FrameDecoder();
      final List<int> payload = utf8.encode('[1,2,3]');
      final List<int> frame = <int>[kFrameMagic, payload.length, 0, ...payload];
      expect(decoder.add(frame), isEmpty);
      expect(decoder.badFrames, 1);
      // The decoder is still usable afterwards.
      expect(decoder.add(encodeFrame(<String, Object?>{'id': 1, 'ok': true})), hasLength(1));
    });

    test('drops a frame whose end never comes, and decodes the next one', () {
      DateTime now = DateTime(2026);
      final FrameDecoder decoder = FrameDecoder(clock: () => now);
      final List<int> cut = encodeFrame(<String, Object?>{'evt': 'gui.view', 'vid': 1, 'view': null});
      expect(decoder.add(cut.sublist(0, cut.length - 4)), isEmpty);
      now = now.add(const Duration(seconds: 4));
      final List<Map<String, dynamic>> out = decoder.add(encodeFrame(<String, Object?>{'id': 3, 'ok': true}));
      expect(out, hasLength(1));
      expect(out.first['id'], 3);
      expect(decoder.staleFrames, 1);
    });

    test('a frame that arrives slowly but steadily is kept', () {
      DateTime now = DateTime(2026);
      final FrameDecoder decoder = FrameDecoder(clock: () => now);
      final List<int> frame = encodeFrame(<String, Object?>{'id': 4, 'ok': true});
      final List<Map<String, dynamic>> out = <Map<String, dynamic>>[];
      for (int i = 0; i < frame.length; i += 5) {
        now = now.add(const Duration(seconds: 2));
        out.addAll(decoder.add(frame.sublist(i, i + 5 < frame.length ? i + 5 : frame.length)));
      }
      expect(out.single['id'], 4);
      expect(decoder.staleFrames, 0);
    });

    test('keeps non-ASCII text intact', () {
      final FrameDecoder decoder = FrameDecoder();
      final List<Map<String, dynamic>> out = decoder.add(encodeFrame(<String, Object?>{'v': 'Señal 433 MHz ✓'}));
      expect(out.first['v'], 'Señal 433 MHz ✓');
    });
  });
}

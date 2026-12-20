import 'dart:async';

import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/device/fox_client.dart';
import 'package:fox_one/device/fox_controller.dart';
import 'package:fox_one/protocol/frame_codec.dart';
import 'package:fox_one/transport/demo_transport.dart';
import 'package:fox_one/transport/transport.dart';

/// Lets queued microtasks and zero-delay timers run.
Future<void> settle() async {
  for (int i = 0; i < 5; i++) {
    await Future<void>.delayed(Duration.zero);
  }
}

Future<FoxController> linkedController() async {
  final FoxController controller = FoxController();
  await controller.connect(() async {
    final FoxTransport transport = DemoTransport();
    return transport;
  });
  await settle();
  return controller;
}

void main() {
  test('handshake fills in device info and the app list', () async {
    final FoxController controller = await linkedController();
    expect(controller.link, LinkState.connected);
    expect(controller.info?.firmware, '0.1.0');
    expect(controller.info?.battery?.percent, 87);
    expect(controller.apps.map((a) => a.id), contains('subghz'));
    expect(controller.view, isNull);
    await controller.disconnect();
  });

  test('starting an app shows its first view, and back closes it', () async {
    final FoxController controller = await linkedController();

    await controller.startApp('subghz');
    await settle();
    expect(controller.runningApp, 'subghz');
    expect(controller.view?.type, 'submenu');
    expect(controller.view?.items.first['l'], 'RSSI meter');

    await controller.guiEvent('back');
    await settle();
    expect(controller.view, isNull);
    expect(controller.runningApp, isNull);
    await controller.disconnect();
  });

  test('selecting a menu item opens the next view with a new view id', () async {
    final FoxController controller = await linkedController();
    await controller.startApp('subghz');
    await settle();
    final int firstVid = controller.view!.vid;

    await controller.guiEvent('select', <String, Object?>{'i': 1});
    await settle();
    expect(controller.view?.type, 'text_box');
    expect(controller.view!.vid, isNot(firstVid));

    await controller.exitApp();
    await settle();
    expect(controller.view, isNull);
    await controller.disconnect();
  });

  test('a second app cannot start while one is running', () async {
    final FoxController controller = await linkedController();
    await controller.startApp('nfc');
    await settle();
    await controller.startApp('subghz');
    await settle();
    expect(controller.runningApp, 'nfc');
    expect(controller.error, contains('busy'));
    await controller.disconnect();
  });

  test('every input is numbered and acknowledged, also one that changes nothing', () async {
    final FoxController controller = await linkedController();
    await controller.startApp('subghz');
    await settle();
    await controller.guiEvent('select', <String, Object?>{'i': 0});
    await settle();
    final int vid = controller.view!.vid;
    final Map<String, dynamic> reply = await controller.request(
      'gui.event',
      <String, Object?>{'vid': vid, 't': 'select', 'i': 1},
    );
    expect(reply['seq'], isA<int>());
    await settle();
    expect(controller.inputDone, greaterThanOrEqualTo(reply['seq'] as int));
    expect(controller.view!.vid, vid);
    await controller.disconnect();
  });

  test('input for a screen that is gone is refused, and the operator is not told', () async {
    final FoxController controller = await linkedController();
    await controller.startApp('subghz');
    await settle();
    final int menu = controller.view!.vid;
    await controller.guiEvent('select', <String, Object?>{'i': 1});
    await settle();
    await expectLater(
      () => controller.request('gui.event', <String, Object?>{'vid': menu, 't': 'select', 'i': 0}),
      throwsA(isA<FoxRequestError>().having((FoxRequestError e) => e.reason, 'reason', 'stale view')),
    );
    await controller.exitApp();
    await settle();
    await expectLater(
      () => controller.request('gui.event', <String, Object?>{'vid': menu, 't': 'back'}),
      throwsA(isA<FoxRequestError>().having((FoxRequestError e) => e.reason, 'reason', 'no app')),
    );
    expect(controller.error, isNull);
    await controller.disconnect();
  });

  test('the link is fast while an app is open', () async {
    final DemoTransport demo = DemoTransport();
    final FoxController controller = FoxController();
    await controller.connect(() async => demo);
    await settle();
    expect(demo.fastLink, isFalse);
    await controller.startApp('nfc');
    await settle();
    expect(demo.fastLink, isTrue);
    await controller.exitApp();
    await settle();
    expect(demo.fastLink, isFalse);
    await controller.disconnect();
  });

  test('this protocol links quietly; a newer one links with a notice to update', () async {
    final FoxController current = await linkedController();
    expect(current.info?.api, 2);
    expect(current.error, isNull);
    await current.disconnect();

    final FoxController controller = FoxController();
    await controller.connect(() async => _NewerFirmware());
    expect(controller.link, LinkState.connected);
    expect(controller.error, contains('protocol 3'));
    await controller.disconnect();
  });

  test('unlinking stops the link screen from linking again by itself', () async {
    final FoxController controller = await linkedController();
    expect(controller.autoLink, isTrue);
    await controller.disconnect();
    expect(controller.autoLink, isFalse);
    await controller.connect(() async => DemoTransport());
    expect(controller.autoLink, isTrue);
    await controller.disconnect();
  });

  test('storage.list takes "/" and "/ext" for the card', () async {
    final FoxController controller = await linkedController();
    final Map<String, dynamic> root = await controller.request('storage.list', <String, Object?>{'path': '/'});
    final Map<String, dynamic> ext = await controller.request('storage.list', <String, Object?>{'path': '/ext'});
    expect(root['entries'], ext['entries']);
    expect(root['more'], isFalse);
    final Map<String, dynamic> sub = await controller.request('storage.list', <String, Object?>{'path': '/subghz'});
    expect((sub['entries'] as List<Object?>).length, 2);
    await controller.disconnect();
  });

  test('disconnect clears the session', () async {
    final FoxController controller = await linkedController();
    await controller.disconnect();
    expect(controller.link, LinkState.disconnected);
    expect(controller.apps, isEmpty);
    expect(controller.info, isNull);
  });
}

/// The demo device, reporting a protocol newer than the app knows.
class _NewerFirmware implements FoxTransport {
  final DemoTransport _demo = DemoTransport();
  final FrameDecoder _decoder = FrameDecoder();

  @override
  String get label => _demo.label;

  @override
  Stream<List<int>> get incoming => _demo.incoming.map((List<int> bytes) {
        final List<int> out = <int>[];
        for (final Map<String, dynamic> message in _decoder.add(bytes)) {
          if (message.containsKey('api')) {
            message['api'] = 3;
          }
          out.addAll(encodeFrame(message));
        }
        return out;
      });

  @override
  Future<void> get closed => _demo.closed;

  @override
  Future<void> send(List<int> bytes) => _demo.send(bytes);

  @override
  Future<void> setFastLink(bool fast) => _demo.setFastLink(fast);

  @override
  Future<void> close() => _demo.close();
}

import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/device/fox_controller.dart';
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

  test('disconnect clears the session', () async {
    final FoxController controller = await linkedController();
    await controller.disconnect();
    expect(controller.link, LinkState.disconnected);
    expect(controller.apps, isEmpty);
    expect(controller.info, isNull);
  });
}

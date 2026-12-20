import 'dart:async';

import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/device/fox_controller.dart';
import 'package:fox_one/wingman/wingman_controller.dart';
import 'package:fox_one/wingman/wingman_engine.dart';
import 'package:fox_one/wingman/wingman_models.dart';
import 'package:fox_one/wingman/wingman_store.dart';

import 'wingman_fakes.dart';

final WingmanModel e2b = kWingmanModels[0];
final WingmanModel e4b = kWingmanModels[1];

void main() {
  group('models', () {
    test('not armed until a model is downloaded; the download is chosen and remembered', () async {
      final MemoryWingmanStore store = MemoryWingmanStore();
      final WingmanController wingman = WingmanController(engine: FakeEngine(), store: store);
      await wingman.load();
      expect(wingman.armed, isFalse);

      final List<int> progress = <int>[];
      wingman.addListener(() => progress.add(wingman.downloadPercent));
      await wingman.download(e2b);
      expect(progress, containsAll(<int>[50, 100]));
      expect(wingman.armed, isTrue);
      expect(wingman.selectedModel, e2b);
      expect(store.values['wingman.model'], e2b.id);
      expect(wingman.downloadingId, isNull);
    });

    test('a model already on the phone is picked up at start', () async {
      final WingmanController wingman =
          WingmanController(engine: FakeEngine(installed: <String>{e4b.id}), store: MemoryWingmanStore());
      await wingman.load();
      expect(wingman.armed, isTrue);
      expect(wingman.selectedId, e4b.id);
    });

    test('a cancelled download leaves nothing behind', () async {
      final FakeEngine engine = FakeEngine()..downloadGate = Completer<void>();
      final WingmanController wingman = WingmanController(engine: engine, store: MemoryWingmanStore());
      await wingman.load();
      final Future<void> download = wingman.download(e2b);
      await settle();
      expect(wingman.downloadingId, e2b.id);
      wingman.cancelDownload();
      await download;
      expect(wingman.armed, isFalse);
      expect(wingman.downloadingId, isNull);
      expect(wingman.modelError, isNull);
    });

    test('selecting another downloaded model switches to it; deleting it falls back', () async {
      final MemoryWingmanStore store = MemoryWingmanStore();
      final WingmanController wingman =
          WingmanController(engine: FakeEngine(installed: <String>{e2b.id, e4b.id}), store: store);
      await wingman.load();
      expect(wingman.selectedId, e2b.id);
      await wingman.select(e4b);
      expect(wingman.selectedId, e4b.id);
      expect(store.values['wingman.model'], e4b.id);
      await wingman.delete(e4b);
      expect(wingman.installed, isNot(contains(e4b.id)));
      expect(wingman.selectedId, e2b.id);
      await wingman.delete(e2b);
      expect(wingman.armed, isFalse);
      expect(store.values.containsKey('wingman.model'), isFalse);
    });

    test('rules of engagement are remembered', () async {
      final MemoryWingmanStore store = MemoryWingmanStore();
      final WingmanController first = WingmanController(engine: FakeEngine(), store: store);
      await first.load();
      expect(first.rules, WingmanRules.tight);
      await first.setRules(WingmanRules.free);
      final WingmanController second = WingmanController(engine: FakeEngine(), store: store);
      await second.load();
      expect(second.rules, WingmanRules.free);
    });
  });

  group('orders', () {
    late FoxController fox;
    late FakeEngine engine;
    late WingmanController wingman;
    int shown = 0;

    setUp(() async {
      fox = await linkedController();
      engine = FakeEngine(installed: <String>{e2b.id});
      wingman = WingmanController(engine: engine, store: MemoryWingmanStore());
      shown = 0;
      wingman.attach(fox, onShowDevice: () => shown += 1);
      await wingman.load();
    });

    tearDown(() async {
      wingman.dispose();
      await fox.disconnect();
    });

    List<WingmanEntryKind> kinds() => wingman.entries.map((WingmanEntry e) => e.kind).toList();

    test('weapons free: the model works the device through tools, then answers', () async {
      await wingman.setRules(WingmanRules.free);
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[
          const WingmanText('Opening. '),
          const WingmanCall('open_app', <String, dynamic>{'app': 'subghz'}, id: 'call-1'),
        ],
        <WingmanOutput>[const WingmanCall('select', <String, dynamic>{'item': 'Radio status'})],
        <WingmanOutput>[const WingmanText('Both radios '), const WingmanText('report OK.')],
      ];
      await wingman.send('Check both radios');

      expect(fox.view?.header, 'Radio status');
      expect(kinds(), <WingmanEntryKind>[
        WingmanEntryKind.order,
        WingmanEntryKind.action,
        WingmanEntryKind.action,
        WingmanEntryKind.reply,
      ]);
      expect(wingman.entries[1].text, 'Open Sub-GHz');
      expect(wingman.entries[2].text, 'Select "Radio status"');
      expect(wingman.entries[2].status, WingmanActionStatus.done);
      expect(wingman.entries[2].output, contains('CC1101'));
      expect(wingman.entries.last.text, 'Both radios report OK.');
      expect(wingman.busy, isFalse);

      final ScriptedSession session = engine.session!;
      expect(session.orders.single, '[Fox One: no app open, battery 87%]\nCheck both radios');
      expect(session.results.map(((String, Map<String, Object?>) r) => r.$1), <String>['open_app', 'select']);
      // A result names the call it answers, when the engine gave the call an id.
      expect(session.callIds, <String?>['call-1', null]);
      expect(session.results.last.$2['screen'], 'text');
      expect(engine.instructions, contains('subghz (Sub-GHz)'));
      expect(engine.tools.map((WingmanToolSpec t) => t.name), contains('set_option'));
    });

    test('weapons tight: an engaging action waits, and a denial reaches the model', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanCall('open_app', <String, dynamic>{'app': 'nfc'})],
        <WingmanOutput>[const WingmanCall('select', <String, dynamic>{'item': 'Read card'})],
        <WingmanOutput>[const WingmanText('Understood. Standing by.')],
      ];
      final Future<void> order = wingman.send('Read a card');
      await until(() => wingman.awaiting != null);

      // Opening an app does not need leave; selecting does.
      expect(wingman.entries[1].status, WingmanActionStatus.done);
      expect(wingman.awaiting!.text, 'Select "Read card"');
      expect(wingman.activity, 'Wants to select "Read card"');
      expect(fox.view?.type, 'submenu');

      wingman.authorize(false);
      await order;
      expect(wingman.entries[2].status, WingmanActionStatus.denied);
      expect(engine.session!.results.last.$2['error'], contains('denied'));
      expect(fox.view?.type, 'submenu');
      expect(wingman.entries.last.text, 'Understood. Standing by.');
    });

    test('weapons tight: an authorized action runs', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanCall('open_app', <String, dynamic>{'app': 'subghz'})],
        <WingmanOutput>[const WingmanCall('select', <String, dynamic>{'item': 'RSSI meter'})],
        <WingmanOutput>[const WingmanText('On the RSSI meter.')],
      ];
      final Future<void> order = wingman.send('Open the RSSI meter');
      await until(() => wingman.awaiting != null);
      wingman.authorize(true);
      await order;
      expect(wingman.entries[2].status, WingmanActionStatus.done);
      expect(fox.view?.header, 'RSSI meter');
    });

    test('a tool call written as text still runs, and its syntax is not shown', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanText('<|tool_call>call:device_status{}<tool_call|>')],
        <WingmanOutput>[const WingmanText('Battery 87%.')],
      ];
      await wingman.send('Battery?');
      expect(kinds(), <WingmanEntryKind>[WingmanEntryKind.order, WingmanEntryKind.action, WingmanEntryKind.reply]);
      expect(wingman.entries[1].text, 'Device status');
      expect(wingman.entries.last.text, 'Battery 87%.');
    });

    test('an unknown tool is reported to the model, not run', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanCall('launch_missiles', <String, dynamic>{})],
        <WingmanOutput>[const WingmanText('I cannot do that.')],
      ];
      await wingman.send('Do something odd');
      expect(wingman.entries[1].status, WingmanActionStatus.failed);
      expect(engine.session!.results.single.$2['error'], contains('no tool called launch_missiles'));
    });

    test('an order stops after the step limit', () async {
      await wingman.setRules(WingmanRules.free);
      engine.script = <List<WingmanOutput>>[
        for (int i = 0; i <= WingmanController.maxSteps; i++)
          <WingmanOutput>[const WingmanCall('read_screen', <String, dynamic>{})],
      ];
      await wingman.send('Loop forever');
      expect(engine.session!.results, hasLength(WingmanController.maxSteps));
      expect(wingman.entries.last.kind, WingmanEntryKind.notice);
      expect(wingman.entries.last.text, contains('Stopped after'));
    });

    test('abort while waiting for authorization ends the order', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanCall('open_app', <String, dynamic>{'app': 'subghz'})],
        <WingmanOutput>[const WingmanCall('select', <String, dynamic>{'item': 'Read'})],
      ];
      final Future<void> order = wingman.send('Read');
      await until(() => wingman.awaiting != null);
      await wingman.abort();
      await order;
      expect(wingman.busy, isFalse);
      expect(wingman.awaiting, isNull);
      expect(wingman.entries.last.text, 'Order aborted.');
      expect(engine.session!.stopped, isTrue);
    });

    test('show_device_screen hands over to the device screen', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanCall('open_app', <String, dynamic>{'app': 'subghz'})],
        <WingmanOutput>[const WingmanCall('show_device_screen', <String, dynamic>{})],
        <WingmanOutput>[const WingmanText('Sub-GHz is up.')],
      ];
      await wingman.send('Open Sub-GHz');
      expect(shown, 1);
      // The chat is not on screen, so the reply waits as unread.
      expect(wingman.unread, isTrue);
    });

    test('the session is kept between orders and dropped by a new sortie', () async {
      engine.script = <List<WingmanOutput>>[
        <WingmanOutput>[const WingmanText('One.')],
        <WingmanOutput>[const WingmanText('Two.')],
      ];
      await wingman.send('First');
      await wingman.send('Second');
      expect(engine.sessionsOpened, 1);
      expect(engine.session!.orders, hasLength(2));
      final ScriptedSession old = engine.session!;
      await wingman.newSortie();
      expect(old.closed, isTrue);
      expect(wingman.entries, isEmpty);
      await wingman.send('Third');
      expect(engine.sessionsOpened, 2);
    });

    test('losing the link aborts and starts the model fresh', () async {
      await wingman.send('Hello');
      final ScriptedSession old = engine.session!;
      await wingman.linkLost();
      expect(old.closed, isTrue);
      expect(wingman.entries.last.text, contains('Link lost'));
    });
  });
}

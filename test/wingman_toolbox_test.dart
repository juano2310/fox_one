import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/device/fox_controller.dart';
import 'package:fox_one/wingman/fox_toolbox.dart';
import 'package:fox_one/wingman/inline_calls.dart';
import 'package:fox_one/wingman/wingman_engine.dart';

import 'wingman_fakes.dart';

void main() {
  late FoxController fox;
  late FoxToolbox box;
  int shown = 0;

  Future<ToolOutcome> call(String tool, [Map<String, dynamic> args = const <String, dynamic>{}]) {
    return box.run(box.find(tool)!, args);
  }

  setUp(() async {
    fox = await linkedController();
    shown = 0;
    box = FoxToolbox(fox, showDeviceScreen: () => shown += 1, stepTimeout: const Duration(seconds: 1));
  });

  tearDown(() => fox.disconnect());

  group('FoxToolbox on the demo device', () {
    test('open_app finds the app by name and returns its menu', () async {
      final ToolOutcome outcome = await call('open_app', <String, dynamic>{'app': 'sub ghz'});
      expect(outcome.ok, isTrue);
      expect(fox.runningApp, 'subghz');
      expect(outcome.data['screen'], 'menu');
      expect(outcome.data['items'], containsAll(<String>['RSSI meter', 'Radio status']));
      expect(outcome.summary, contains('RSSI meter · Radio status'));
    });

    test('open_app closes the app that is open first', () async {
      await call('open_app', <String, dynamic>{'app': 'nfc'});
      expect(fox.runningApp, 'nfc');
      final ToolOutcome outcome = await call('open_app', <String, dynamic>{'app': 'subghz'});
      expect(outcome.ok, isTrue);
      expect(fox.runningApp, 'subghz');
    });

    test('open_app names the apps when it cannot find one', () async {
      final ToolOutcome outcome = await call('open_app', <String, dynamic>{'app': 'toaster'});
      expect(outcome.ok, isFalse);
      expect(outcome.data['error'], contains('subghz'));
    });

    test('select picks a menu item by its label and returns the next screen', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      final ToolOutcome outcome = await call('select', <String, dynamic>{'item': 'radio status'});
      expect(outcome.ok, isTrue);
      expect(outcome.data['screen'], 'text');
      expect(outcome.data['text'], contains('CC1101'));
    });

    test('select lists the items when the one asked for is not there', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      final ToolOutcome outcome = await call('select', <String, dynamic>{'item': 'Transmit'});
      expect(outcome.ok, isFalse);
      expect(outcome.data['error'], contains('Radio status'));
      expect(fox.view?.type, 'submenu');
    });

    test('select with no app open says to open one', () async {
      final ToolOutcome outcome = await call('select', <String, dynamic>{'item': 'Read'});
      expect(outcome.ok, isFalse);
      expect(outcome.data['error'], contains('open_app'));
    });

    test('set_option goes straight to a value the row names', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      await call('select', <String, dynamic>{'item': 'RSSI meter'});
      final ToolOutcome outcome = await call('set_option', <String, dynamic>{'row': 'frequency', 'value': '868.35'});
      expect(outcome.ok, isTrue);
      expect(fox.view?.items.first['v'], '868.35 MHz');
      expect(outcome.data['note'], 'Frequency is now 868.35 MHz.');
    });

    test('set_option reports the choices and puts the row back when the value does not exist', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      await call('select', <String, dynamic>{'item': 'RSSI meter'});
      final ToolOutcome outcome = await call('set_option', <String, dynamic>{'row': 'Frequency', 'value': '2400 MHz'});
      expect(outcome.ok, isFalse);
      expect(outcome.data['error'], contains('915.00 MHz'));
      expect(fox.view?.items.first['v'], '433.92 MHz');
    });

    test('a settings screen lists the choices of each row that names them', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      final ToolOutcome outcome = await call('select', <String, dynamic>{'item': 'RSSI meter'});
      final List<Object?> rows = outcome.data['rows']! as List<Object?>;
      final Map<String, Object?> frequency = rows.first! as Map<String, Object?>;
      expect(frequency['choices'], <String>['315.00 MHz', '433.92 MHz', '868.35 MHz', '915.00 MHz']);
      expect((rows[1]! as Map<String, Object?>).containsKey('choices'), isFalse);
    });

    test('an input that leaves the screen as it was returns once Fox One has handled it', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      await call('select', <String, dynamic>{'item': 'RSSI meter'});
      final Stopwatch watch = Stopwatch()..start();
      // Tapping a read-only row does nothing on Fox One; the answer says it is done.
      final ToolOutcome outcome = await call('select', <String, dynamic>{'item': 'RSSI'});
      expect(outcome.ok, isTrue);
      expect(outcome.data['screen'], 'settings');
      expect(watch.elapsed, lessThan(const Duration(milliseconds: 500)));
    });

    test('set_option refuses a read-only row', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      await call('select', <String, dynamic>{'item': 'RSSI meter'});
      final ToolOutcome outcome = await call('set_option', <String, dynamic>{'row': 'RSSI', 'value': '-40 dBm'});
      expect(outcome.ok, isFalse);
      expect(outcome.data['error'], contains('cannot be changed'));
    });

    test('read_screen with wait_seconds returns the result of a slow action', () async {
      await call('open_app', <String, dynamic>{'app': 'nfc'});
      final ToolOutcome reading = await call('select', <String, dynamic>{'item': 'Read card'});
      expect(reading.data['screen'], 'working');
      expect(reading.data['next'], contains('wait_seconds'));
      final ToolOutcome result = await call('read_screen', <String, dynamic>{'wait_seconds': 5});
      expect(result.data['screen'], 'result');
      expect(result.data['text'], contains('UID 04 A2 3B'));
      final ToolOutcome dismissed = await call('press_button', <String, dynamic>{'button': 'OK'});
      expect(dismissed.ok, isTrue);
      expect(fox.view?.type, 'submenu');
    }, timeout: const Timeout(Duration(seconds: 15)));

    test('press_button presses a dialog button by label', () async {
      await call('open_app', <String, dynamic>{'app': 'nfc'});
      await call('select', <String, dynamic>{'item': 'Reader info'});
      expect(fox.view?.type, 'dialog');
      final ToolOutcome wrong = await call('press_button', <String, dynamic>{'button': 'Cancel'});
      expect(wrong.ok, isFalse);
      expect(wrong.data['error'], contains('OK'));
      final ToolOutcome right = await call('press_button', <String, dynamic>{'button': 'ok'});
      expect(right.ok, isTrue);
      expect(fox.view?.type, 'submenu');
    });

    test('go_back from the first screen closes the app', () async {
      await call('open_app', <String, dynamic>{'app': 'subghz'});
      final ToolOutcome outcome = await call('go_back');
      expect(outcome.ok, isTrue);
      expect(fox.runningApp, isNull);
      expect(outcome.data['screen'], 'none');
    });

    test('close_app closes whatever is open', () async {
      await call('open_app', <String, dynamic>{'app': 'infrared'});
      final ToolOutcome outcome = await call('close_app');
      expect(outcome.data['closed'], 'Infrared');
      expect(fox.runningApp, isNull);
    });

    test('device_status reads the device', () async {
      final ToolOutcome outcome = await call('device_status');
      expect(outcome.data['firmware'], '0.1.0');
      expect(outcome.data['battery_percent'], 87);
      expect(outcome.data['sd_card'], 'present');
      expect(outcome.summary, contains('Battery 87%'));
    });

    test('list_files lists a folder on the SD card', () async {
      final ToolOutcome root = await call('list_files');
      expect(root.data['path'], '/ext');
      expect(root.summary, contains('subghz/'));
      final ToolOutcome folder = await call('list_files', <String, dynamic>{'path': 'subghz'});
      expect(folder.data['path'], '/ext/subghz');
      expect(folder.summary, contains('gate_433.sub  1.8 KB'));
      final ToolOutcome missing = await call('list_files', <String, dynamic>{'path': '/ext/nope'});
      expect(missing.ok, isFalse);
    });

    test('show_device_screen hands the screen back to the operator', () async {
      final ToolOutcome outcome = await call('show_device_screen');
      expect(shown, 1);
      expect(outcome.data['shown'], 'the app list');
    });

    test('the instructions list this device\'s apps', () {
      expect(box.instructions(), contains('subghz (Sub-GHz)'));
      expect(box.situation(), '[Fox One: no app open, battery 87%]');
    });
  });

  group('matching', () {
    test('labels by name, number, prefix and part', () {
      const List<String> labels = <String>['RSSI meter', 'Radio status', 'Read', 'Saved'];
      expect(matchLabel(labels, 'read'), 2);
      expect(matchLabel(labels, '2'), 1);
      expect(matchLabel(labels, '02'), 1);
      expect(matchLabel(labels, 'rssi'), 0);
      expect(matchLabel(labels, 'status'), 1);
      expect(matchLabel(labels, 'transmit'), -1);
      expect(matchLabel(labels, ''), -1);
    });

    test('values compare numbers as numbers', () {
      expect(valueMatches('868.35 MHz', '868.35'), isTrue);
      expect(valueMatches('868.35 MHz', '868 MHz'), isTrue);
      expect(valueMatches('868.35 MHz', '8'), isFalse);
      expect(valueMatches('433.92 MHz', '868.35'), isFalse);
      expect(valueMatches('On', 'on'), isTrue);
      expect(valueMatches('Off', 'on'), isFalse);
    });
  });

  group('inline tool calls', () {
    const Set<String> known = <String>{'open_app', 'read_screen', 'select', 'device_status'};

    test('Gemma tokens written as text', () {
      final List<WingmanCall> calls =
          parseInlineCalls('<|tool_call>call:open_app{app:<|"|>subghz<|"|>}<tool_call|>', known);
      expect(calls, hasLength(1));
      expect(calls.single.name, 'open_app');
      expect(calls.single.args, <String, dynamic>{'app': 'subghz'});
    });

    test('Gemma tokens with numbers and no arguments', () {
      expect(parseInlineCalls('call:read_screen{wait_seconds:5}', known).single.args, <String, dynamic>{'wait_seconds': 5});
      expect(parseInlineCalls('<|tool_call>call:device_status{}<tool_call|>', known).single.name, 'device_status');
    });

    test('JSON, fenced', () {
      final List<WingmanCall> calls =
          parseInlineCalls('Sure.\n```json\n{"name": "select", "arguments": {"item": "Read"}}\n```', known);
      expect(calls.single.name, 'select');
      expect(calls.single.args['item'], 'Read');
    });

    test('ignores unknown names and plain text', () {
      expect(parseInlineCalls('{"name": "format_disk", "arguments": {}}', known), isEmpty);
      expect(parseInlineCalls('Battery is at {87%}.', known), isEmpty);
    });

    test('call syntax is not shown to the operator', () {
      expect(stripCallSyntax('<|tool_call>call:device_status{}<tool_call|>'), isEmpty);
      expect(stripCallSyntax('Copy that.<end_of_turn>'), 'Copy that.');
    });
  });
}

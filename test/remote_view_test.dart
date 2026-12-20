import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/gui/remote_view_widget.dart';
import 'package:fox_one/protocol/messages.dart';
import 'package:fox_one/theme/fox_theme.dart';

void main() {
  RemoteView meter({bool named = true}) {
    return RemoteView(app: 'subghz', vid: 3, data: <String, dynamic>{
      'type': 'var_list',
      'header': 'RSSI meter',
      'items': <Map<String, dynamic>>[
        <String, dynamic>{
          'l': 'Frequency',
          'v': '433.92 MHz',
          'n': 4,
          'c': 1,
          if (named) 'vals': <String>['315.00 MHz', '433.92 MHz', '868.35 MHz', '915.00 MHz'],
        },
        <String, dynamic>{'l': 'RSSI', 'v': '-97 dBm', 'n': 1, 'c': 0},
      ],
      'sel': 0,
    });
  }

  Future<List<(String, Map<String, Object?>)>> show(WidgetTester tester, RemoteView view) async {
    final List<(String, Map<String, Object?>)> sent = <(String, Map<String, Object?>)>[];
    await tester.pumpWidget(MaterialApp(
      theme: buildFoxTheme(),
      home: Scaffold(
        body: RemoteViewWidget(
          view: view,
          onEvent: (String type, [Map<String, Object?> fields = const <String, Object?>{}]) => sent.add((type, fields)),
        ),
      ),
    ));
    return sent;
  }

  testWidgets('a row that names its values offers them all, and a pick is one change', (WidgetTester tester) async {
    final List<(String, Map<String, Object?>)> sent = await show(tester, meter());
    await tester.tap(find.text('433.92 MHz'));
    await tester.pumpAndSettle();
    expect(find.text('915.00 MHz'), findsOneWidget);
    await tester.tap(find.text('868.35 MHz'));
    await tester.pumpAndSettle();
    expect(sent, hasLength(1));
    expect(sent.single.$1, 'change');
    expect(sent.single.$2, <String, Object?>{'i': 0, 'c': 2});
  });

  testWidgets('picking the value already set sends nothing', (WidgetTester tester) async {
    final List<(String, Map<String, Object?>)> sent = await show(tester, meter());
    await tester.tap(find.text('433.92 MHz'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('433.92 MHz').last);
    await tester.pumpAndSettle();
    expect(sent, isEmpty);
  });

  testWidgets('a row without names keeps only the steppers', (WidgetTester tester) async {
    final List<(String, Map<String, Object?>)> sent = await show(tester, meter(named: false));
    await tester.tap(find.text('433.92 MHz'));
    await tester.pumpAndSettle();
    expect(find.text('915.00 MHz'), findsNothing);
    await tester.tap(find.text('›'));
    expect(sent.single.$2, <String, Object?>{'i': 0, 'c': 2});
  });
}

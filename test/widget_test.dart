import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:fox_one/app.dart';
import 'package:fox_one/device/fox_controller.dart';
import 'package:fox_one/wingman/wingman_controller.dart';
import 'package:fox_one/wingman/wingman_models.dart';
import 'package:fox_one/wingman/wingman_store.dart';

import 'wingman_fakes.dart';

void main() {
  // The demo link and the fake engine run on real timers (runAsync), the UI
  // on the test clock.
  Future<(FoxController, WingmanController)> start(WidgetTester tester, {Set<String>? installed}) async {
    // A tall phone, so the System section is on screen without scrolling.
    tester.view.physicalSize = const Size(1200, 3000);
    tester.view.devicePixelRatio = 3;
    addTearDown(tester.view.reset);
    late FoxController fox;
    final WingmanController wingman =
        WingmanController(engine: FakeEngine(installed: installed), store: MemoryWingmanStore());
    await tester.runAsync(() async {
      fox = await linkedController();
      await wingman.load();
    });
    await tester.pumpWidget(FoxApp(controller: fox, wingman: wingman));
    await tester.pump();
    return (fox, wingman);
  }

  Future<void> stop(WidgetTester tester, FoxController fox, WingmanController wingman) async {
    await tester.pumpWidget(const SizedBox());
    await tester.runAsync(() async {
      wingman.dispose();
      await fox.disconnect();
    });
  }

  testWidgets('AI Wingman is row 07, first under System; no top bar link until a model is ready', (WidgetTester tester) async {
    final (FoxController fox, WingmanController wingman) = await start(tester);

    expect(find.text('SYSTEM'), findsOneWidget);
    expect(find.text('AI Wingman'), findsOneWidget);
    expect(find.text('NOT ARMED · ON-DEVICE AI'), findsOneWidget);
    final Finder row = find.ancestor(of: find.text('AI Wingman'), matching: find.byType(Row)).first;
    expect(find.descendant(of: row, matching: find.text('07')), findsOneWidget);
    expect(find.text('DEMO'), findsOneWidget);
    expect(find.text('WINGMAN'), findsNothing);

    await tester.tap(find.text('AI Wingman'));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 200));
    expect(find.text('Arm your\nwingman.'), findsOneWidget);
    expect(find.text('DOWNLOAD 2.6 GB'), findsOneWidget);

    await stop(tester, fox, wingman);
  });

  testWidgets('with a model on the phone, the top bar link opens Wingman', (WidgetTester tester) async {
    final (FoxController fox, WingmanController wingman) =
        await start(tester, installed: <String>{kWingmanModels.first.id});

    expect(find.text('ARMED · GEMMA 4 E2B'), findsOneWidget);
    expect(find.text('WINGMAN'), findsOneWidget);
    expect(find.text('DEMO'), findsOneWidget);

    await tester.tap(find.text('WINGMAN'));
    await tester.pump();
    await tester.runAsync(settle);
    await tester.pump(const Duration(milliseconds: 200));
    expect(find.text('Standing by.'), findsOneWidget);
    expect(find.text('DRILLS'), findsOneWidget);
    expect(find.text('GEMMA 4 E2B · WEAPONS TIGHT'), findsOneWidget);

    await stop(tester, fox, wingman);
  });
}

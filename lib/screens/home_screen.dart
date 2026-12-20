import 'package:flutter/material.dart';

import '../device/fox_controller.dart';
import '../protocol/messages.dart';
import '../theme/fox_theme.dart';
import '../widgets/fox_widgets.dart';
import '../widgets/wingman_widgets.dart';
import '../wingman/wingman_controller.dart';
import 'wingman_screen.dart';

/// The launcher. It replaces the Flipper desktop and main menu: the list is
/// whatever the firmware loader reports, so new firmware apps show up here
/// with no change to this app.
///
/// The one row that is the phone's own is AI Wingman, first under System.
class HomeScreen extends StatelessWidget {
  const HomeScreen({super.key, required this.controller, required this.wingman});

  final FoxController controller;
  final WingmanController wingman;

  /// The AI Wingman row's detail line.
  String _wingmanDetail() {
    if (wingman.downloadingId != null) {
      return 'Downloading ${wingman.downloadPercent}%';
    }
    if (wingman.armed) {
      return 'Armed · ${wingman.selectedModel?.name ?? ''}';
    }
    return 'Not armed · on-device AI';
  }

  @override
  Widget build(BuildContext context) {
    final DeviceInfo? info = controller.info;
    final BatteryInfo? battery = info?.battery;
    final String? running = controller.runningApp;
    final String? error = controller.error;

    final List<AppEntry> mainApps = <AppEntry>[];
    final List<AppEntry> otherApps = <AppEntry>[];
    for (final AppEntry app in controller.apps) {
      (app.category == 'main' ? mainApps : otherApps).add(app);
    }

    final List<Widget> rows = <Widget>[
      Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 40, FoxSpace.page, 36),
        child: Text(info?.name ?? 'Fox One', style: FoxText.display),
      ),
    ];

    int index = 0;
    void addSection(String label, List<AppEntry> apps, {bool withWingman = false}) {
      if (apps.isEmpty && !withWingman) {
        return;
      }
      rows.add(Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 10),
        child: FoxLabel(label),
      ));
      rows.add(const Hairline());
      if (withWingman) {
        index += 1;
        rows.add(IndexRow(
          index: index,
          title: 'AI Wingman',
          detail: _wingmanDetail(),
          onTap: () => openWingmanSetup(context, controller, wingman),
        ));
        rows.add(const Hairline());
      }
      for (final AppEntry app in apps) {
        index += 1;
        rows.add(IndexRow(
          index: index,
          title: app.name,
          detail: running == app.id ? 'Running' : null,
          onTap: running == null ? () => controller.startApp(app.id) : null,
        ));
        rows.add(const Hairline());
      }
      rows.add(const SizedBox(height: 32));
    }

    addSection('Applications', mainApps);
    addSection('System', otherApps, withWingman: true);

    final String batteryText = battery == null || battery.percent < 0
        ? 'Battery --'
        : 'Battery ${battery.percent}%${battery.charging ? ' charging' : ''}';

    final StatusTag linkTag = StatusTag(
      label: controller.linkLabel.isEmpty ? 'Linked' : controller.linkLabel,
      color: FoxColors.ok,
    );
    return FoxPage(
      top: FoxTopBar(
        left: const FoxWordmark(),
        right: wingman.armed
            ? Row(
                mainAxisSize: MainAxisSize.min,
                children: <Widget>[
                  WingmanLink(wingman: wingman, onTap: () => openWingman(context, controller, wingman)),
                  const SizedBox(width: 16),
                  linkTag,
                ],
              )
            : linkTag,
      ),
      body: ListView(children: rows),
      footer: Column(
        mainAxisSize: MainAxisSize.min,
        children: <Widget>[
          if (WingmanStrip.shows(wingman))
            WingmanStrip(wingman: wingman, onTap: () => openWingman(context, controller, wingman)),
          // The alert strip brings its own rule.
          if (WingmanStrip.shows(wingman) && error == null) const Hairline(),
          if (error != null) AlertStrip(message: error, onDismiss: controller.clearError),
          if (running != null)
            Padding(
              padding: const EdgeInsets.fromLTRB(FoxSpace.page, FoxSpace.page, FoxSpace.page, 0),
              child: FoxButton(
                label: 'Close ${controller.appName(running)}',
                onPressed: controller.exitApp,
              ),
            ),
          Padding(
            padding: const EdgeInsets.fromLTRB(FoxSpace.page, 14, FoxSpace.page - 4, 14),
            child: Row(
              children: <Widget>[
                Expanded(
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    mainAxisSize: MainAxisSize.min,
                    children: <Widget>[
                      FoxLabel(batteryText, color: FoxColors.text),
                      const SizedBox(height: 4),
                      FoxLabel(
                        'FW ${info?.firmware ?? '?'} / ${info?.target ?? '?'} / SD ${info?.sdPresent == true ? 'ok' : 'none'}',
                      ),
                    ],
                  ),
                ),
                FoxTextAction(label: 'Unlink', onTap: controller.disconnect),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

import 'package:flutter/material.dart';

import '../device/fox_controller.dart';
import '../gui/remote_view_widget.dart';
import '../protocol/messages.dart';
import '../widgets/fox_widgets.dart';
import '../widgets/wingman_widgets.dart';
import '../wingman/wingman_controller.dart';
import 'wingman_screen.dart';

/// Shown while a firmware app has a view on screen. Everything in the body
/// comes from the device; this screen only adds Back and Close, and the way
/// back to Wingman when it is armed (it may be the one driving the app).
class SessionScreen extends StatelessWidget {
  const SessionScreen({super.key, required this.controller, required this.wingman, required this.view});

  final FoxController controller;
  final WingmanController wingman;
  final RemoteView view;

  @override
  Widget build(BuildContext context) {
    final String? error = controller.error;
    final bool strip = WingmanStrip.shows(wingman);
    final Widget close = FoxTextAction(label: 'Close', onTap: controller.exitApp);
    return PopScope(
      // The system back gesture is the device's Back key, not a route pop.
      canPop: false,
      onPopInvokedWithResult: (bool didPop, Object? result) {
        if (!didPop) {
          controller.guiEvent('back');
        }
      },
      child: FoxPage(
        top: FoxTopBar(
          left: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              FoxTextAction(label: '‹ Back', onTap: () => controller.guiEvent('back')),
              const SizedBox(width: 12),
              Flexible(child: FoxLabel(controller.appName(view.app))),
            ],
          ),
          right: wingman.armed
              ? Row(
                  mainAxisSize: MainAxisSize.min,
                  children: <Widget>[
                    WingmanLink(wingman: wingman, onTap: () => openWingman(context, controller, wingman)),
                    const SizedBox(width: 12),
                    close,
                  ],
                )
              : close,
        ),
        body: RemoteViewWidget(view: view, onEvent: controller.guiEvent),
        footer: !strip && error == null
            ? null
            : Column(
                mainAxisSize: MainAxisSize.min,
                children: <Widget>[
                  if (strip) WingmanStrip(wingman: wingman, onTap: () => openWingman(context, controller, wingman)),
                  if (error != null) AlertStrip(message: error, onDismiss: controller.clearError),
                ],
              ),
      ),
    );
  }
}

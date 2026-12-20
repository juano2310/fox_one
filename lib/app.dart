import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'device/fox_controller.dart';
import 'protocol/messages.dart';
import 'screens/connect_screen.dart';
import 'screens/home_screen.dart';
import 'screens/session_screen.dart';
import 'theme/fox_theme.dart';
import 'wingman/gemma_engine.dart';
import 'wingman/wingman_controller.dart';
import 'wingman/wingman_store.dart';

class FoxApp extends StatefulWidget {
  const FoxApp({super.key, this.controller, this.wingman});

  /// Tests pass their own controller; the app creates one otherwise.
  final FoxController? controller;

  /// Tests pass a Wingman with a scripted model; the app creates the real one
  /// otherwise.
  final WingmanController? wingman;

  @override
  State<FoxApp> createState() => _FoxAppState();
}

class _FoxAppState extends State<FoxApp> {
  final GlobalKey<NavigatorState> _navigator = GlobalKey<NavigatorState>();
  late final FoxController _controller;
  late final bool _ownsController;
  late final WingmanController _wingman;
  late final bool _ownsWingman;
  bool _wasLinked = false;
  bool _wasAsking = false;

  @override
  void initState() {
    super.initState();
    final FoxController? given = widget.controller;
    _ownsController = given == null;
    _controller = given ?? FoxController();
    _controller.onNotify = _onNotify;
    _controller.addListener(_onLinkChange);
    _wasLinked = _controller.link == LinkState.connected;

    final WingmanController? givenWingman = widget.wingman;
    _ownsWingman = givenWingman == null;
    _wingman = givenWingman ?? WingmanController(engine: GemmaEngine(), store: PrefsWingmanStore());
    _wingman.attach(_controller, onShowDevice: _showDevice);
    _wingman.addListener(_onWingmanChange);
    if (_ownsWingman) {
      _wingman.load();
    }
  }

  @override
  void dispose() {
    _controller.onNotify = null;
    _controller.removeListener(_onLinkChange);
    _wingman.removeListener(_onWingmanChange);
    if (_ownsWingman) {
      _wingman.dispose();
    }
    if (_ownsController) {
      _controller.dispose();
    }
    super.dispose();
  }

  // The firmware notification service has no vibro motor or speaker to
  // drive, so its sequences end up here as haptics.
  void _onNotify(String sequence) {
    if (sequence == 'success') {
      HapticFeedback.mediumImpact();
    } else if (sequence == 'error') {
      HapticFeedback.heavyImpact();
    } else {
      HapticFeedback.selectionClick();
    }
  }

  /// Back to whatever the shell shows: Fox One's screen or the launcher.
  void _showDevice() {
    _navigator.currentState?.popUntil((Route<dynamic> route) => route.isFirst);
  }

  void _onLinkChange() {
    final bool linked = _controller.link == LinkState.connected;
    if (_wasLinked && !linked) {
      // Wingman's screens need a device; go back to the link screen.
      _showDevice();
      _wingman.linkLost();
    }
    _wasLinked = linked;
  }

  // A tap when Wingman stops to ask, so the operator notices from any screen.
  void _onWingmanChange() {
    final bool asking = _wingman.awaiting != null;
    if (asking && !_wasAsking) {
      HapticFeedback.mediumImpact();
    }
    _wasAsking = asking;
  }

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Fox One',
      debugShowCheckedModeBanner: false,
      theme: buildFoxTheme(),
      navigatorKey: _navigator,
      home: ListenableBuilder(
        listenable: Listenable.merge(<Listenable>[_controller, _wingman]),
        builder: (BuildContext context, Widget? child) {
          final RemoteView? view = _controller.view;
          final Widget screen;
          if (_controller.link != LinkState.connected) {
            screen = ConnectScreen(key: const ValueKey<String>('connect'), controller: _controller);
          } else if (view != null) {
            screen = SessionScreen(
              key: const ValueKey<String>('session'),
              controller: _controller,
              wingman: _wingman,
              view: view,
            );
          } else {
            screen = HomeScreen(key: const ValueKey<String>('home'), controller: _controller, wingman: _wingman);
          }
          return AnimatedSwitcher(duration: const Duration(milliseconds: 160), child: screen);
        },
      ),
    );
  }
}

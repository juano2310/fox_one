import 'dart:async';

import 'package:flutter/material.dart';

import '../device/fox_controller.dart';
import '../theme/fox_theme.dart';
import '../transport/ble_transport.dart';
import '../transport/demo_transport.dart';
import '../transport/transport.dart';
import '../widgets/fox_widgets.dart';

/// First screen: find a device and link to it.
class ConnectScreen extends StatefulWidget {
  const ConnectScreen({super.key, required this.controller});

  final FoxController controller;

  @override
  State<ConnectScreen> createState() => _ConnectScreenState();
}

class _ConnectScreenState extends State<ConnectScreen> {
  List<FoxPeripheral> _found = const <FoxPeripheral>[];
  bool _scanning = false;
  String? _scanError;
  StreamSubscription<List<FoxPeripheral>>? _resultSub;
  StreamSubscription<bool>? _scanningSub;

  @override
  void initState() {
    super.initState();
    _startScan();
  }

  @override
  void dispose() {
    _resultSub?.cancel();
    _scanningSub?.cancel();
    BleScanner.stop().catchError((Object _) {});
    super.dispose();
  }

  Future<void> _startScan() async {
    setState(() {
      _scanError = null;
      _found = const <FoxPeripheral>[];
    });
    try {
      _resultSub ??= BleScanner.results.listen((List<FoxPeripheral> list) {
        if (mounted) {
          setState(() => _found = list);
        }
      });
      _scanningSub ??= BleScanner.scanning.listen((bool value) {
        if (mounted) {
          setState(() => _scanning = value);
        }
      });
      await BleScanner.start();
    } catch (e) {
      if (mounted) {
        setState(() {
          _scanning = false;
          _scanError = e is StateError ? e.message : 'Bluetooth is not available here.';
        });
      }
    }
  }

  void _link(FoxPeripheral peripheral) {
    widget.controller.connect(() async {
      final FoxTransport transport = await BleTransport.open(peripheral);
      return transport;
    });
  }

  void _demo() {
    widget.controller.connect(() async {
      final FoxTransport transport = DemoTransport();
      return transport;
    });
  }

  @override
  Widget build(BuildContext context) {
    final FoxController controller = widget.controller;
    final bool linking = controller.link == LinkState.connecting;
    final String? error = controller.error ?? _scanError;

    final List<Widget> rows = <Widget>[
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 36, FoxSpace.page, 0),
        child: Align(alignment: Alignment.centerLeft, child: FoxLogo(size: 96)),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 20, FoxSpace.page, 12),
        child: Text('Link a\ndevice.', style: FoxText.display),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 36),
        child: Text(
          'Fox One has no screen. This phone is its display and its keypad.',
          style: TextStyle(color: FoxColors.muted, fontSize: 15, height: 1.45),
        ),
      ),
      Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 10),
        child: FoxLabel(linking ? 'Linking' : (_scanning ? 'Scanning' : 'Nearby')),
      ),
      if (linking || _scanning) const LinearProgressIndicator(minHeight: 1) else const Hairline(),
    ];

    for (int i = 0; i < _found.length; i++) {
      final FoxPeripheral peripheral = _found[i];
      rows.add(IndexRow(
        index: i + 1,
        title: peripheral.name,
        detail: '${peripheral.rssi} dBm',
        onTap: linking ? null : () => _link(peripheral),
      ));
      rows.add(const Hairline());
    }
    if (_found.isEmpty) {
      rows.add(Padding(
        padding: const EdgeInsets.all(FoxSpace.page),
        child: Text(
          _scanning ? 'Looking for devices in range.' : 'No device found. Power it on and scan again.',
          style: FoxText.body.copyWith(color: FoxColors.muted),
        ),
      ));
    }

    return FoxPage(
      top: const FoxTopBar(
        left: FoxWordmark(),
        right: StatusTag(label: 'Not linked', color: FoxColors.faint),
      ),
      body: ListView(children: rows),
      footer: Column(
        mainAxisSize: MainAxisSize.min,
        children: <Widget>[
          if (error != null) AlertStrip(message: error, onDismiss: controller.clearError),
          Padding(
            padding: const EdgeInsets.all(FoxSpace.page),
            child: Row(
              children: <Widget>[
                Expanded(
                  child: FoxButton(
                    label: 'Scan again',
                    filled: true,
                    onPressed: linking || _scanning ? null : _startScan,
                  ),
                ),
                const SizedBox(width: 12),
                Expanded(child: FoxButton(label: 'Demo device', onPressed: linking ? null : _demo)),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

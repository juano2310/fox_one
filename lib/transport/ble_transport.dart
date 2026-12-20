import 'dart:async';
import 'dart:io' show Platform;

import 'package:flutter_blue_plus/flutter_blue_plus.dart';

import 'transport.dart';

// The firmware exposes a serial-over-GATT service with the Nordic UART layout
// (firmware/targets/fox1/furi_hal_bt.c). Keep these in step with it.
final Guid kFoxServiceUuid = Guid('6e400001-b5a3-f393-e0a9-e50e24dcca9e');
final Guid kFoxRxUuid = Guid('6e400002-b5a3-f393-e0a9-e50e24dcca9e'); // phone -> device (write)
final Guid kFoxTxUuid = Guid('6e400003-b5a3-f393-e0a9-e50e24dcca9e'); // device -> phone (notify)

/// A device seen while scanning.
class FoxPeripheral {
  const FoxPeripheral({required this.id, required this.name, required this.rssi, required this.device});

  final String id;
  final String name;
  final int rssi;
  final BluetoothDevice device;
}

/// Thin wrapper around the flutter_blue_plus scanner, so the rest of the app
/// does not import the plugin.
class BleScanner {
  static Stream<List<FoxPeripheral>> get results {
    return FlutterBluePlus.scanResults.map((List<ScanResult> list) {
      final List<FoxPeripheral> found = <FoxPeripheral>[];
      for (final ScanResult r in list) {
        final String advName = r.advertisementData.advName;
        final String platformName = r.device.platformName;
        found.add(FoxPeripheral(
          id: r.device.remoteId.str,
          name: advName.isNotEmpty ? advName : (platformName.isNotEmpty ? platformName : 'Fox One'),
          rssi: r.rssi,
          device: r.device,
        ));
      }
      found.sort((FoxPeripheral a, FoxPeripheral b) => b.rssi.compareTo(a.rssi));
      return found;
    });
  }

  static Stream<bool> get scanning => FlutterBluePlus.isScanning;

  /// Starts a scan for Fox One devices. Throws [StateError] with a message
  /// fit for the UI when Bluetooth cannot be used.
  static Future<void> start() async {
    final bool supported = await FlutterBluePlus.isSupported;
    if (!supported) {
      throw StateError('Bluetooth LE is not available on this device.');
    }
    final BluetoothAdapterState state = await FlutterBluePlus.adapterState
        .where((BluetoothAdapterState s) => s != BluetoothAdapterState.unknown)
        .first
        .timeout(const Duration(seconds: 3), onTimeout: () => BluetoothAdapterState.unknown);
    if (state != BluetoothAdapterState.on) {
      throw StateError('Bluetooth is off or not permitted.');
    }
    await FlutterBluePlus.startScan(
      withServices: <Guid>[kFoxServiceUuid],
      timeout: const Duration(seconds: 15),
    );
  }

  static Future<void> stop() async {
    await FlutterBluePlus.stopScan();
  }
}

/// The real link: frames go out as GATT writes and come back as notifications.
class BleTransport implements FoxTransport {
  BleTransport._(this._device, this._rx, this._tx, this._label);

  final BluetoothDevice _device;
  final BluetoothCharacteristic _rx;
  final BluetoothCharacteristic _tx;
  final String _label;

  final StreamController<List<int>> _incoming = StreamController<List<int>>.broadcast();
  final Completer<void> _closed = Completer<void>();
  StreamSubscription<List<int>>? _valueSub;
  StreamSubscription<BluetoothConnectionState>? _stateSub;
  Future<void> _writeChain = Future<void>.value();

  static Future<BleTransport> open(FoxPeripheral peripheral) async {
    final BluetoothDevice device = peripheral.device;
    await FlutterBluePlus.stopScan();
    await device.connect(timeout: const Duration(seconds: 12));
    try {
      BluetoothCharacteristic? rx;
      BluetoothCharacteristic? tx;
      final List<BluetoothService> services = await device.discoverServices();
      for (final BluetoothService service in services) {
        if (service.uuid != kFoxServiceUuid) {
          continue;
        }
        for (final BluetoothCharacteristic c in service.characteristics) {
          if (c.uuid == kFoxRxUuid) {
            rx = c;
          } else if (c.uuid == kFoxTxUuid) {
            tx = c;
          }
        }
      }
      if (rx == null || tx == null) {
        throw StateError('${peripheral.name} does not expose the Fox One service.');
      }
      final BleTransport transport = BleTransport._(device, rx, tx, peripheral.name);
      await transport._start();
      return transport;
    } catch (_) {
      await device.disconnect();
      rethrow;
    }
  }

  Future<void> _start() async {
    _valueSub = _tx.onValueReceived.listen((List<int> value) {
      if (!_incoming.isClosed) {
        _incoming.add(value);
      }
    });
    await _tx.setNotifyValue(true);
    await _secure();
    _stateSub = _device.connectionState.listen((BluetoothConnectionState state) {
      if (state == BluetoothConnectionState.disconnected) {
        _finish();
      }
    });
  }

  /// The firmware refuses writes until the link is paired with its six-digit
  /// code and encrypted. The phone's own pairing dialog asks for the code the
  /// first time; later links reuse the stored bond without asking.
  Future<void> _secure() async {
    if (Platform.isAndroid) {
      try {
        await _device.createBond(timeout: 90);
      } catch (_) {
        // Already bonding, or refused: the write below settles it either way.
      }
    }
    // One byte the firmware's frame decoder skips. With a response requested,
    // the write completes only once the link is secure, however long the user
    // takes to type the code.
    await _rx.write(<int>[0x00], withoutResponse: false, timeout: 90);
  }

  @override
  String get label => _label;

  @override
  Stream<List<int>> get incoming => _incoming.stream;

  @override
  Future<void> get closed => _closed.future;

  @override
  Future<void> send(List<int> bytes) {
    // Writes are chained so two frames never interleave on the link.
    final Future<void> next = _writeChain.then((_) => _write(bytes));
    _writeChain = next.catchError((Object _) {});
    return next;
  }

  Future<void> _write(List<int> bytes) async {
    final int chunk = (_device.mtuNow - 3).clamp(20, 244).toInt();
    final bool withoutResponse = _rx.properties.writeWithoutResponse;
    for (int offset = 0; offset < bytes.length; offset += chunk) {
      final int end = offset + chunk < bytes.length ? offset + chunk : bytes.length;
      await _rx.write(bytes.sublist(offset, end), withoutResponse: withoutResponse);
    }
  }

  @override
  Future<void> setFastLink(bool fast) async {
    // iOS picks the interval itself, from what the firmware asks for.
    if (!Platform.isAndroid || _closed.isCompleted) {
      return;
    }
    try {
      await _device.requestConnectionPriority(
        connectionPriorityRequest: fast ? ConnectionPriority.high : ConnectionPriority.balanced,
      );
    } catch (_) {
      // Refused or the link is going: the default timing still works.
    }
  }

  @override
  Future<void> close() async {
    try {
      await _device.disconnect();
    } finally {
      _finish();
    }
  }

  void _finish() {
    if (_closed.isCompleted) {
      return;
    }
    _closed.complete();
    _valueSub?.cancel();
    _stateSub?.cancel();
    _incoming.close();
  }
}

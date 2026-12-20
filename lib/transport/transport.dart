import 'dart:async';

/// A byte pipe to one Fox One device.
///
/// The app talks to the firmware `rpc` service through this interface. There
/// are two implementations: [BleTransport] (the real link) and
/// [DemoTransport] (a simulated device, so the UI can be used with no
/// hardware).
abstract class FoxTransport {
  /// Short name for the status bar.
  String get label;

  /// Raw bytes from the device, in arrival order.
  Stream<List<int>> get incoming;

  /// Completes when the link is gone, whether the device dropped it or
  /// [close] was called.
  Future<void> get closed;

  /// Sends bytes to the device. Implementations split them to fit the link.
  Future<void> send(List<int> bytes);

  /// Quick link timing while an app is open on the device, a cheaper one
  /// otherwise. The firmware asks for the same thing from its side; this is
  /// for phones that only listen to their own apps. Best effort, never throws.
  Future<void> setFastLink(bool fast);

  Future<void> close();
}

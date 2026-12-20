/// Plain data models for the messages in docs/PROTOCOL.md.
library;

int _asInt(Object? value, [int fallback = 0]) {
  if (value is int) {
    return value;
  }
  if (value is num) {
    return value.toInt();
  }
  return fallback;
}

String _asString(Object? value, [String fallback = '']) {
  return value is String ? value : fallback;
}

/// Battery state reported by the power service.
class BatteryInfo {
  const BatteryInfo({required this.percent, required this.millivolts, required this.charging});

  final int percent;
  final int millivolts;
  final bool charging;

  static BatteryInfo? fromJson(Object? json) {
    if (json is! Map) {
      return null;
    }
    return BatteryInfo(
      percent: _asInt(json['pct'], -1),
      millivolts: _asInt(json['mv']),
      charging: json['chg'] == true,
    );
  }
}

/// Answer to `sys.info`.
class DeviceInfo {
  const DeviceInfo({
    required this.name,
    required this.target,
    required this.firmware,
    required this.api,
    required this.sdPresent,
    this.battery,
  });

  final String name;
  final String target;
  final String firmware;
  final int api;
  final bool sdPresent;
  final BatteryInfo? battery;

  factory DeviceInfo.fromJson(Map<String, dynamic> json) {
    return DeviceInfo(
      name: _asString(json['name'], 'Fox One'),
      target: _asString(json['target'], '?'),
      firmware: _asString(json['fw'], '?'),
      api: _asInt(json['api'], 0),
      sdPresent: json['sd'] == true,
      battery: BatteryInfo.fromJson(json['batt']),
    );
  }

  DeviceInfo withBattery(BatteryInfo? next) {
    return DeviceInfo(
      name: name,
      target: target,
      firmware: firmware,
      api: api,
      sdPresent: sdPresent,
      battery: next ?? battery,
    );
  }
}

/// One entry of `app.list`: an application the loader can start.
class AppEntry {
  const AppEntry({
    required this.id,
    required this.name,
    required this.category,
    required this.icon,
    required this.order,
  });

  final String id;
  final String name;
  final String category;
  final String icon;
  final int order;

  factory AppEntry.fromJson(Map<String, dynamic> json) {
    return AppEntry(
      id: _asString(json['id']),
      name: _asString(json['name'], _asString(json['id'])),
      category: _asString(json['cat'], 'main'),
      icon: _asString(json['icon']),
      order: _asInt(json['order'], 100),
    );
  }
}

/// A view the firmware GUI service asked the phone to show.
///
/// [vid] changes every time the firmware switches to another view. Events
/// sent back carry it, so the firmware can ignore input meant for a view that
/// is no longer on screen.
class RemoteView {
  const RemoteView({required this.app, required this.vid, required this.data});

  final String app;
  final int vid;
  final Map<String, dynamic> data;

  String get type => _asString(data['type'], 'unknown');
  String get header => _asString(data['header']);
  String get text => _asString(data['text']);

  List<Map<String, dynamic>> get items {
    final Object? raw = data['items'];
    if (raw is! List) {
      return const <Map<String, dynamic>>[];
    }
    final List<Map<String, dynamic>> out = <Map<String, dynamic>>[];
    for (final Object? item in raw) {
      if (item is Map<String, dynamic>) {
        out.add(item);
      }
    }
    return out;
  }

  String? stringOrNull(String key) {
    final Object? value = data[key];
    return value is String && value.isNotEmpty ? value : null;
  }

  int intOf(String key, [int fallback = 0]) => _asInt(data[key], fallback);

  static RemoteView? fromEvent(Map<String, dynamic> event) {
    final Object? view = event['view'];
    if (view is! Map<String, dynamic>) {
      return null;
    }
    return RemoteView(
      app: _asString(event['app']),
      vid: _asInt(event['vid']),
      data: view,
    );
  }
}

int itemInt(Map<String, dynamic> item, String key, [int fallback = 0]) => _asInt(item[key], fallback);

String itemString(Map<String, dynamic> item, String key, [String fallback = '']) =>
    _asString(item[key], fallback);

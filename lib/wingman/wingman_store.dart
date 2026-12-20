import 'package:shared_preferences/shared_preferences.dart';

/// Where Wingman keeps its two settings: the chosen model and the rules of
/// engagement.
abstract class WingmanStore {
  Future<String?> read(String key);

  /// Writes [value], or removes the key when it is null.
  Future<void> write(String key, String? value);
}

/// The app's store, on the phone's preferences.
class PrefsWingmanStore implements WingmanStore {
  final SharedPreferencesAsync _prefs = SharedPreferencesAsync();

  @override
  Future<String?> read(String key) => _prefs.getString(key);

  @override
  Future<void> write(String key, String? value) {
    return value == null ? _prefs.remove(key) : _prefs.setString(key, value);
  }
}

/// A store that forgets everything when the app closes. For tests.
class MemoryWingmanStore implements WingmanStore {
  final Map<String, String> values = <String, String>{};

  @override
  Future<String?> read(String key) async => values[key];

  @override
  Future<void> write(String key, String? value) async {
    if (value == null) {
      values.remove(key);
    } else {
      values[key] = value;
    }
  }
}

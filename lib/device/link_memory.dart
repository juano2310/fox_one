import 'package:shared_preferences/shared_preferences.dart';

/// The board this phone linked to last (its Bluetooth id), so the link screen
/// can link to it again by itself after the link drops or the app restarts.
class LinkMemory {
  static const String _key = 'fox.last_board';

  /// The id, or null when there is none or the phone's preferences cannot be
  /// read (in tests, for one).
  static Future<String?> lastBoard() async {
    try {
      return await SharedPreferencesAsync().getString(_key);
    } catch (_) {
      return null;
    }
  }

  static Future<void> remember(String id) async {
    try {
      await SharedPreferencesAsync().setString(_key, id);
    } catch (_) {
      // Not remembered: the operator picks the board next time.
    }
  }
}

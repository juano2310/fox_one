import 'package:flutter/material.dart';

/// Visual language: monochrome, hairline rules, tight sans-serif headlines and
/// small uppercase monospace labels. Colour is reserved for status.
class FoxColors {
  static const Color bg = Color(0xFF0A0A09);
  static const Color surface = Color(0xFF141413);
  static const Color line = Color(0xFF2A2A27);
  static const Color text = Color(0xFFF2F1EC);
  static const Color muted = Color(0xFF8E8D86);
  static const Color faint = Color(0xFF56554F);
  static const Color ok = Color(0xFF9BD58B);
  static const Color alert = Color(0xFFFF6A3D);
}

class FoxText {
  static const List<String> _monoFallback = <String>['Menlo', 'Roboto Mono', 'Courier'];

  /// Page headline.
  static const TextStyle display = TextStyle(
    color: FoxColors.text,
    fontSize: 40,
    height: 1.02,
    fontWeight: FontWeight.w500,
    letterSpacing: -1.2,
  );

  /// Section or view title.
  static const TextStyle title = TextStyle(
    color: FoxColors.text,
    fontSize: 26,
    height: 1.1,
    fontWeight: FontWeight.w500,
    letterSpacing: -0.6,
  );

  /// A row in a list.
  static const TextStyle row = TextStyle(
    color: FoxColors.text,
    fontSize: 20,
    height: 1.2,
    fontWeight: FontWeight.w400,
    letterSpacing: -0.3,
  );

  static const TextStyle body = TextStyle(
    color: FoxColors.text,
    fontSize: 15,
    height: 1.45,
    fontWeight: FontWeight.w400,
  );

  /// Small uppercase label. Callers pass text already in upper case.
  static const TextStyle label = TextStyle(
    color: FoxColors.muted,
    fontSize: 11,
    height: 1.3,
    fontWeight: FontWeight.w500,
    letterSpacing: 1.6,
    fontFamily: 'monospace',
    fontFamilyFallback: _monoFallback,
  );

  /// Monospace text for data: IDs, frequencies, file contents.
  static const TextStyle mono = TextStyle(
    color: FoxColors.text,
    fontSize: 14,
    height: 1.5,
    fontFamily: 'monospace',
    fontFamilyFallback: _monoFallback,
  );
}

class FoxSpace {
  static const double page = 24;
  static const double rowV = 18;
}

ThemeData buildFoxTheme() {
  final ThemeData base = ThemeData(brightness: Brightness.dark, useMaterial3: true);
  return base.copyWith(
    scaffoldBackgroundColor: FoxColors.bg,
    colorScheme: const ColorScheme.dark(
      primary: FoxColors.text,
      onPrimary: FoxColors.bg,
      secondary: FoxColors.text,
      onSecondary: FoxColors.bg,
      surface: FoxColors.bg,
      onSurface: FoxColors.text,
      error: FoxColors.alert,
      onError: FoxColors.bg,
    ),
    splashFactory: NoSplash.splashFactory,
    highlightColor: FoxColors.surface,
    dividerColor: FoxColors.line,
    textSelectionTheme: const TextSelectionThemeData(
      cursorColor: FoxColors.text,
      selectionColor: FoxColors.line,
      selectionHandleColor: FoxColors.text,
    ),
    progressIndicatorTheme: const ProgressIndicatorThemeData(
      color: FoxColors.text,
      linearTrackColor: FoxColors.line,
    ),
  );
}

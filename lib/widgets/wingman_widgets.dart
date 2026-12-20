import 'package:flutter/material.dart';

import '../theme/fox_theme.dart';
import '../wingman/wingman_controller.dart';
import 'fox_widgets.dart';

/// The way into Wingman from the top bar, beside the link status. Shown once
/// a model is on the phone and chosen. A dot appears while Wingman works
/// (green) or waits for an answer (orange); the strip at the foot of the
/// screen says which.
class WingmanLink extends StatelessWidget {
  const WingmanLink({super.key, required this.wingman, required this.onTap});

  final WingmanController wingman;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final Color? dot = wingman.awaiting != null
        ? FoxColors.alert
        : (wingman.busy || wingman.unread ? FoxColors.ok : null);
    return Semantics(
      button: true,
      label: 'Open Wingman',
      excludeSemantics: true,
      child: InkWell(
        onTap: onTap,
        child: Padding(
          // Keeps the target 52 high (the bar's height) around a 32 high box.
          padding: const EdgeInsets.symmetric(vertical: 10),
          child: Container(
            height: 32,
            padding: const EdgeInsets.symmetric(horizontal: 10),
            decoration: BoxDecoration(border: Border.all(color: FoxColors.text, width: 1)),
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                if (dot != null)
                  Container(width: 6, height: 6, decoration: BoxDecoration(color: dot, shape: BoxShape.circle)),
                if (dot != null) const SizedBox(width: 8),
                const FoxLabel('Wingman', color: FoxColors.text),
              ],
            ),
          ),
        ),
      ),
    );
  }
}

/// Wingman's line at the foot of the other screens: what it is doing, what
/// it needs an answer to, or what it last said. Tapping it opens the chat.
class WingmanStrip extends StatelessWidget {
  const WingmanStrip({super.key, required this.wingman, required this.onTap});

  final WingmanController wingman;
  final VoidCallback onTap;

  /// Whether there is anything to show.
  static bool shows(WingmanController wingman) => wingman.busy || wingman.awaiting != null || wingman.unread;

  @override
  Widget build(BuildContext context) {
    final WingmanEntry? asking = wingman.awaiting;
    final String tag;
    final Color tone;
    final String line;
    if (asking != null) {
      tag = 'Wingman asks';
      tone = FoxColors.alert;
      line = 'Authorize: ${asking.text}';
    } else if (wingman.busy) {
      tag = 'Wingman';
      tone = FoxColors.ok;
      line = wingman.activity.isEmpty ? 'Working' : wingman.activity;
    } else {
      tag = 'Wingman';
      tone = FoxColors.ok;
      line = _lastWord(wingman);
    }
    return InkWell(
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 14, FoxSpace.page - 4, 14),
        child: Row(
          children: <Widget>[
            StatusTag(label: tag, color: tone),
            const SizedBox(width: 14),
            Expanded(
              child: Text(line, maxLines: 2, overflow: TextOverflow.ellipsis, style: FoxText.body),
            ),
            const SizedBox(width: 12),
            Text('→', style: FoxText.row.copyWith(color: FoxColors.muted)),
          ],
        ),
      ),
    );
  }

  static String _lastWord(WingmanController wingman) {
    for (final WingmanEntry entry in wingman.entries.reversed) {
      if (entry.kind == WingmanEntryKind.reply || entry.kind == WingmanEntryKind.notice) {
        return entry.text;
      }
    }
    return 'Standing by.';
  }
}

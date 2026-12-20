import 'package:flutter/material.dart';

import '../theme/fox_theme.dart';

/// One-pixel horizontal rule.
class Hairline extends StatelessWidget {
  const Hairline({super.key});

  @override
  Widget build(BuildContext context) {
    return Container(height: 1, color: FoxColors.line);
  }
}

/// Small uppercase monospace label.
class FoxLabel extends StatelessWidget {
  const FoxLabel(this.text, {super.key, this.color = FoxColors.muted});

  final String text;
  final Color color;

  @override
  Widget build(BuildContext context) {
    return Text(
      text.toUpperCase(),
      maxLines: 1,
      overflow: TextOverflow.ellipsis,
      style: FoxText.label.copyWith(color: color),
    );
  }
}

/// A label that can be tapped (used in the top bar).
class FoxTextAction extends StatelessWidget {
  const FoxTextAction({super.key, required this.label, required this.onTap, this.color = FoxColors.text});

  final String label;
  final VoidCallback? onTap;
  final Color color;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 4, vertical: 14),
        child: FoxLabel(label, color: onTap == null ? FoxColors.faint : color),
      ),
    );
  }
}

/// Status dot plus label, e.g. "● LINKED".
class StatusTag extends StatelessWidget {
  const StatusTag({super.key, required this.label, required this.color});

  final String label;
  final Color color;

  @override
  Widget build(BuildContext context) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: <Widget>[
        Container(width: 6, height: 6, decoration: BoxDecoration(color: color, shape: BoxShape.circle)),
        const SizedBox(width: 8),
        FoxLabel(label, color: FoxColors.text),
      ],
    );
  }
}

/// Top bar: something on the left, something on the right, a rule below.
/// While [busy], the progress line takes the rule's place.
class FoxTopBar extends StatelessWidget {
  const FoxTopBar({super.key, required this.left, this.right, this.busy = false});

  final Widget left;
  final Widget? right;
  final bool busy;

  @override
  Widget build(BuildContext context) {
    final Widget? trailing = right;
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: <Widget>[
        SizedBox(
          height: 52,
          child: Padding(
            padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page - 4),
            child: Row(
              children: <Widget>[
                Expanded(child: Align(alignment: Alignment.centerLeft, child: left)),
                if (trailing != null) trailing,
              ],
            ),
          ),
        ),
        if (busy) const LinearProgressIndicator(minHeight: 1) else const Hairline(),
      ],
    );
  }
}

/// Opens [page] over the current screen with the 160 ms cross-fade that
/// every screen change uses.
class FoxFadeRoute<T> extends PageRouteBuilder<T> {
  FoxFadeRoute(Widget page)
      : super(
          transitionDuration: const Duration(milliseconds: 160),
          reverseTransitionDuration: const Duration(milliseconds: 160),
          pageBuilder: (BuildContext context, Animation<double> animation, Animation<double> secondary) => page,
          transitionsBuilder: (
            BuildContext context,
            Animation<double> animation,
            Animation<double> secondary,
            Widget child,
          ) =>
              FadeTransition(opacity: animation, child: child),
        );
}

/// The wolf mark. The image is transparent around the head and between its
/// facets, so it sits directly on the page background.
class FoxLogo extends StatelessWidget {
  const FoxLogo({super.key, this.size = 24});

  /// Width and height in logical pixels.
  final double size;

  @override
  Widget build(BuildContext context) {
    return Image.asset(
      'assets/logo/wolf_mark.png',
      width: size,
      height: size,
      filterQuality: FilterQuality.medium,
      // Always shown next to the name, so a screen reader needs only the name.
      excludeFromSemantics: true,
    );
  }
}

/// The mark and the name, shown on the left of the top bar. When the right
/// of the bar is crowded (a long device name beside the Wingman link) the
/// name fades out at the edge instead of overflowing.
class FoxWordmark extends StatelessWidget {
  const FoxWordmark({super.key});

  @override
  Widget build(BuildContext context) {
    return const Padding(
      padding: EdgeInsets.symmetric(horizontal: 4),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: <Widget>[
          FoxLogo(size: 28),
          SizedBox(width: 10),
          Flexible(
            child: Text(
              'FOX ONE',
              maxLines: 1,
              softWrap: false,
              overflow: TextOverflow.fade,
              style: TextStyle(
                color: FoxColors.text,
                fontSize: 15,
                fontWeight: FontWeight.w700,
                letterSpacing: 3.2,
              ),
            ),
          ),
        ],
      ),
    );
  }
}

/// Page frame: top bar, scrolling body, optional fixed footer.
class FoxPage extends StatelessWidget {
  const FoxPage({super.key, required this.top, required this.body, this.footer});

  final Widget top;
  final Widget body;
  final Widget? footer;

  @override
  Widget build(BuildContext context) {
    final Widget? bottom = footer;
    return Scaffold(
      backgroundColor: FoxColors.bg,
      body: SafeArea(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            top,
            Expanded(child: body),
            if (bottom != null) const Hairline(),
            if (bottom != null) bottom,
          ],
        ),
      ),
    );
  }
}

/// Numbered list row: "01  Sub-GHz                →".
class IndexRow extends StatelessWidget {
  const IndexRow({
    super.key,
    required this.index,
    required this.title,
    this.detail,
    this.trailing = '→',
    this.onTap,
  });

  final int index;
  final String title;
  final String? detail;
  final String trailing;
  final VoidCallback? onTap;

  @override
  Widget build(BuildContext context) {
    final String? sub = detail;
    return InkWell(
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page, vertical: FoxSpace.rowV),
        child: Row(
          crossAxisAlignment: CrossAxisAlignment.center,
          children: <Widget>[
            SizedBox(width: 44, child: FoxLabel(index.toString().padLeft(2, '0'))),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Text(title, style: FoxText.row, maxLines: 2, overflow: TextOverflow.ellipsis),
                  if (sub != null) const SizedBox(height: 4),
                  if (sub != null) FoxLabel(sub),
                ],
              ),
            ),
            const SizedBox(width: 12),
            Text(trailing, style: FoxText.row.copyWith(color: onTap == null ? FoxColors.faint : FoxColors.muted)),
          ],
        ),
      ),
    );
  }
}

/// Rectangular button with an uppercase label. [filled] is the primary action.
class FoxButton extends StatelessWidget {
  const FoxButton({super.key, required this.label, required this.onPressed, this.filled = false});

  final String label;
  final VoidCallback? onPressed;
  final bool filled;

  @override
  Widget build(BuildContext context) {
    final bool enabled = onPressed != null;
    final Color edge = enabled ? FoxColors.text : FoxColors.faint;
    return Material(
      color: filled && enabled ? FoxColors.text : Colors.transparent,
      shape: RoundedRectangleBorder(side: BorderSide(color: edge, width: 1), borderRadius: BorderRadius.zero),
      child: InkWell(
        onTap: onPressed,
        child: Container(
          height: 48,
          alignment: Alignment.center,
          padding: const EdgeInsets.symmetric(horizontal: 18),
          child: FoxLabel(label, color: filled && enabled ? FoxColors.bg : edge),
        ),
      ),
    );
  }
}

/// A message strip for errors, shown above the footer.
class AlertStrip extends StatelessWidget {
  const AlertStrip({super.key, required this.message, this.onDismiss});

  final String message;
  final VoidCallback? onDismiss;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onDismiss,
      child: Container(
        width: double.infinity,
        padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page, vertical: 12),
        decoration: const BoxDecoration(border: Border(top: BorderSide(color: FoxColors.alert, width: 1))),
        child: Text(message, style: FoxText.body.copyWith(color: FoxColors.alert)),
      ),
    );
  }
}

import 'package:flutter/material.dart';

import '../device/fox_controller.dart';
import '../theme/fox_theme.dart';
import '../widgets/fox_widgets.dart';
import '../wingman/wingman_controller.dart';
import '../wingman/wingman_models.dart';
import 'wingman_screen.dart';

/// Wingman setup, from System on the launcher: download a model, choose the
/// one to use, and set the rules of engagement.
class WingmanSetupScreen extends StatefulWidget {
  const WingmanSetupScreen({super.key, required this.fox, required this.wingman, this.fromChat = false});

  final FoxController fox;
  final WingmanController wingman;

  /// Opened from the chat, so "Open Wingman" goes back rather than forward.
  final bool fromChat;

  @override
  State<WingmanSetupScreen> createState() => _WingmanSetupScreenState();
}

class _WingmanSetupScreenState extends State<WingmanSetupScreen> {
  /// The model the footer buttons act on.
  String? _focus;
  bool _confirmDelete = false;

  void _focusOn(WingmanModel model) {
    setState(() {
      _focus = model.id;
      _confirmDelete = false;
    });
  }

  void _openChat() {
    if (widget.fromChat) {
      Navigator.of(context).pop();
    } else {
      Navigator.of(context).pushReplacement(FoxFadeRoute<void>(WingmanScreen(fox: widget.fox, wingman: widget.wingman)));
    }
  }

  void _delete(WingmanModel model) {
    if (!_confirmDelete) {
      setState(() => _confirmDelete = true);
      return;
    }
    setState(() => _confirmDelete = false);
    widget.wingman.delete(model);
  }

  @override
  Widget build(BuildContext context) {
    return ListenableBuilder(
      listenable: widget.wingman,
      builder: (BuildContext context, Widget? child) => _page(context),
    );
  }

  Widget _page(BuildContext context) {
    final WingmanController wingman = widget.wingman;
    final WingmanModel focus = wingman.modelById(_focus) ?? wingman.selectedModel ?? wingman.catalog.first;
    final String? downloading = wingman.downloadingId;

    final List<Widget> rows = <Widget>[
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 36, FoxSpace.page, 12),
        child: Text('Arm your\nwingman.', style: FoxText.display),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 36),
        child: Text(
          'Wingman is an AI model that runs on this phone. It reads Fox One\'s screen and works its apps for you. '
          'Nothing you say leaves the phone.',
          style: TextStyle(color: FoxColors.muted, fontSize: 15, height: 1.45),
        ),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 10),
        child: FoxLabel('Model'),
      ),
      if (downloading != null)
        LinearProgressIndicator(value: wingman.downloadPercent / 100, minHeight: 1)
      else
        const Hairline(),
    ];

    for (int i = 0; i < wingman.catalog.length; i++) {
      final WingmanModel model = wingman.catalog[i];
      final bool onPhone = wingman.installed.contains(model.id);
      final (String, Color) status;
      if (downloading == model.id) {
        status = ('${wingman.downloadPercent}%', FoxColors.ok);
      } else if (onPhone && wingman.selectedId == model.id) {
        status = ('Selected', FoxColors.ok);
      } else if (onPhone) {
        status = ('On phone', FoxColors.muted);
      } else {
        status = ('Not downloaded', FoxColors.faint);
      }
      rows.add(_ChoiceRow(
        index: i + 1,
        title: model.name,
        detail: '${model.size} · ${model.note}',
        status: status,
        focused: model.id == focus.id,
        onTap: () => _focusOn(model),
      ));
      rows.add(const Hairline());
    }

    rows.addAll(<Widget>[
      Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 14, FoxSpace.page, 40),
        child: Text(
          'A model downloads once, so use Wi-Fi. After that Wingman needs no connection.',
          style: FoxText.body.copyWith(color: FoxColors.muted),
        ),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 10),
        child: FoxLabel('Rules of engagement'),
      ),
      const Hairline(),
      _ChoiceRow(
        index: 1,
        title: 'Weapons tight',
        detail: 'Asks before it selects, presses, sets or types',
        status: wingman.rules == WingmanRules.tight ? ('In force', FoxColors.ok) : null,
        onTap: () => wingman.setRules(WingmanRules.tight),
      ),
      const Hairline(),
      _ChoiceRow(
        index: 2,
        title: 'Weapons free',
        detail: 'Acts without asking',
        status: wingman.rules == WingmanRules.free ? ('In force', FoxColors.ok) : null,
        onTap: () => wingman.setRules(WingmanRules.free),
      ),
      const Hairline(),
      const SizedBox(height: 32),
    ]);

    final bool onPhone = wingman.installed.contains(focus.id);
    final bool selected = wingman.selectedId == focus.id && onPhone;
    final List<Widget> buttons;
    if (downloading == focus.id) {
      buttons = <Widget>[Expanded(child: FoxButton(label: 'Cancel download', onPressed: wingman.cancelDownload))];
    } else if (!onPhone) {
      buttons = <Widget>[
        Expanded(
          child: FoxButton(
            label: 'Download ${focus.size}',
            filled: true,
            onPressed: downloading == null ? () => wingman.download(focus) : null,
          ),
        ),
      ];
    } else {
      buttons = <Widget>[
        Expanded(
          child: FoxButton(
            label: _confirmDelete ? 'Tap again to delete' : 'Delete',
            onPressed: () => _delete(focus),
          ),
        ),
        const SizedBox(width: 12),
        Expanded(
          child: FoxButton(
            label: selected ? 'Open Wingman' : 'Select',
            filled: true,
            onPressed: selected ? _openChat : () => wingman.select(focus),
          ),
        ),
      ];
    }

    final String? error = wingman.modelError;
    return FoxPage(
      top: FoxTopBar(
        left: Row(
          mainAxisSize: MainAxisSize.min,
          children: <Widget>[
            FoxTextAction(label: '‹ Back', onTap: () => Navigator.of(context).maybePop()),
            const SizedBox(width: 12),
            const Flexible(child: FoxLabel('Wingman setup')),
          ],
        ),
        right: StatusTag(
          label: wingman.armed ? 'Armed' : 'Not armed',
          color: wingman.armed ? FoxColors.ok : FoxColors.faint,
        ),
      ),
      body: ListView(children: rows),
      footer: Column(
        mainAxisSize: MainAxisSize.min,
        children: <Widget>[
          if (error != null) AlertStrip(message: error, onDismiss: wingman.clearModelError),
          Padding(
            padding: const EdgeInsets.all(FoxSpace.page),
            child: Row(children: buttons),
          ),
        ],
      ),
    );
  }
}

/// A numbered choice: a title, a detail line and, on the right, its state.
/// The focused row (the one the footer acts on) sits on `surface`.
class _ChoiceRow extends StatelessWidget {
  const _ChoiceRow({
    required this.index,
    required this.title,
    required this.detail,
    required this.onTap,
    this.status,
    this.focused = false,
  });

  final int index;
  final String title;
  final String detail;
  final (String, Color)? status;
  final bool focused;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final (String, Color)? tag = status;
    return Material(
      color: focused ? FoxColors.surface : Colors.transparent,
      child: InkWell(
        onTap: onTap,
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page, vertical: FoxSpace.rowV),
          child: Row(
            children: <Widget>[
              SizedBox(width: 44, child: FoxLabel(index.toString().padLeft(2, '0'))),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: <Widget>[
                    Text(title, style: FoxText.row, maxLines: 2, overflow: TextOverflow.ellipsis),
                    const SizedBox(height: 4),
                    FoxLabel(detail),
                  ],
                ),
              ),
              if (tag != null) const SizedBox(width: 12),
              if (tag != null) StatusTag(label: tag.$1, color: tag.$2),
            ],
          ),
        ),
      ),
    );
  }
}

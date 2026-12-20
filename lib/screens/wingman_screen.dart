import 'package:flutter/material.dart';

import '../device/fox_controller.dart';
import '../theme/fox_theme.dart';
import '../widgets/fox_widgets.dart';
import '../wingman/wingman_controller.dart';
import '../wingman/wingman_models.dart';
import 'wingman_setup_screen.dart';

/// Opens the Wingman chat, or its setup while no model is ready.
void openWingman(BuildContext context, FoxController fox, WingmanController wingman) {
  Navigator.of(context).push(FoxFadeRoute<void>(
    wingman.armed ? WingmanScreen(fox: fox, wingman: wingman) : WingmanSetupScreen(fox: fox, wingman: wingman),
  ));
}

/// Opens Wingman setup: models and rules of engagement.
void openWingmanSetup(BuildContext context, FoxController fox, WingmanController wingman) {
  Navigator.of(context).push(FoxFadeRoute<void>(WingmanSetupScreen(fox: fox, wingman: wingman)));
}

/// The conversation with Wingman. Orders go in at the foot; each tool the
/// model uses shows as a line with its outcome, so the operator sees exactly
/// what was done to Fox One.
class WingmanScreen extends StatefulWidget {
  const WingmanScreen({super.key, required this.fox, required this.wingman});

  final FoxController fox;
  final WingmanController wingman;

  @override
  State<WingmanScreen> createState() => _WingmanScreenState();
}

class _WingmanScreenState extends State<WingmanScreen> {
  static const List<String> _drills = <String>[
    'Report device status',
    'Check both Sub-GHz radios',
    'Measure the signal at 868.35 MHz',
    'Read an NFC card',
    'What is saved on the SD card?',
  ];

  final TextEditingController _input = TextEditingController();
  final ScrollController _scroll = ScrollController();
  int _shownEntries = 0;

  @override
  void initState() {
    super.initState();
    // After the first frame: telling the controller notifies the screens
    // under this one, which must not rebuild while this one builds.
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted) {
        widget.wingman.chatOpened();
      }
    });
  }

  @override
  void dispose() {
    widget.wingman.chatClosed();
    _input.dispose();
    _scroll.dispose();
    super.dispose();
  }

  void _send([String? text]) {
    final String order = (text ?? _input.text).trim();
    if (order.isEmpty) {
      return;
    }
    _input.clear();
    widget.wingman.send(order);
  }

  void _showDevice() {
    Navigator.of(context).popUntil((Route<dynamic> route) => route.isFirst);
  }

  void _followConversation() {
    final int count = widget.wingman.entries.length;
    if (count == 0) {
      // The briefing reads from the top.
      _shownEntries = 0;
      return;
    }
    final bool atBottom = !_scroll.hasClients || _scroll.position.extentAfter < 80;
    if (count == _shownEntries && !atBottom) {
      // The operator scrolled up to read; leave them there.
      return;
    }
    _shownEntries = count;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted && _scroll.hasClients) {
        _scroll.jumpTo(_scroll.position.maxScrollExtent);
      }
    });
  }

  @override
  Widget build(BuildContext context) {
    return ListenableBuilder(
      listenable: Listenable.merge(<Listenable>[widget.fox, widget.wingman]),
      builder: (BuildContext context, Widget? child) => _page(context),
    );
  }

  Widget _page(BuildContext context) {
    final WingmanController wingman = widget.wingman;
    final FoxController fox = widget.fox;
    final bool warming = wingman.engineState == WingmanEngineState.warming;
    final bool canType = wingman.armed && !wingman.busy;
    final String? running = fox.runningApp;
    _followConversation();

    final String hint;
    if (!wingman.armed) {
      hint = 'Choose a model first';
    } else if (wingman.busy) {
      hint = 'Working';
    } else if (warming) {
      hint = 'Warming up';
    } else {
      hint = 'Give an order';
    }

    return FoxPage(
      top: FoxTopBar(
        busy: wingman.busy || warming,
        left: Row(
          mainAxisSize: MainAxisSize.min,
          children: <Widget>[
            FoxTextAction(label: '‹ Back', onTap: () => Navigator.of(context).maybePop()),
            const SizedBox(width: 12),
            const Flexible(child: FoxLabel('Wingman')),
          ],
        ),
        right: FoxTextAction(
          label: 'New sortie',
          onTap: wingman.entries.isEmpty || wingman.busy ? null : wingman.newSortie,
        ),
      ),
      body: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          _StatusRow(wingman: wingman, onTap: () => _openSetup(context)),
          const Hairline(),
          Expanded(
            child: ListView(
              controller: _scroll,
              children: wingman.entries.isEmpty ? _briefing(canType) : _log(wingman),
            ),
          ),
        ],
      ),
      footer: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          if (wingman.engineState == WingmanEngineState.fault && wingman.engineError != null)
            AlertStrip(message: '${wingman.engineError} Tap to try again.', onDismiss: wingman.warmUp),
          if (running != null)
            _DeviceRow(appName: fox.appName(running), onTap: _showDevice),
          if (running != null) const Hairline(),
          Padding(
            padding: const EdgeInsets.fromLTRB(FoxSpace.page, 8, FoxSpace.page, FoxSpace.page),
            child: Row(
              crossAxisAlignment: CrossAxisAlignment.end,
              children: <Widget>[
                Expanded(
                  child: TextField(
                    controller: _input,
                    enabled: canType,
                    minLines: 1,
                    maxLines: 4,
                    keyboardType: TextInputType.text,
                    textInputAction: TextInputAction.send,
                    onSubmitted: (String _) => _send(),
                    style: FoxText.mono.copyWith(fontSize: 16),
                    cursorColor: FoxColors.text,
                    decoration: InputDecoration(
                      hintText: hint,
                      hintStyle: FoxText.mono.copyWith(fontSize: 16, color: FoxColors.muted),
                      isDense: true,
                      contentPadding: const EdgeInsets.symmetric(vertical: 14),
                      enabledBorder: const UnderlineInputBorder(borderSide: BorderSide(color: FoxColors.line)),
                      disabledBorder: const UnderlineInputBorder(borderSide: BorderSide(color: FoxColors.line)),
                      focusedBorder: const UnderlineInputBorder(borderSide: BorderSide(color: FoxColors.text)),
                    ),
                  ),
                ),
                const SizedBox(width: 12),
                SizedBox(
                  width: 108,
                  child: wingman.busy
                      ? FoxButton(label: 'Abort', onPressed: wingman.abort)
                      : FoxButton(label: 'Send', filled: true, onPressed: canType ? _send : null),
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  void _openSetup(BuildContext context) {
    Navigator.of(context).push(FoxFadeRoute<void>(
      WingmanSetupScreen(fox: widget.fox, wingman: widget.wingman, fromChat: true),
    ));
  }

  List<Widget> _briefing(bool canType) {
    return <Widget>[
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 36, FoxSpace.page, 12),
        child: Text('Standing by.', style: FoxText.display),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 36),
        child: Text(
          'Give an order in plain words. Wingman runs on this phone, reads Fox One\'s screen and works its apps for you.',
          style: TextStyle(color: FoxColors.muted, fontSize: 15, height: 1.45),
        ),
      ),
      const Padding(
        padding: EdgeInsets.fromLTRB(FoxSpace.page, 0, FoxSpace.page, 10),
        child: FoxLabel('Drills'),
      ),
      const Hairline(),
      for (int i = 0; i < _drills.length; i++) ...<Widget>[
        IndexRow(index: i + 1, title: _drills[i], onTap: canType ? () => _send(_drills[i]) : null),
        const Hairline(),
      ],
    ];
  }

  List<Widget> _log(WingmanController wingman) {
    final List<Widget> out = <Widget>[];
    for (final WingmanEntry entry in wingman.entries) {
      final Widget? row = switch (entry.kind) {
        WingmanEntryKind.order => _Said(who: 'You', text: entry.text),
        WingmanEntryKind.reply => entry.text.isEmpty ? null : _Said(who: 'Wingman', text: entry.text),
        WingmanEntryKind.action => _ActionRow(entry: entry, wingman: wingman),
        WingmanEntryKind.notice => Padding(
            padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page, vertical: 14),
            child: Text(
              entry.text,
              style: FoxText.body.copyWith(color: entry.alert ? FoxColors.alert : FoxColors.muted),
            ),
          ),
      };
      if (row != null) {
        out.add(row);
        out.add(const Hairline());
      }
    }
    out.add(const SizedBox(height: 24));
    return out;
  }
}

/// Wingman's state, the model and the rules in force. Opens setup.
class _StatusRow extends StatelessWidget {
  const _StatusRow({required this.wingman, required this.onTap});

  final WingmanController wingman;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final (String word, Color tone) = _status(wingman);
    final WingmanModel? model = wingman.selectedModel;
    final String rules = wingman.rules == WingmanRules.tight ? 'Weapons tight' : 'Weapons free';
    return InkWell(
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 14, FoxSpace.page - 4, 14),
        child: Row(
          children: <Widget>[
            StatusTag(label: word, color: tone),
            const SizedBox(width: 12),
            Expanded(
              child: Align(
                alignment: Alignment.centerRight,
                child: FoxLabel('${model?.name ?? 'No model'} · $rules'),
              ),
            ),
            const SizedBox(width: 8),
            Text('→', style: FoxText.row.copyWith(color: FoxColors.muted)),
          ],
        ),
      ),
    );
  }

  static (String, Color) _status(WingmanController wingman) {
    if (!wingman.armed) {
      return ('Not armed', FoxColors.faint);
    }
    if (wingman.awaiting != null) {
      return ('Awaiting orders', FoxColors.alert);
    }
    if (wingman.busy) {
      return ('Engaged', FoxColors.ok);
    }
    switch (wingman.engineState) {
      case WingmanEngineState.warming:
        return ('Warming up', FoxColors.muted);
      case WingmanEngineState.fault:
        return ('Fault', FoxColors.alert);
      case WingmanEngineState.idle:
      case WingmanEngineState.ready:
        return ('Standing by', FoxColors.ok);
    }
  }
}

/// Something said, by the operator or by Wingman.
class _Said extends StatelessWidget {
  const _Said({required this.who, required this.text});

  final String who;
  final String text;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(FoxSpace.page, 18, FoxSpace.page, 18),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: <Widget>[
          FoxLabel(who),
          const SizedBox(height: 6),
          SelectableText(text, style: FoxText.body.copyWith(fontSize: 17)),
        ],
      ),
    );
  }
}

/// One tool Wingman used: what, how it went, and what Fox One answered.
/// Under weapons tight an engaging action waits here for the operator.
class _ActionRow extends StatelessWidget {
  const _ActionRow({required this.entry, required this.wingman});

  final WingmanEntry entry;
  final WingmanController wingman;

  @override
  Widget build(BuildContext context) {
    final (String word, Color tone) = switch (entry.status) {
      WingmanActionStatus.awaiting => ('Awaiting', FoxColors.alert),
      WingmanActionStatus.done => ('Done', FoxColors.ok),
      WingmanActionStatus.failed => ('Failed', FoxColors.alert),
      WingmanActionStatus.denied => ('Denied', FoxColors.faint),
      WingmanActionStatus.running || null => ('Running', FoxColors.muted),
    };
    final String? output = entry.output;
    final bool asking = entry.status == WingmanActionStatus.awaiting && identical(wingman.awaiting, entry);
    return Padding(
      padding: const EdgeInsets.fromLTRB(FoxSpace.page, 14, FoxSpace.page, 14),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          Row(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: <Widget>[
              Expanded(child: Text('› ${entry.text}', style: FoxText.mono)),
              const SizedBox(width: 12),
              Padding(padding: const EdgeInsets.only(top: 3), child: StatusTag(label: word, color: tone)),
            ],
          ),
          if (output != null && output.isNotEmpty)
            Padding(
              padding: const EdgeInsets.only(top: 8, left: 14),
              child: SelectableText(output, style: FoxText.mono.copyWith(fontSize: 13, color: FoxColors.muted)),
            ),
          if (asking)
            Padding(
              padding: const EdgeInsets.only(top: 16),
              child: Row(
                children: <Widget>[
                  Expanded(child: FoxButton(label: 'Deny', onPressed: () => wingman.authorize(false))),
                  const SizedBox(width: 12),
                  Expanded(child: FoxButton(label: 'Authorize', filled: true, onPressed: () => wingman.authorize(true))),
                ],
              ),
            ),
        ],
      ),
    );
  }
}

/// Shown while an app is open on Fox One: one tap to see its screen.
class _DeviceRow extends StatelessWidget {
  const _DeviceRow({required this.appName, required this.onTap});

  final String appName;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 14, FoxSpace.page - 4, 14),
        child: Row(
          children: <Widget>[
            Expanded(child: StatusTag(label: '$appName open', color: FoxColors.ok)),
            const FoxLabel('View screen', color: FoxColors.text),
            const SizedBox(width: 8),
            Text('→', style: FoxText.row.copyWith(color: FoxColors.muted)),
          ],
        ),
      ),
    );
  }
}

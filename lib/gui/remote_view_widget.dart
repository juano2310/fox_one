import 'dart:convert';

import 'package:flutter/material.dart';

import '../protocol/messages.dart';
import '../theme/fox_theme.dart';
import '../widgets/fox_widgets.dart';

/// Sends input for the current view back to the firmware.
typedef GuiEventSink = void Function(String type, [Map<String, Object?> fields]);

/// Renders whatever view the firmware GUI service described.
///
/// Each firmware view module (applications/services/gui/modules) has one
/// renderer here, keyed by the `type` field:
///
///   submenu, dialog, popup, text_input, var_list, text_box, loading
class RemoteViewWidget extends StatelessWidget {
  const RemoteViewWidget({super.key, required this.view, required this.onEvent});

  final RemoteView view;
  final GuiEventSink onEvent;

  @override
  Widget build(BuildContext context) {
    switch (view.type) {
      case 'submenu':
        return _SubmenuView(view: view, onEvent: onEvent);
      case 'dialog':
        return _DialogView(view: view, onEvent: onEvent);
      case 'popup':
        return _PopupView(view: view, onEvent: onEvent);
      case 'text_input':
        // Keyed by view id so each new prompt starts with its own text.
        return _TextInputView(key: ValueKey<int>(view.vid), view: view, onEvent: onEvent);
      case 'var_list':
        return _VarListView(view: view, onEvent: onEvent);
      case 'text_box':
        return _TextBoxView(view: view);
      case 'loading':
        return _LoadingView(view: view);
      default:
        return _UnknownView(view: view);
    }
  }
}

class _Header extends StatelessWidget {
  const _Header(this.text);

  final String text;

  @override
  Widget build(BuildContext context) {
    if (text.isEmpty) {
      return const SizedBox(height: FoxSpace.page);
    }
    return Padding(
      padding: const EdgeInsets.fromLTRB(FoxSpace.page, 28, FoxSpace.page, 24),
      child: Text(text, style: FoxText.display),
    );
  }
}

class _SubmenuView extends StatelessWidget {
  const _SubmenuView({required this.view, required this.onEvent});

  final RemoteView view;
  final GuiEventSink onEvent;

  @override
  Widget build(BuildContext context) {
    final List<Map<String, dynamic>> items = view.items;
    return ListView.builder(
      itemCount: items.length * 2 + 2,
      itemBuilder: (BuildContext context, int position) {
        if (position == 0) {
          return _Header(view.header);
        }
        if (position.isOdd) {
          return const Hairline();
        }
        final int row = position ~/ 2 - 1;
        final Map<String, dynamic> item = items[row];
        return IndexRow(
          index: row + 1,
          title: itemString(item, 'l'),
          onTap: () => onEvent('select', <String, Object?>{'i': itemInt(item, 'i', row)}),
        );
      },
    );
  }
}

class _DialogView extends StatelessWidget {
  const _DialogView({required this.view, required this.onEvent});

  final RemoteView view;
  final GuiEventSink onEvent;

  @override
  Widget build(BuildContext context) {
    final List<Widget> buttons = <Widget>[];
    void addButton(String key, bool primary) {
      final String? label = view.stringOrNull(key);
      if (label == null) {
        return;
      }
      if (buttons.isNotEmpty) {
        buttons.add(const SizedBox(width: 12));
      }
      buttons.add(Expanded(
        child: FoxButton(
          label: label,
          filled: primary,
          onPressed: () => onEvent('button', <String, Object?>{'b': key}),
        ),
      ));
    }

    addButton('left', false);
    addButton('center', true);
    addButton('right', false);

    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        Expanded(
          child: SingleChildScrollView(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: <Widget>[
                _Header(view.header),
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page),
                  child: Text(view.text, style: FoxText.body.copyWith(fontSize: 17)),
                ),
              ],
            ),
          ),
        ),
        if (buttons.isNotEmpty)
          Padding(
            padding: const EdgeInsets.all(FoxSpace.page),
            child: Row(children: buttons),
          ),
      ],
    );
  }
}

class _PopupView extends StatelessWidget {
  const _PopupView({required this.view, required this.onEvent});

  final RemoteView view;
  final GuiEventSink onEvent;

  @override
  Widget build(BuildContext context) {
    final String icon = view.stringOrNull('icon') ?? 'info';
    final Color tone = icon == 'error' ? FoxColors.alert : (icon == 'ok' ? FoxColors.ok : FoxColors.muted);
    final String tag = icon == 'error' ? 'Failed' : (icon == 'ok' ? 'Done' : 'Notice');
    return InkWell(
      onTap: () => onEvent('ok'),
      child: Padding(
        padding: const EdgeInsets.all(FoxSpace.page),
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            StatusTag(label: tag, color: tone),
            const SizedBox(height: 20),
            Text(view.header, style: FoxText.display),
            const SizedBox(height: 16),
            Text(view.text, style: FoxText.mono.copyWith(fontSize: 16)),
            const SizedBox(height: 40),
            const FoxLabel('Tap to continue'),
          ],
        ),
      ),
    );
  }
}

class _TextInputView extends StatefulWidget {
  const _TextInputView({super.key, required this.view, required this.onEvent});

  final RemoteView view;
  final GuiEventSink onEvent;

  @override
  State<_TextInputView> createState() => _TextInputViewState();
}

class _TextInputViewState extends State<_TextInputView> {
  late final TextEditingController _controller;

  @override
  void initState() {
    super.initState();
    _controller = TextEditingController(text: widget.view.text);
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  void _submit() {
    widget.onEvent('text', <String, Object?>{'v': _controller.text});
  }

  @override
  Widget build(BuildContext context) {
    final int maxLength = widget.view.intOf('max', 32);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        _Header(widget.view.header),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page),
          child: TextField(
            controller: _controller,
            autofocus: true,
            maxLength: maxLength > 0 ? maxLength : null,
            style: FoxText.mono.copyWith(fontSize: 20),
            cursorColor: FoxColors.text,
            textInputAction: TextInputAction.done,
            onSubmitted: (String _) => _submit(),
            decoration: const InputDecoration(
              counterStyle: FoxText.label,
              enabledBorder: UnderlineInputBorder(borderSide: BorderSide(color: FoxColors.line)),
              focusedBorder: UnderlineInputBorder(borderSide: BorderSide(color: FoxColors.text)),
            ),
          ),
        ),
        const Spacer(),
        Padding(
          padding: const EdgeInsets.all(FoxSpace.page),
          child: FoxButton(label: 'Save', filled: true, onPressed: _submit),
        ),
      ],
    );
  }
}

class _VarListView extends StatelessWidget {
  const _VarListView({required this.view, required this.onEvent});

  final RemoteView view;
  final GuiEventSink onEvent;

  @override
  Widget build(BuildContext context) {
    final List<Map<String, dynamic>> items = view.items;
    final List<Widget> rows = <Widget>[_Header(view.header), const Hairline()];
    for (int i = 0; i < items.length; i++) {
      final Map<String, dynamic> item = items[i];
      final int count = itemInt(item, 'n', 1);
      final int current = itemInt(item, 'c', 0);
      final bool adjustable = count > 1;
      final List<String>? values = itemValues(item);
      final Widget value = Padding(
        padding: const EdgeInsets.symmetric(horizontal: 6),
        child: Text(itemString(item, 'v'), style: FoxText.mono.copyWith(fontSize: 16)),
      );
      rows.add(Padding(
        padding: const EdgeInsets.fromLTRB(FoxSpace.page, 6, FoxSpace.page - 12, 6),
        child: Row(
          children: <Widget>[
            Expanded(
              child: InkWell(
                onTap: () => onEvent('select', <String, Object?>{'i': i}),
                child: Padding(
                  padding: const EdgeInsets.symmetric(vertical: 14),
                  child: FoxLabel(itemString(item, 'l')),
                ),
              ),
            ),
            if (adjustable)
              _Stepper(
                glyph: '‹',
                onTap: () => onEvent('change', <String, Object?>{'i': i, 'c': (current - 1 + count) % count}),
              ),
            // A row that names its values opens them all on a tap: one choice
            // is one step, not a walk through the values in between.
            if (values != null)
              InkWell(
                onTap: () => _pick(context, i, itemString(item, 'l'), values, current),
                child: Padding(padding: const EdgeInsets.symmetric(vertical: 12), child: value),
              )
            else
              value,
            if (adjustable)
              _Stepper(
                glyph: '›',
                onTap: () => onEvent('change', <String, Object?>{'i': i, 'c': (current + 1) % count}),
              )
            else
              const SizedBox(width: 12),
          ],
        ),
      ));
      rows.add(const Hairline());
    }
    return ListView(children: rows);
  }

  Future<void> _pick(BuildContext context, int row, String label, List<String> values, int current) async {
    final int? chosen = await showModalBottomSheet<int>(
      context: context,
      backgroundColor: FoxColors.surface,
      shape: const RoundedRectangleBorder(),
      builder: (BuildContext context) {
        return SafeArea(
          child: ListView(
            shrinkWrap: true,
            children: <Widget>[
              Padding(
                padding: const EdgeInsets.fromLTRB(FoxSpace.page, 20, FoxSpace.page, 12),
                child: FoxLabel(label),
              ),
              const Hairline(),
              for (int i = 0; i < values.length; i++) ...<Widget>[
                InkWell(
                  onTap: () => Navigator.of(context).pop(i),
                  child: Padding(
                    padding: const EdgeInsets.symmetric(horizontal: FoxSpace.page, vertical: 16),
                    child: Row(
                      children: <Widget>[
                        Expanded(child: Text(values[i], style: FoxText.mono.copyWith(fontSize: 16))),
                        if (i == current) const Text('●', style: TextStyle(color: FoxColors.ok, fontSize: 10)),
                      ],
                    ),
                  ),
                ),
                const Hairline(),
              ],
            ],
          ),
        );
      },
    );
    if (chosen != null && chosen != current) {
      onEvent('change', <String, Object?>{'i': row, 'c': chosen});
    }
  }
}

class _Stepper extends StatelessWidget {
  const _Stepper({required this.glyph, required this.onTap});

  final String glyph;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: SizedBox(
        width: 40,
        height: 44,
        child: Center(child: Text(glyph, style: FoxText.row.copyWith(color: FoxColors.muted, fontSize: 26))),
      ),
    );
  }
}

class _TextBoxView extends StatelessWidget {
  const _TextBoxView({required this.view});

  final RemoteView view;

  @override
  Widget build(BuildContext context) {
    return ListView(
      children: <Widget>[
        _Header(view.header),
        const Hairline(),
        Padding(
          padding: const EdgeInsets.all(FoxSpace.page),
          child: SelectableText(view.text, style: FoxText.mono),
        ),
      ],
    );
  }
}

class _LoadingView extends StatelessWidget {
  const _LoadingView({required this.view});

  final RemoteView view;

  @override
  Widget build(BuildContext context) {
    final String text = view.text.isEmpty ? 'Working' : view.text;
    return Padding(
      padding: const EdgeInsets.all(FoxSpace.page),
      child: Column(
        mainAxisAlignment: MainAxisAlignment.center,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: <Widget>[
          Text(text, style: FoxText.title),
          const SizedBox(height: 24),
          const LinearProgressIndicator(minHeight: 1),
        ],
      ),
    );
  }
}

class _UnknownView extends StatelessWidget {
  const _UnknownView({required this.view});

  final RemoteView view;

  @override
  Widget build(BuildContext context) {
    return ListView(
      padding: const EdgeInsets.all(FoxSpace.page),
      children: <Widget>[
        FoxLabel('Unsupported view: ${view.type}', color: FoxColors.alert),
        const SizedBox(height: 12),
        const Text('Update the app to show this screen.', style: FoxText.body),
        const SizedBox(height: 20),
        Text(const JsonEncoder.withIndent('  ').convert(view.data), style: FoxText.mono),
      ],
    );
  }
}

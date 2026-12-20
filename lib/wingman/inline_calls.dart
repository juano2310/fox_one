import 'dart:convert';

import 'wingman_engine.dart';

/// Small models sometimes write a tool call out as text instead of emitting
/// it as a call. This finds those calls so they still run. Two shapes:
///
///     <|tool_call>call:open_app{app:<|"|>subghz<|"|>}<tool_call|>   (Gemma 4 tokens)
///     {"name": "open_app", "arguments": {"app": "subghz"}}          (JSON, also fenced)
///
/// Only names in [known] count, so ordinary text with braces is left alone.
List<WingmanCall> parseInlineCalls(String text, Set<String> known) {
  final List<WingmanCall> calls = <WingmanCall>[];
  for (final RegExpMatch match in _gemmaCall.allMatches(text)) {
    final String name = match.group(1)!;
    if (known.contains(name)) {
      calls.add(WingmanCall(name, _gemmaArgs(match.group(2) ?? '')));
    }
  }
  if (calls.isNotEmpty) {
    return calls;
  }
  for (final String fragment in _jsonObjects(text)) {
    Object? decoded;
    try {
      decoded = jsonDecode(fragment);
    } on FormatException {
      continue;
    }
    _harvest(decoded, known, calls);
  }
  return calls;
}

/// Text with the call syntax and stray Gemma tokens removed: what is left is
/// meant for the operator.
String stripCallSyntax(String text) {
  return text
      .replaceAll(_gemmaBlock, '')
      .replaceAll(_stray, '')
      .replaceAll(_escape, '')
      .trim();
}

final RegExp _gemmaCall = RegExp(
  r'call:(\w+)\s*\{(.*?)\}(?=\s*(?:<tool_call\|>|<\|tool_call>|call:|$))',
  dotAll: true,
);
final RegExp _gemmaBlock = RegExp(r'<\|tool_call>.*?(?:<tool_call\|>|$)', dotAll: true);
final RegExp _stray = RegExp(r'<\|?(?:tool_call|tool_response|end_of_turn|start_of_turn|eos|bos|turn)\|?>');
final RegExp _escape = RegExp(r'<\|?"\|>');

// key:<|"|>text<|"|>, key:"text", or key:scalar
final RegExp _gemmaArg = RegExp(
  r'(\w+)\s*:\s*(?:<\|?"\|>(.*?)<\|?"\|>|"((?:[^"\\]|\\.)*)"|([^,}]+))',
  dotAll: true,
);

Map<String, dynamic> _gemmaArgs(String body) {
  final Map<String, dynamic> args = <String, dynamic>{};
  for (final RegExpMatch match in _gemmaArg.allMatches(body)) {
    final String key = match.group(1)!;
    final String? quoted = match.group(2) ?? match.group(3);
    args[key] = quoted ?? _scalar(match.group(4)!.trim());
  }
  return args;
}

Object _scalar(String raw) {
  if (raw == 'true') {
    return true;
  }
  if (raw == 'false') {
    return false;
  }
  return int.tryParse(raw) ?? double.tryParse(raw) ?? raw;
}

void _harvest(Object? node, Set<String> known, List<WingmanCall> out) {
  if (node is List) {
    for (final Object? item in node) {
      _harvest(item, known, out);
    }
    return;
  }
  if (node is! Map) {
    return;
  }
  final Object? nested = node['tool_calls'];
  if (nested != null) {
    _harvest(nested, known, out);
    return;
  }
  Object? name = node['name'] ?? node['tool'] ?? node['tool_name'];
  Object? args = node['arguments'] ?? node['parameters'] ?? node['args'] ?? node['input'];
  final Object? function = node['function'];
  if (function is Map) {
    name = function['name'];
    args = function['arguments'] ?? function['parameters'];
  }
  if (name is! String || !known.contains(name)) {
    return;
  }
  if (args is String) {
    try {
      args = jsonDecode(args);
    } on FormatException {
      args = null;
    }
  }
  final Map<String, dynamic> clean = <String, dynamic>{};
  if (args is Map) {
    args.forEach((Object? key, Object? value) {
      clean['$key'] = value is String ? value.replaceAll(_escape, '') : value;
    });
  }
  out.add(WingmanCall(name, clean));
}

/// Top-level `{...}` spans of [text], skipping braces inside string literals.
Iterable<String> _jsonObjects(String text) sync* {
  int depth = 0;
  int start = -1;
  bool inString = false;
  bool escape = false;
  for (int i = 0; i < text.length; i++) {
    final String c = text[i];
    if (inString) {
      if (escape) {
        escape = false;
      } else if (c == r'\') {
        escape = true;
      } else if (c == '"') {
        inString = false;
      }
      continue;
    }
    if (c == '"' && depth > 0) {
      inString = true;
    } else if (c == '{') {
      if (depth == 0) {
        start = i;
      }
      depth++;
    } else if (c == '}' && depth > 0) {
      depth--;
      if (depth == 0 && start >= 0) {
        yield text.substring(start, i + 1);
        start = -1;
      }
    }
  }
}

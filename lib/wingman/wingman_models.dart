/// The models Wingman can download. All are Gemma 4 in LiteRT-LM format
/// (`.litertlm`), from litert-community on Hugging Face: the same files the
/// localhost app uses. Gemma 4 has native function calling, which is what
/// lets it drive Fox One through the tools in fox_toolbox.dart.
class WingmanModel {
  const WingmanModel({
    required this.id,
    required this.name,
    required this.size,
    required this.note,
    required this.url,
  });

  /// File name; flutter_edge_ai uses it as the model's id.
  final String id;
  final String name;

  /// Download size, as shown to the operator.
  final String size;

  /// One short phrase on when to pick it.
  final String note;
  final String url;
}

const List<WingmanModel> kWingmanModels = <WingmanModel>[
  WingmanModel(
    id: 'gemma-4-E2B-it.litertlm',
    name: 'Gemma 4 E2B',
    size: '2.6 GB',
    note: 'Faster, less memory',
    url: 'https://huggingface.co/litert-community/gemma-4-E2B-it-litert-lm/resolve/main/gemma-4-E2B-it.litertlm',
  ),
  WingmanModel(
    id: 'gemma-4-E4B-it.litertlm',
    name: 'Gemma 4 E4B',
    size: '3.7 GB',
    note: 'Sharper, needs a recent phone',
    url: 'https://huggingface.co/litert-community/gemma-4-E4B-it-litert-lm/resolve/main/gemma-4-E4B-it.litertlm',
  ),
];

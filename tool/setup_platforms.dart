// Finishes the Android and iOS projects that `flutter create .` generates:
// the Bluetooth permissions the app needs, what Wingman's model runtime needs
// (network, GPU libraries, iOS 15), the app's name, and the wolf launcher
// icons from tool/icons.
//
//   flutter create --platforms=android,ios --org dev.foxone .
//   dart run tool/setup_platforms.dart
//
// Safe to run more than once: entries that are already there are left alone
// and the icons are simply copied again.
import 'dart:io';

const String _androidPermissions = '''
    <!-- Fox One: Bluetooth LE link to the device -->
    <uses-permission android:name="android.permission.BLUETOOTH_SCAN" android:usesPermissionFlags="neverForLocation" />
    <uses-permission android:name="android.permission.BLUETOOTH_CONNECT" />
    <uses-permission android:name="android.permission.BLUETOOTH" android:maxSdkVersion="30" />
    <uses-permission android:name="android.permission.BLUETOOTH_ADMIN" android:maxSdkVersion="30" />
    <uses-permission android:name="android.permission.ACCESS_FINE_LOCATION" android:maxSdkVersion="30" />
    <uses-feature android:name="android.hardware.bluetooth_le" android:required="true" />
''';

// Wingman (lib/wingman/): the model download needs the network in release
// builds, and the OpenCL libraries let the model run on the GPU.
const String _androidInternet = '''
    <!-- Fox One: Wingman downloads its model (release builds have no INTERNET by default) -->
    <uses-permission android:name="android.permission.INTERNET" />
''';

const String _androidOpenCl = '''
        <!-- Fox One: lets Wingman's model run on the GPU where the phone has OpenCL -->
        <uses-native-library android:name="libOpenCL.so" android:required="false" />
        <uses-native-library android:name="libOpenCL-car.so" android:required="false" />
        <uses-native-library android:name="libOpenCL-pixel.so" android:required="false" />
''';

const String _iosUsage = '''
\t<key>NSBluetoothAlwaysUsageDescription</key>
\t<string>Fox One uses Bluetooth to talk to the device.</string>
''';

void patchFile(
  String path, {
  required String marker,
  required String anchor,
  required String insert,
  required bool useLastAnchor,
}) {
  final File file = File(path);
  if (!file.existsSync()) {
    stdout.writeln('skip     $path (not found; run "flutter create ." first)');
    return;
  }
  final String text = file.readAsStringSync();
  if (text.contains(marker)) {
    stdout.writeln('ok       $path (already set)');
    return;
  }
  final int at = useLastAnchor ? text.lastIndexOf(anchor) : text.indexOf(anchor);
  if (at < 0) {
    stderr.writeln('FAILED   $path: "$anchor" not found. Add the entries by hand (see README.md).');
    exitCode = 1;
    return;
  }
  final int lineStart = text.lastIndexOf('\n', at) + 1;
  file.writeAsStringSync(text.substring(0, lineStart) + insert + text.substring(lineStart));
  stdout.writeln('patched  $path');
}

const List<String> _androidDensities = <String>['mdpi', 'hdpi', 'xhdpi', 'xxhdpi', 'xxxhdpi'];

// On Android 8 and later the launcher cuts the icon to its own shape, so the
// icon is two layers: a plain black background and the wolf, with room around it.
const String _androidAdaptiveIcon = '''
<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@color/fox_launcher_background" />
    <foreground android:drawable="@mipmap/ic_launcher_foreground" />
</adaptive-icon>
''';

const String _androidLauncherColor = '''
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <color name="fox_launcher_background">#000000</color>
</resources>
''';

// The icon files of Flutter's iOS project template.
const List<String> _iosIcons = <String>[
  'Icon-App-20x20@1x.png',
  'Icon-App-20x20@2x.png',
  'Icon-App-20x20@3x.png',
  'Icon-App-29x29@1x.png',
  'Icon-App-29x29@2x.png',
  'Icon-App-29x29@3x.png',
  'Icon-App-40x40@1x.png',
  'Icon-App-40x40@2x.png',
  'Icon-App-40x40@3x.png',
  'Icon-App-60x60@2x.png',
  'Icon-App-60x60@3x.png',
  'Icon-App-76x76@1x.png',
  'Icon-App-76x76@2x.png',
  'Icon-App-83.5x83.5@2x.png',
  'Icon-App-1024x1024@1x.png',
];

void copyIcon(String from, String to) {
  final File source = File(from);
  if (!source.existsSync()) {
    stderr.writeln('FAILED   $from is missing');
    exitCode = 1;
    return;
  }
  File(to).parent.createSync(recursive: true);
  source.copySync(to);
  stdout.writeln('icon     $to');
}

void installAndroidIcons() {
  const String res = 'android/app/src/main/res';
  if (!Directory(res).existsSync()) {
    stdout.writeln('skip     $res (not found; run "flutter create ." first)');
    return;
  }
  for (final String density in _androidDensities) {
    copyIcon('tool/icons/android/mipmap-$density/ic_launcher.png', '$res/mipmap-$density/ic_launcher.png');
    copyIcon(
      'tool/icons/android/mipmap-$density/ic_launcher_foreground.png',
      '$res/mipmap-$density/ic_launcher_foreground.png',
    );
  }
  File('$res/mipmap-anydpi-v26/ic_launcher.xml')
    ..parent.createSync(recursive: true)
    ..writeAsStringSync(_androidAdaptiveIcon.trimLeft());
  File('$res/values/fox_launcher.xml')
    ..parent.createSync(recursive: true)
    ..writeAsStringSync(_androidLauncherColor.trimLeft());
  stdout.writeln('icon     $res/mipmap-anydpi-v26/ic_launcher.xml');
}

void installIosIcons() {
  const String set = 'ios/Runner/Assets.xcassets/AppIcon.appiconset';
  if (!Directory(set).existsSync()) {
    stdout.writeln('skip     $set (not found; run "flutter create ." first)');
    return;
  }
  for (final String name in _iosIcons) {
    // Only files the project already lists in its Contents.json are replaced.
    if (File('$set/$name').existsSync()) {
      copyIcon('tool/icons/ios/$name', '$set/$name');
    } else {
      stdout.writeln('skip     $set/$name (this Flutter version does not use it)');
    }
  }
}

/// flutter_edge_ai (Wingman's model runtime) needs iOS 15. Current Flutter
/// templates already use 15.0; this lifts a project made by an older one.
void setIosDeploymentTarget() {
  final File project = File('ios/Runner.xcodeproj/project.pbxproj');
  if (!project.existsSync()) {
    stdout.writeln('skip     ${project.path} (not found; run "flutter create ." first)');
    return;
  }
  final String text = project.readAsStringSync();
  final String updated = text.replaceAllMapped(
    RegExp(r'IPHONEOS_DEPLOYMENT_TARGET = (\d+)\.(\d+);'),
    (Match m) => int.parse(m.group(1)!) < 15 ? 'IPHONEOS_DEPLOYMENT_TARGET = 15.0;' : m.group(0)!,
  );
  if (updated == text) {
    stdout.writeln('ok       ${project.path} (iOS 15 or later already)');
  } else {
    project.writeAsStringSync(updated);
    stdout.writeln('patched  ${project.path} (iOS 15 for Wingman)');
  }
}

/// The name under the icon. `flutter create` uses the package name on Android.
void setAndroidLabel() {
  final File manifest = File('android/app/src/main/AndroidManifest.xml');
  if (!manifest.existsSync()) {
    return;
  }
  final String text = manifest.readAsStringSync();
  if (text.contains('android:label="fox_one"')) {
    manifest.writeAsStringSync(text.replaceFirst('android:label="fox_one"', 'android:label="Fox One"'));
    stdout.writeln('patched  ${manifest.path} (app name)');
  }
}

void main() {
  patchFile(
    'android/app/src/main/AndroidManifest.xml',
    marker: 'android.permission.BLUETOOTH_CONNECT',
    anchor: '<application',
    insert: _androidPermissions,
    useLastAnchor: false,
  );
  patchFile(
    'android/app/src/main/AndroidManifest.xml',
    marker: 'android.permission.INTERNET',
    anchor: '<application',
    insert: _androidInternet,
    useLastAnchor: false,
  );
  patchFile(
    'android/app/src/main/AndroidManifest.xml',
    marker: 'libOpenCL.so',
    anchor: '</application>',
    insert: _androidOpenCl,
    useLastAnchor: true,
  );
  patchFile(
    'ios/Runner/Info.plist',
    marker: 'NSBluetoothAlwaysUsageDescription',
    anchor: '</dict>',
    insert: _iosUsage,
    useLastAnchor: true,
  );
  setIosDeploymentTarget();
  setAndroidLabel();
  installAndroidIcons();
  installIosIcons();
}

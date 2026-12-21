import 'dart:io';

import 'package:integration_test/integration_test_driver_extended.dart';

// Runs integration_test/ with `flutter drive`, and saves its screenshots in build/screenshots.
Future<void> main() => integrationDriver(
  onScreenshot: (name, bytes, [args]) async {
    await (await File('build/screenshots/$name.png').create(recursive: true)).writeAsBytes(bytes);
    return true;
  },
);

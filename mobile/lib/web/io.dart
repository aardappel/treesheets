// What the app uses of dart:io, in the browser, which has the system it runs on instead.
import 'package:flutter/foundation.dart';

class Platform {
  static bool get isLinux => defaultTargetPlatform == TargetPlatform.linux;
  static bool get isWindows => defaultTargetPlatform == TargetPlatform.windows;
  static bool get isMacOS => defaultTargetPlatform == TargetPlatform.macOS;
  static bool get isIOS => defaultTargetPlatform == TargetPlatform.iOS;
  static bool get isAndroid => defaultTargetPlatform == TargetPlatform.android;
  static const operatingSystem = 'web', pathSeparator = '/', resolvedExecutable = '';
  static String get localeName => PlatformDispatcher.instance.locale.toString();
}

// There are no folders to look into, only the files of files.dart.
class File {
  final String path;
  File(this.path);
  File get parent => File('');
  Uri get uri => Uri(path: path);
}

class Directory {
  static Directory get systemTemp => Directory('');
  final String path;
  Directory(this.path);
  bool existsSync() => false;
  List<Object> listSync() => [];
  Future<Directory> createTemp() async => this;
}

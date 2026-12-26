// The unsaved changes, which are also kept in a folder of the app, from where they are restored if it
// was closed or ended without saving them. web/files.dart does this in the browser, as well as
// opening and saving, for which the app uses the files of the system elsewhere.
import 'dart:async';
import 'dart:io';

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:path_provider/path_provider.dart';

import 'core.dart';

Future<void> loadCore() async {}

Future<String?> pickFile() => throw UnsupportedError('');
void openedFile(String path, Sheet? sheet) => throw UnsupportedError('');
Future<String?> saveFile(Sheet sheet, bool saveas, Future<String?> Function() askname) =>
    throw UnsupportedError('');

// Each running app has a folder, whose lock it holds, so that another one can tell which were left
// behind. In that, each modified document has a folder, its key, with the copy, and a file with the
// path that the document has, which is empty if it has none.
typedef Lost = ({String path, String key, String filename});

Directory? _folder;
final _locks = <RandomAccessFile>[];
late void Function() _failed;
final _keys = <Sheet, String>{};
final _changed = <Sheet>{};
Timer? _timer;
const _soon = Duration(seconds: 5);
var _wait = _soon, _count = 0;

String _name(String path) => path.split(Platform.pathSeparator).last;
final _mobile = Platform.isAndroid || Platform.isIOS;

// Whether no app had the lock of the folder, which this one then holds until it ends.
bool _lock(Directory folder) {
  final file = File('${folder.path}/lock').openSync(mode: FileMode.append);
  try {
    file.lockSync();
    _locks.add(file);
    return true;
  } on FileSystemException {
    file.closeSync();
    return false;
  }
}

// Keeps changes from now on, calling failed() if that isn't possible. Gives the documents left
// behind. For each of them, open its path, and then call restoredFile().
Future<List<Lost>> startFiles({
  required bool Function() modified,
  required void Function() failed,
}) async {
  _failed = failed;
  final lost = <Lost>[];
  try {
    // On phones and tablets, one that is not in the backups of the system, as documents may come
    // from an encrypted place.
    final all = Directory(
      _mobile
          ? (await const MethodChannel('treesheets/documents').invokeMethod<String>('unsaved'))!
          : '${(await getApplicationSupportDirectory()).path}/unsaved',
    )..createSync(recursive: true);
    // Documents of other apps have to be chosen again there, so only those of its own keep a path.
    final own = _mobile ? (await getApplicationDocumentsDirectory()).path : '';
    for (final folder in all.listSync().whereType<Directory>()) {
      if (!_lock(folder)) continue;
      final before = lost.length;
      for (final document in folder.listSync().whereType<Directory>()) {
        final copy = document.listSync().whereType<File>().where((f) => f.path.endsWith('.cts'));
        final path = File('${document.path}/path');
        if (copy.isEmpty || !path.existsSync()) continue;
        final filename = path.readAsStringSync(), file = File(filename);
        // Saving must not replace what was changed elsewhere since.
        final same =
            filename.startsWith(own) &&
            !(file.existsSync() && file.lastModifiedSync().isAfter(copy.first.lastModifiedSync()));
        lost.add((path: copy.first.path, key: document.path, filename: same ? filename : ''));
      }
      if (lost.length > before) continue;
      _locks.removeLast().closeSync();
      folder.deleteSync(recursive: true);
    }
    final folder = Directory('${all.path}/$pid-${DateTime.now().microsecondsSinceEpoch}')
      ..createSync();
    _lock(folder);
    _folder = folder;
    AppLifecycleListener(
      onHide: _keep, // after which phones may end the app without telling it
      onExitRequested: () async {
        _keep();
        return .exit;
      },
    );
  } catch (e) {
    debugPrint('$e');
    failed();
  }
  return lost;
}

void restoredFile(Lost lost, Sheet sheet) {
  sheet.filename = lost.filename;
  sheet.untitled = _name(lost.path).replaceFirst(RegExp(r'\.cts$'), '');
  sheet.unsaved = true;
  _keys[sheet] = lost.key;
}

// Keeps the sheet soon if it is modified, and no more if it isn't. Call this after each change.
void changedFile(Sheet sheet) {
  if (_folder == null) return;
  if (sheet.modified) {
    _changed.add(sheet);
    _timer ??= Timer(_wait, _keep);
  } else {
    closedFile(sheet);
  }
}

void closedFile(Sheet sheet) {
  _changed.remove(sheet);
  final key = _keys.remove(sheet);
  if (key != null) Directory(key).delete(recursive: true).ignore();
}

void _keep() {
  _timer?.cancel();
  _timer = null;
  final time = Stopwatch()..start();
  try {
    for (final sheet in _changed) {
      final key = _keys.putIfAbsent(sheet, () => '${_folder!.path}/${++_count}');
      final folder = Directory(key)..createSync(recursive: true);
      File('$key/path').writeAsStringSync(sheet.filename, flush: true);
      final name = sheet.name.endsWith('.cts') ? sheet.name : '${sheet.name}.cts';
      final status = sheet.backup('$key/$name');
      if (status.isNotEmpty) throw Exception(status);
      // The copy from before the document got another name.
      for (final file in folder.listSync()) {
        if (!['path', name].contains(_name(file.path))) file.deleteSync();
      }
    }
    _changed.clear();
    // Large documents take a while, so not as often.
    final wait = time.elapsed * 50;
    _wait = wait > _soon ? wait : _soon;
  } catch (e) {
    debugPrint('$e');
    _failed();
  }
}

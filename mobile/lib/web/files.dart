// The files of the browser. Chrome and Edge give access to a file that the user chose, which is then
// saved in place. Other browsers upload a copy, and download another one to save it. Changes that
// are not saved are also kept in the storage of the browser, from where they are restored if the tab
// was closed.
import 'dart:async';
import 'dart:js_interop';
import 'dart:js_interop_unsafe';
import 'dart:math';

import 'package:file_selector/file_selector.dart';
import 'package:flutter/foundation.dart';
import 'package:web/web.dart' as web;

import '../core.dart';
import 'ffi.dart';

export 'ffi.dart' show loadCore;

// Where the cells find a file. Each has its own folder, as names can be the same.
var _folders = 0;
String _path(String name) {
  makeFolder('/${++_folders}');
  return '/$_folders/${name.replaceAll('/', '_')}';
}

// The files that are saved in place, by path.
final _handles = <String, web.FileSystemFileHandle>{};
final _inplace = web.window.has('showOpenFilePicker') && web.window.has('showSaveFilePicker');

extension on web.Window {
  external JSPromise<JSArray<web.FileSystemFileHandle>> showOpenFilePicker(JSAny? options);
  external JSPromise<web.FileSystemFileHandle> showSaveFilePicker(JSAny? options);
}

final _types = [
  {
    'description': 'TreeSheets',
    'accept': {
      'application/x-treesheets': ['.cts'],
    },
  },
];

// What the picker gives, or null if it was canceled.
Future<T?> _picked<T extends JSAny>(JSPromise<T> picker) async {
  try {
    return await picker.toDart;
  } catch (e) {
    if ((e as JSAny).isA<web.DOMException>() && (e as web.DOMException).name == 'AbortError') {
      return null;
    }
    rethrow;
  }
}

// Asks for a file to open. Call openedFile() when that is done.
Future<String?> pickFile() async {
  if (!_inplace) {
    // Phones don't know files of this type, and would let none be chosen.
    final phone =
        defaultTargetPlatform == TargetPlatform.iOS ||
        defaultTargetPlatform == TargetPlatform.android;
    const cts = XTypeGroup(label: 'TreeSheets', extensions: ['cts']);
    final file = await openFile(acceptedTypeGroups: [if (!phone) cts]);
    if (file == null) return null;
    final path = _path(file.name);
    writeFile(path, await file.readAsBytes());
    return path;
  }
  final picked = await _picked(web.window.showOpenFilePicker({'types': _types}.jsify()));
  if (picked == null) return null;
  final handle = picked.toDart.first;
  for (final MapEntry(key: path, value: open) in _handles.entries.toList()) {
    if ((await open.isSameEntry(handle).toDart).toDart) return path;
  }
  final file = await handle.getFile().toDart;
  final path = _path(file.name);
  writeFile(path, (await file.arrayBuffer().toDart).toDart.asUint8List());
  _handles[path] = handle;
  return path;
}

void openedFile(String path, Sheet? sheet) {
  takeFile(path);
  if (sheet == null) _handles.remove(path);
}

// Saves the sheet, and gives a status, or null if that was canceled.
Future<String?> saveFile(Sheet sheet, bool saveas, Future<String?> Function() askname) async {
  final previous = sheet.filename;
  var path = previous, handle = _handles[path];
  if (path.isEmpty || saveas) {
    final suggested = path.isEmpty ? '${sheet.untitled}.cts' : sheet.name;
    String? name;
    if (_inplace) {
      handle = await _picked(
        web.window.showSaveFilePicker({'types': _types, 'suggestedName': suggested}.jsify()),
      );
      name = handle?.name;
    } else {
      name = await askname();
      if (name != null && name.isNotEmpty && !name.endsWith('.cts')) name = '$name.cts';
    }
    if (name == null || name.isEmpty || sheet.closed) return null;
    path = _path(name);
  }
  final status = sheet.save(path);
  if (status.isNotEmpty) {
    sheet.filename = previous;
    return status;
  }
  final name = sheet.name, data = takeFile(path);
  if (handle == null) {
    await XFile.fromData(data, name: name).saveTo(name);
  } else {
    sheet.unsaved = true; // until it is written
    try {
      final file = await handle.createWritable().toDart;
      await file.write(data.toJS).toDart;
      await file.close().toDart; // which replaces the file as it was
    } catch (e) {
      if (!sheet.closed && sheet.filename == path) sheet.filename = previous;
      return '$name could not be written. Save it as another file.';
    }
    if (sheet.closed) return null;
    sheet.unsaved = false;
    _handles[path] = handle;
  }
  if (path != previous) _handles.remove(previous);
  changedFile(sheet);
  return 'Saved $name';
}

// What is kept in the storage of the browser: a copy of each modified document, by a key that
// begins with the page it is of. That holds a lock of this name, so that a page can tell which
// documents were left behind.
typedef Lost = ({String path, String key, bool named});

web.IDBDatabase? _storage;
late void Function() _failed;
final _page = '${DateTime.now().microsecondsSinceEpoch}-${Random().nextInt(1 << 30)}';
final _keys = <Sheet, String>{};
final _changed = <Sheet>{};
Timer? _timer;
var _wait = const Duration(seconds: 2), _count = 0;

Future<JSAny?> _result(web.IDBRequest request) {
  final done = Completer<JSAny?>();
  request.onsuccess = ((JSAny? _) => done.complete(request.result)).toJS;
  request.onerror = ((JSAny? _) => done.completeError('${request.error?.message}')).toJS;
  return done.future;
}

web.IDBObjectStore _documents(String mode) =>
    _storage!.transaction('documents'.toJS, mode).objectStore('documents');

// Whether no page had the lock, which this one then holds as long as it is open.
Future<bool> _lock(String name) {
  final locked = Completer<bool>();
  JSPromise? granted(web.Lock? lock) {
    locked.complete(lock != null);
    return lock == null ? null : Completer<JSAny?>().future.toJS;
  }

  web.window.navigator.locks.request(name, web.LockOptions(ifAvailable: true), granted.toJS);
  return locked.future;
}

// Warns before the page is left while modified() is true, and keeps changes from now on, calling
// failed() if that isn't possible. Gives the documents left behind. For each of them, open its path,
// and then call restoredFile().
Future<List<Lost>> startFiles({
  required bool Function() modified,
  required void Function() failed,
}) async {
  _failed = failed;
  web.window.addEventListener(
    'beforeunload',
    ((web.Event event) {
      if (modified()) event.preventDefault();
    }).toJS,
  );
  // Phones may close a page that doesn't show without telling it.
  web.document.addEventListener(
    'visibilitychange',
    ((web.Event _) {
      if (web.document.hidden) _keep();
    }).toJS,
  );
  final lost = <Lost>[];
  try {
    await _lock(_page);
    final request = web.window.indexedDB.open('treesheets', 1);
    request.onupgradeneeded = ((JSAny? _) {
      (request.result as web.IDBDatabase).createObjectStore('documents');
    }).toJS;
    _storage = await _result(request) as web.IDBDatabase;
    final keys = (await _result(_documents('readonly').getAllKeys()) as JSArray).toDart;
    final pages = <String, bool>{};
    for (final key in keys.map((key) => (key as JSString).toDart)) {
      final page = key.split('/').first;
      if (!(pages[page] ??= await _lock(page))) continue;
      final entry = await _result(_documents('readonly').get(key.toJS)) as JSObject?;
      if (entry == null) continue;
      final name = (entry['name'] as JSString).toDart;
      final path = _path(name.isEmpty ? 'Untitled.cts' : name);
      writeFile(path, (entry['data'] as JSUint8Array).toDart);
      final handle = entry['handle'];
      if (handle != null) _handles[path] = handle as web.FileSystemFileHandle;
      lost.add((path: path, key: key, named: name.isNotEmpty));
    }
  } catch (e) {
    debugPrint('$e');
    failed();
  }
  return lost;
}

void restoredFile(Lost lost, Sheet sheet) {
  if (!lost.named) sheet.filename = '';
  sheet.unsaved = true;
  _keys[sheet] = lost.key;
}

// Keeps the sheet soon if it is modified, and no more if it isn't. Call this after each change.
void changedFile(Sheet sheet) {
  if (_storage == null) return;
  if (sheet.modified) {
    _changed.add(sheet);
    _timer ??= Timer(_wait, _keep);
  } else {
    _forget(sheet);
  }
}

void closedFile(Sheet sheet) {
  _handles.remove(sheet.filename);
  _forget(sheet);
}

void _forget(Sheet sheet) {
  _changed.remove(sheet);
  final key = _keys.remove(sheet);
  if (key != null) _result(_documents('readwrite').delete(key.toJS)).ignore();
}

Future<void> _keep() async {
  _timer?.cancel();
  _timer = null;
  final time = Stopwatch()..start(), kept = <Future<void>>[];
  try {
    for (final sheet in _changed) {
      const path = '/backup.cts';
      final status = sheet.backup(path);
      if (status.isNotEmpty) throw Exception(status);
      final entry = JSObject()
        ..['name'] = (sheet.filename.isEmpty ? '' : sheet.name).toJS
        ..['data'] = takeFile(path).toJS
        ..['handle'] = _handles[sheet.filename];
      final key = _keys.putIfAbsent(sheet, () => '$_page/${++_count}');
      kept.add(_result(_documents('readwrite').put(entry, key.toJS)));
    }
    _changed.clear();
    // Large documents take a while, so not as often.
    final wait = time.elapsed * 20;
    _wait = wait > const Duration(seconds: 2) ? wait : const Duration(seconds: 2);
    await kept.wait;
  } catch (e) {
    debugPrint('$e');
    _failed();
  }
}

// What core.dart uses of dart:ffi and package:ffi, on the cells as WebAssembly, whose pointers are
// indices into its memory.
import 'dart:async';
import 'dart:convert';
import 'dart:js_interop';
import 'dart:js_interop_unsafe';
import 'dart:typed_data';

import 'package:flutter/services.dart';
import 'package:web/web.dart' as web;

@JS('TreeSheetsCore')
external JSPromise<JSObject> _start(JSObject options);
late final JSObject _module;

// Loads the cells, which build_web.sh puts next to the app, and the font for fixed width text, as
// the browser gives no access to those of the system.
Future<void> loadCore() async {
  const version = String.fromEnvironment('TS_CORE_VERSION');
  final font = FontLoader('monospace')..addFont(_fetch('RobotoMono.ttf'));
  final script = web.HTMLScriptElement()..src = 'TreeSheetsCore.js?$version';
  final loaded = Completer<void>();
  script.onload = ((JSAny? _) => loaded.complete()).toJS;
  script.onerror = ((JSAny? _) => loaded.completeError('${script.src} is missing')).toJS;
  web.document.head!.append(script);
  await loaded.future;
  final options = JSObject()
    ..['locateFile'] = ((String file, String folder) => '$folder$file?$version').toJS;
  final (module, _) = await (
    _start(options).toDart,
    font.load().catchError((Object _) {}), // or else that text has the font of the other
  ).wait;
  _module = module;
  web.document.getElementById('loading')?.remove();
}

Future<ByteData> _fetch(String url) async {
  final response = await web.window.fetch(url.toJS).toDart;
  if (!response.ok) throw Exception(response.statusText);
  return (await response.arrayBuffer().toDart).toDart.asByteData();
}

class Int32 {}

class Uint32 {}

class Uint8 {}

class Utf8 {}

class Void {}

class NativeFunction<T> {}

class Pointer<T> {
  final int address;
  const Pointer(this.address);
  @override
  bool operator ==(Object other) => other is Pointer && other.address == address;
  @override
  int get hashCode => address;

  // Of the types of _font and _textWidth in core.dart. The signature has a letter for the result and
  // each argument: v for none, i for an int.
  static Pointer<NativeFunction<F>> fromFunction<F>(Function f, [Object? _]) {
    final (js, signature) = switch (f) {
      int Function(Pointer<Int32>, int) _ => (((int a, int b) => f(Pointer(a), b)).toJS, 'iii'),
      void Function(int, int, Pointer<Int32>, Pointer<Int32>) _ => (
        ((int a, int b, int c, int d) => f(a, b, Pointer(c), Pointer(d))).toJS,
        'viiii',
      ),
      _ => throw UnsupportedError('$f'),
    };
    return Pointer(_module.callMethod<JSNumber>('addFunction'.toJS, js, signature.toJS).toDartInt);
  }
}

const nullptr = Pointer<Never>(0);

// The memory of the cells, which is another one after it grew.
Int32List get _ints => _module.getProperty<JSInt32Array>('HEAP32'.toJS).toDart;
Uint8List get _bytes => _module.getProperty<JSUint8Array>('HEAPU8'.toJS).toDart;

extension Int32Pointer on Pointer<Int32> {
  int get value => _ints[address >> 2];
  set value(int v) => _ints[address >> 2] = v;
  int operator [](int i) => _ints[(address >> 2) + i];
  Int32List asTypedList(int n) => Int32List.sublistView(_ints, address >> 2, (address >> 2) + n);
}

extension Uint32Pointer on Pointer<Uint32> {
  Uint32List asTypedList(int n) => Uint32List.sublistView(_bytes, address, address + 4 * n);
}

extension Uint8Pointer on Pointer<Uint8> {
  Uint8List asTypedList(int n) => Uint8List.sublistView(_bytes, address, address + n);
}

extension PointerPointer<T> on Pointer<Pointer<T>> {
  Pointer<T> get value => Pointer(_ints[address >> 2]);
}

extension Utf8Pointer on Pointer<Utf8> {
  String toDartString() {
    final bytes = _bytes;
    return utf8.decode(Uint8List.sublistView(bytes, address, bytes.indexOf(0, address)));
  }
}

extension StringUtf8 on String {
  Pointer<Utf8> toNativeUtf8({required Arena allocator}) {
    final bytes = utf8.encode(this);
    final p = allocator<Uint8>(bytes.length + 1);
    p.asTypedList(bytes.length + 1)
      ..setAll(0, bytes)
      ..[bytes.length] = 0;
    return Pointer(p.address);
  }
}

class Arena {
  final _all = <int>[];
  // Of n elements of at most 4 bytes, as pointers have.
  Pointer<T> call<T>([int n = 1]) {
    final p = _module.callMethod<JSNumber>('_malloc'.toJS, (4 * n).toJS).toDartInt;
    _all.add(p);
    return Pointer(p);
  }
}

R using<R>(R Function(Arena) f) {
  final arena = Arena();
  try {
    return f(arena);
  } finally {
    for (final p in arena._all) {
      _module.callMethod<JSAny?>('_free'.toJS, p.toJS);
    }
  }
}

class DynamicLibrary {
  const DynamicLibrary.open(String _);

  // Functions that take up to six of anything have each type that D is, but for what they return.
  D lookupFunction<N extends Function, D extends Function>(String name) {
    int call([Object? a, Object? b, Object? c, Object? d, Object? e, Object? f]) {
      final r = _module.callMethodVarArgs<JSAny?>('_$name'.toJS, [
        for (final x in [a, b, c, d, e, f]) (x is Pointer ? x.address : (x as int?) ?? 0).toJS,
      ]);
      return r.isA<JSNumber>() ? (r as JSNumber).toDartInt : 0;
    }

    Pointer<Never> pointer([Object? a, Object? b, Object? c, Object? d, Object? e, Object? f]) =>
        Pointer(call(a, b, c, d, e, f));
    return call is D ? call as D : pointer as D;
  }
}

// The files that the cells read and write, which are in memory.
JSObject get _files => _module.getProperty('FS'.toJS);
void writeFile(String name, Uint8List data) =>
    _files.callMethod<JSAny?>('writeFile'.toJS, name.toJS, data.toJS);

// Reads the file and removes it.
Uint8List takeFile(String name) {
  final data = _files.callMethod<JSUint8Array>('readFile'.toJS, name.toJS).toDart;
  _files.callMethod<JSAny?>('unlink'.toJS, name.toJS);
  return data;
}

void makeFolder(String name) => _files.callMethod<JSAny?>('mkdir'.toJS, name.toJS);

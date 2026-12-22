// The cells of TreeSheets, in libTreeSheetsCore (see src/core.h and src/capi.h), or in the browser as
// WebAssembly.
import 'dart:ffi' if (dart.library.js_interop) 'web/ffi.dart' hide Size;
import 'dart:io' if (dart.library.js_interop) 'web/io.dart';
import 'dart:math';
import 'dart:typed_data';

import 'package:ffi/ffi.dart' if (dart.library.js_interop) 'web/ffi.dart';
import 'package:material_ui/material_ui.dart';

const styleBold = 1, styleItalic = 2, styleFixed = 4, styleUnderline = 8, styleStrikethru = 16;

// The ops of Core::ops.
enum Op {
  pen,
  noPen,
  brush,
  noBrush,
  textColor,
  font,
  text,
  line,
  lines,
  polygon,
  rect,
  roundedRect,
  ellipse,
  picture,
  bend,
  scale,
}

// A color of the file, 0xBBGGRR.
Color tsColor(int c) => Color.fromARGB(255, c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF);

TextStyle fontStyle(int size, int style, [Color color = const Color(0xFF000000)]) => TextStyle(
  color: color,
  fontSize: size * 4 / 3, // points at 96 dpi
  fontWeight: style & styleBold != 0 ? FontWeight.bold : FontWeight.normal,
  fontStyle: style & styleItalic != 0 ? FontStyle.italic : FontStyle.normal,
  fontFamily: style & styleFixed != 0 ? 'monospace' : null,
  decoration: TextDecoration.combine([
    if (style & styleUnderline != 0) TextDecoration.underline,
    if (style & styleStrikethru != 0) TextDecoration.lineThrough,
  ]),
  height: 1.0,
);

// What the core measures text with, in the font it selected last.
var _measureStyle = fontStyle(12, 0);
final _widths = <TextStyle, Map<String, int>>{};

TextPainter _layout(String s) => TextPainter(
  text: TextSpan(text: s, style: _measureStyle),
  textDirection: TextDirection.ltr,
)..layout();

void _font(int size, int style, Pointer<Int32> height, Pointer<Int32> ascent) {
  _measureStyle = fontStyle(size, style);
  final tp = _layout('Xg');
  height.value = tp.height.ceil();
  ascent.value = tp.computeDistanceToActualBaseline(TextBaseline.alphabetic).ceil();
}

int _textWidth(Pointer<Int32> text, int len) {
  final s = String.fromCharCodes(text.asTypedList(len));
  return _widths.putIfAbsent(_measureStyle, () => {}).putIfAbsent(s, () => _layout(s).width.ceil());
}

final DynamicLibrary _lib = DynamicLibrary.open(switch (Platform.operatingSystem) {
  'linux' => '${File(Platform.resolvedExecutable).parent.path}/lib/libTreeSheetsCore.so',
  'windows' => '${File(Platform.resolvedExecutable).parent.path}\\TreeSheetsCore.dll',
  'macos' =>
    '${File(Platform.resolvedExecutable).parent.parent.path}/Frameworks/libTreeSheetsCore.dylib',
  'ios' => 'TreeSheetsCore.framework/TreeSheetsCore',
  _ => 'libTreeSheetsCore.so',
});

final _init = _lib
    .lookupFunction<
      Void Function(
        Pointer<NativeFunction<Void Function(Int32, Int32, Pointer<Int32>, Pointer<Int32>)>>,
        Pointer<NativeFunction<Int32 Function(Pointer<Int32>, Int32)>>,
      ),
      void Function(
        Pointer<NativeFunction<Void Function(Int32, Int32, Pointer<Int32>, Pointer<Int32>)>>,
        Pointer<NativeFunction<Int32 Function(Pointer<Int32>, Int32)>>,
      )
    >('ts_init');
final _new = _lib.lookupFunction<Pointer Function(Int32, Int32), Pointer Function(int, int)>(
  'ts_new',
);
final _open = _lib
    .lookupFunction<
      Pointer Function(Pointer<Utf8>, Pointer<Utf8>, Pointer<Pointer<Utf8>>),
      Pointer Function(Pointer<Utf8>, Pointer<Utf8>, Pointer<Pointer<Utf8>>)
    >('ts_open');
final _tutorial = _lib
    .lookupFunction<Pointer Function(Pointer<Utf8>), Pointer Function(Pointer<Utf8>)>(
      'ts_tutorial',
    );
final _save = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>)
    >('ts_save');
final _backup = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>)
    >('ts_backup');
final _fontschanged = _lib.lookupFunction<Void Function(Pointer), void Function(Pointer)>(
  'ts_fontschanged',
);
final _close = _lib.lookupFunction<Void Function(Pointer), void Function(Pointer)>('ts_close');
final _size = _lib
    .lookupFunction<
      Void Function(Pointer, Pointer<Int32>, Pointer<Int32>),
      void Function(Pointer, Pointer<Int32>, Pointer<Int32>)
    >('ts_size');
final _render = _lib
    .lookupFunction<
      Pointer<Int32> Function(Pointer, Int32, Int32, Int32, Int32, Pointer<Int32>),
      Pointer<Int32> Function(Pointer, int, int, int, int, Pointer<Int32>)
    >('ts_render');
final _image = _lib
    .lookupFunction<
      Pointer<Uint8> Function(Int32, Pointer<Int32>, Pointer<Int32>),
      Pointer<Uint8> Function(int, Pointer<Int32>, Pointer<Int32>)
    >('ts_image');
final _drag = _lib
    .lookupFunction<Int32 Function(Pointer, Int32, Int32), int Function(Pointer, int, int)>(
      'ts_drag',
    );
final _grab = _lib
    .lookupFunction<
      Int32 Function(Pointer, Int32, Int32, Int32),
      int Function(Pointer, int, int, int)
    >('ts_grab');
final _dragknob = _lib
    .lookupFunction<Int32 Function(Pointer, Int32, Int32), int Function(Pointer, int, int)>(
      'ts_dragknob',
    );
final _tap = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Int32, Int32, Int32),
      Pointer<Utf8> Function(Pointer, int, int, int)
    >('ts_tap');
final _type = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>)
    >('ts_type');
final _action = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>)
    >('ts_action');
final _copied = _lib
    .lookupFunction<Pointer<Utf8> Function(Pointer), Pointer<Utf8> Function(Pointer)>('ts_copied');
final _paste = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>, Pointer<Utf8>)
    >('ts_paste');
final _search = _lib
    .lookupFunction<Void Function(Pointer<Utf8>, Int32), void Function(Pointer<Utf8>, int)>(
      'ts_search',
    );
final _replace = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>, Pointer<Utf8>)
    >('ts_replace');
final _colors = _lib
    .lookupFunction<
      Pointer<Uint32> Function(Pointer<Int32>),
      Pointer<Uint32> Function(Pointer<Int32>)
    >('ts_colors');
final _setcolor = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>, Int32),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>, int)
    >('ts_setcolor');
final _getcolor = _lib
    .lookupFunction<Int32 Function(Pointer, Pointer<Utf8>), int Function(Pointer, Pointer<Utf8>)>(
      'ts_getcolor',
    );
final _sizes = _lib
    .lookupFunction<
      Int32 Function(Pointer, Pointer<Int32>, Pointer<Int32>, Pointer<Int32>),
      int Function(Pointer, Pointer<Int32>, Pointer<Int32>, Pointer<Int32>)
    >('ts_sizes');
final _setimage = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Uint8>, Int32, Int32),
      Pointer<Utf8> Function(Pointer, Pointer<Uint8>, int, int)
    >('ts_setimage');
final _scaleimages = _lib
    .lookupFunction<Pointer<Utf8> Function(Pointer, Int32), Pointer<Utf8> Function(Pointer, int)>(
      'ts_scaleimages',
    );
final _launched = _lib
    .lookupFunction<Pointer<Utf8> Function(Pointer), Pointer<Utf8> Function(Pointer)>(
      'ts_launched',
    );
final _noteat = _lib
    .lookupFunction<Int32 Function(Pointer, Int32, Int32), int Function(Pointer, int, int)>(
      'ts_noteat',
    );
final _note = _lib.lookupFunction<Pointer<Utf8> Function(Pointer), Pointer<Utf8> Function(Pointer)>(
  'ts_note',
);
final _setnote = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, Pointer<Utf8>)
    >('ts_setnote');
final _followlink = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Int32, Int32),
      Pointer<Utf8> Function(Pointer, int, int)
    >('ts_followlink');
final _link = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Pointer<Int32>),
      Pointer<Utf8> Function(Pointer, Pointer<Int32>)
    >('ts_link');
final _setlink = _lib
    .lookupFunction<
      Pointer<Utf8> Function(Pointer, Int32, Pointer<Utf8>),
      Pointer<Utf8> Function(Pointer, int, Pointer<Utf8>)
    >('ts_setlink');
final _gridat = _lib
    .lookupFunction<
      Int32 Function(Pointer, Int32, Int32, Int32, Pointer<Int32>),
      int Function(Pointer, int, int, int, Pointer<Int32>)
    >('ts_gridat');
final _foldat = _lib
    .lookupFunction<
      Int32 Function(Pointer, Int32, Int32, Pointer<Int32>),
      int Function(Pointer, int, int, Pointer<Int32>)
    >('ts_foldat');
final _fold = _lib
    .lookupFunction<Void Function(Pointer, Int32, Int32), void Function(Pointer, int, int)>(
      'ts_fold',
    );
final _enter = _lib
    .lookupFunction<
      Void Function(Pointer, Int32, Int32, Int32),
      void Function(Pointer, int, int, int)
    >('ts_enter');
final _anchor = _lib
    .lookupFunction<Void Function(Pointer, Int32, Int32), void Function(Pointer, int, int)>(
      'ts_anchor',
    );
final _anchored = _lib
    .lookupFunction<
      Int32 Function(Pointer, Int32, Pointer<Int32>),
      int Function(Pointer, int, Pointer<Int32>)
    >('ts_anchored');
final _enteranchored = _lib
    .lookupFunction<Void Function(Pointer, Int32), void Function(Pointer, int)>('ts_enteranchored');
final _leave = _lib
    .lookupFunction<
      Int32 Function(Pointer, Int32, Pointer<Int32>),
      int Function(Pointer, int, Pointer<Int32>)
    >('ts_leave');
final _path = _lib.lookupFunction<Pointer<Utf8> Function(Pointer), Pointer<Utf8> Function(Pointer)>(
  'ts_path',
);
final _modified = _lib.lookupFunction<Int32 Function(Pointer), int Function(Pointer)>(
  'ts_modified',
);

final _follow = _lib.lookupFunction<Int32 Function(Pointer), int Function(Pointer)>('ts_follow');
final _selection = _lib
    .lookupFunction<Int32 Function(Pointer, Pointer<Int32>), int Function(Pointer, Pointer<Int32>)>(
      'ts_selection',
    );
final _editing = _lib.lookupFunction<Int32 Function(Pointer), int Function(Pointer)>('ts_editing');

var _started = false;

// One document.
class Sheet {
  final Pointer _doc;
  String filename;
  // What it is called when it has no file.
  final String untitled;
  // Whether it has changes that are not in its file, although it was saved.
  var unsaved = false;
  var closed = false;

  Sheet._(this._doc, this.filename, [this.untitled = 'Untitled']);

  String get name => filename.isEmpty ? untitled : filename.split(Platform.pathSeparator).last;

  static void _start() {
    if (_started) return;
    _started = true;
    _init(Pointer.fromFunction(_font), Pointer.fromFunction(_textWidth, 0));
  }

  static Sheet create(int xs, int ys) {
    _start();
    return Sheet._(_new(xs, ys), '');
  }

  // The tutorial in language (such as de_DE), or else in English.
  static Sheet tutorial(String language) => using((arena) {
    _start();
    return Sheet._(_tutorial(language.toNativeUtf8(allocator: arena)), '', 'Tutorial');
  });

  // The document of the file, or else the reason it couldn't be opened, which is empty if it is
  // encrypted and password is missing or wrong.
  static (Sheet?, String) open(String filename, [String? password]) => using((arena) {
    _start();
    final status = arena<Pointer<Utf8>>();
    final doc = _open(
      filename.toNativeUtf8(allocator: arena),
      password?.toNativeUtf8(allocator: arena) ?? nullptr,
      status,
    );
    return (doc == nullptr ? null : Sheet._(doc, filename), status.value.toDartString());
  });

  String _call(Pointer<Utf8> Function(Pointer<Utf8>) f, String s) =>
      using((arena) => f(s.toNativeUtf8(allocator: arena)).toDartString());

  String save([String? to]) {
    if (to != null) filename = to;
    final status = _call((s) => _save(_doc, s), filename);
    if (status.isEmpty) unsaved = false;
    return status;
  }

  // Writes a copy, which doesn't count as saved.
  String backup(String to) => _call((s) => _backup(_doc, s), to);

  void close() {
    closed = true;
    _close(_doc);
  }

  // Measures all text again, after fonts were loaded.
  static void fontsChanged(Iterable<Sheet> sheets) {
    _widths.clear();
    for (final s in sheets) {
      _fontschanged(s._doc);
    }
  }

  String action(String name) => _call((s) => _action(_doc, s), name);
  // The text to put into the clipboard, if an action copied anything.
  String? get copied => _text(_copied(_doc));
  // The next URL to open, if an action or followLink() gave any.
  String? get launched => _text(_launched(_doc));
  static String? _text(Pointer<Utf8> s) => s == nullptr ? null : s.toDartString();

  // The note of the selected cell, or null unless it is one cell.
  String? get note => _text(_note(_doc));
  String setNote(String note) => _call((s) => _setnote(_doc, s), note);
  // Whether the triangle that marks a note is at p, where a tap then just selects the cell.
  bool noteAt(Offset p) => _noteat(_doc, p.dx.round(), p.dy.round()) != 0;

  // What the selected text links to, or could, and whether that is the text of a cell rather than a
  // URL or file, or null if there is no text, or not one cell.
  (String, bool)? get link => using((arena) {
    final internal = arena<Int32>();
    final target = _text(_link(_doc, internal));
    return target == null ? null : (target, internal.value != 0);
  });
  // Links that text to target, or unlinks it if that is empty.
  String setLink(String target, bool internal) =>
      _call((s) => _setlink(_doc, internal ? 1 : 0, s), target);
  // Follows the link at p, or gives null if there is none.
  String? followLink(Offset p) => _text(_followlink(_doc, p.dx.round(), p.dy.round()));

  // Pastes the text of the clipboard, or the cells if these were copied last, as the action name.
  String paste(String name, String text) => using(
    (arena) => _paste(
      _doc,
      name.toNativeUtf8(allocator: arena),
      text.toNativeUtf8(allocator: arena),
    ).toDartString(),
  );
  // Highlights the cells with text in all documents, until this is called without text.
  static void search(String text, bool casesensitive) => using((arena) {
    _start();
    _search(text.toNativeUtf8(allocator: arena), casesensitive ? 1 : 0);
  });
  // Replaces that text, as the action name.
  String replace(String name, String text) => using(
    (arena) => _replace(
      _doc,
      name.toNativeUtf8(allocator: arena),
      text.toNativeUtf8(allocator: arena),
    ).toDartString(),
  );
  // The colors to choose from, see tsColor().
  static final List<int> colors = using((arena) {
    final n = arena<Int32>();
    return List.of(_colors(n).asTypedList(n.value));
  });
  // Colors the selection, as the action name: A_CELLCOLOR, A_TEXTCOLOR or A_BORDCOLOR.
  String setColor(String name, int color) => _call((s) => _setcolor(_doc, s, color), name);
  // Which color of these the first selected cell has, or -1.
  int color(String name) => using((arena) => _getcolor(_doc, name.toNativeUtf8(allocator: arena)));
  // The text size of the first selected cell, relative to the default, the width of its column, and
  // the percentage its image is shown at, if it has one, if cells are selected.
  (int, int, int?)? get sizes => using((arena) {
    final text = arena<Int32>(), width = arena<Int32>(), image = arena<Int32>();
    if (_sizes(_doc, text, width, image) == 0) return null;
    return (text.value, width.value, image.value < 0 ? null : image.value);
  });
  // Puts a PNG or JPEG into the selected cell, shown at most maxwidth wide.
  String setImage(Uint8List data, int maxwidth) => using((arena) {
    final copy = arena<Uint8>(data.length);
    copy.asTypedList(data.length).setAll(0, data);
    return _setimage(_doc, copy, data.length, maxwidth).toDartString();
  });
  // Shows the images in the selection at percent of the size they are shown at now.
  String scaleImages(int percent) => _scaleimages(_doc, percent).toDartString();
  String type(String text) => _call((s) => _type(_doc, s), text);
  String tap(Offset p, {bool twice = false}) =>
      _tap(_doc, p.dx.round(), p.dy.round(), twice ? 1 : 0).toDartString();
  // Extends the selection to where the pointer is dragged to, after a tap where it began. True if
  // it changed.
  bool drag(Offset p) => _drag(_doc, p.dx.round(), p.dy.round()) != 0;
  // Takes hold of the knob of the selection, if it is within radius of p, and drags it to p, which
  // extends the selection from its first cell. True if it changed.
  bool grab(Offset p, double radius) =>
      _grab(_doc, p.dx.round(), p.dy.round(), radius.round()) != 0;
  bool dragKnob(Offset p) => _dragknob(_doc, p.dx.round(), p.dy.round()) != 0;

  // Where the cell is that fold() folds or unfolds at p, if there is one: that with a grid there, or
  // the one around it. This selects it.
  Rect? foldAt(Offset p) => _rect((r) => _foldat(_doc, p.dx.round(), p.dy.round(), r));
  void fold(Offset p) => _fold(_doc, p.dx.round(), p.dy.round());

  // Where the grid at p is that is level levels inside of the view, if there is one.
  Rect? gridAt(Offset p, int level) =>
      _rect((r) => _gridat(_doc, p.dx.round(), p.dy.round(), level, r));
  // Zooms the view into it.
  void enter(Offset p, int level) => _enter(_doc, p.dx.round(), p.dy.round(), level);

  // Remembers what is at p, to find it again when the view shows another grid: the innermost cell
  // there, and where in it. Unless what is remembered is within slack of p.
  void anchorAt(Offset p, double slack) {
    if (anchor case final a? when (a - p).distance <= slack) return;
    _anchor(_doc, p.dx.floor(), p.dy.floor());
    final r = anchored(0)!;
    _inanchor = Offset((p.dx - r.left) / max(1, r.width), (p.dy - r.top) / max(1, r.height));
  }

  Offset? _inanchor;
  // Where that is now, if it shows.
  Offset? get anchor {
    final r = _inanchor == null ? null : anchored(0);
    return r == null ? null : r.topLeft + _inanchor!.scale(r.width, r.height);
  }

  // That cell, or with a level, as gridAt().
  Rect? anchored(int level) => _rect((r) => _anchored(_doc, level, r));
  void enterAnchored(int level) => _enteranchored(_doc, level);

  // Zooms the view out, and gives where the cell is then that it showed, unless it is the root.
  Rect? leave(int levels) => _rect((r) => _leave(_doc, levels, r));
  // The texts of the cells from the root (without it) to the one the view shows.
  List<String> get path => _path(_doc).toDartString().split('\n')..removeLast();
  bool get modified => unsaved || _modified(_doc) != 0;
  // Whether text is edited, rather than cells selected.
  bool get editing => _editing(_doc) != 0;

  // Whether the view should scroll to the selection, after what was done since the last call. This
  // also updates the formulas, so call it before showing what was done.
  bool follow() => _follow(_doc) != 0;

  // Where the selection is, if there is one.
  Rect? get selection => _rect((r) => _selection(_doc, r));

  static Rect? _rect(int Function(Pointer<Int32>) f) => using((arena) {
    final r = arena<Int32>(4);
    if (f(r) == 0) return null;
    return Rect.fromLTWH(r[0].toDouble(), r[1].toDouble(), r[2].toDouble(), r[3].toDouble());
  });

  Size get size => using((arena) {
    final w = arena<Int32>(), h = arena<Int32>();
    _size(_doc, w, h);
    return Size(w.value.toDouble(), h.value.toDouble());
  });

  // What is drawn of rect, see Op.
  Int32List render(Rect rect) => using((arena) {
    final n = arena<Int32>();
    final ops = _render(
      _doc,
      rect.left.floor(),
      rect.top.floor(),
      rect.right.ceil(),
      rect.bottom.ceil(),
      n,
    );
    return Int32List.fromList(ops.asTypedList(n.value));
  });

  // The bytes of image i of the ops.
  static Uint8List image(int i) => using((arena) {
    final size = arena<Int32>(), jpeg = arena<Int32>();
    final data = _image(i, size, jpeg);
    return Uint8List.fromList(data.asTypedList(size.value));
  });
}

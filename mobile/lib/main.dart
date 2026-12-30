// TreeSheets for phones and tablets: shows and edits a document of the cells of TreeSheets, which
// lay it out and draw it (see core.dart).
import 'dart:async';
import 'dart:io' if (dart.library.js_interop) 'web/io.dart';
import 'dart:math';
import 'dart:ui' as ui;

import 'package:file_selector/file_selector.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/services.dart';
import 'package:image/image.dart' as img;
import 'package:image_picker/image_picker.dart';
import 'package:material_ui/material_ui.dart';
import 'package:pasteboard/pasteboard.dart';
import 'package:path_provider/path_provider.dart';
import 'package:url_launcher/url_launcher.dart';

import 'core.dart';
import 'files.dart' if (dart.library.js_interop) 'web/files.dart';

Future<void> main(List<String> args) async {
  try {
    await loadCore();
  } catch (e) {
    return runApp(Center(child: Text('TreeSheets could not be loaded: $e', textDirection: .ltr)));
  }
  runApp(TreeSheetsApp(args.isEmpty ? null : args.first));
}

class TreeSheetsApp extends StatelessWidget {
  final String? filename;
  const TreeSheetsApp(this.filename, {super.key});

  @override
  Widget build(BuildContext context) => MaterialApp(
    title: 'TreeSheets',
    theme: ThemeData(colorScheme: ColorScheme.fromSeed(seedColor: const Color(0xFF5B7FA6))),
    home: SheetPage(filename),
  );
}

class SheetPage extends StatefulWidget {
  final String? filename;
  const SheetPage(this.filename, {super.key});

  @override
  State<SheetPage> createState() => _SheetPageState();
}

// Typed text arrives in a hidden text field, which holds just this, so that a backspace shows as
// a shorter text, also from keyboards on the screen, which send no key for it.
const _sentinel = '\u200B\u200B';

class _SheetPageState extends State<SheetPage> with TickerProviderStateMixin {
  // The open documents, of which the one at current shows.
  final sheets = <Sheet>[];
  var current = 0;
  Sheet get sheet => sheets[current];
  final views = <Sheet, Matrix4>{}; // how the documents that don't show were shown
  Int32List ops = Int32List(0); // what is drawn of the document, of the part in drawn
  var drawn = Rect.zero, drawnscale = 1.0;
  final input = TextEditingController(text: _sentinel);
  final inputfocus = FocusNode(), keyfocus = FocusNode();
  // The search, whose bar shows above the document, and what to replace it with.
  final search = TextEditingController(), replacement = TextEditingController();
  final searchfocus = FocusNode(), replacefocus = FocusNode();
  var _searching = false, _replacing = false, _matchcase = false;
  var _keyboard = false;
  var _synced = _sentinel; // the text of input that the cell has already
  final view = TransformationController();
  var viewport = Size.zero;

  @override
  void initState() {
    super.initState();
    sheets.add(Sheet.create(3, 3));
    input.addListener(_typed);
    view.addListener(() {
      _settle();
      if (_draw(moved: true)) setState(() {});
    });
    _fit();
    // Once the page is built, which the password dialog and the status need.
    WidgetsBinding.instance.addPostFrameCallback((_) async {
      await _restore();
      final filename = widget.filename;
      if (filename != null && mounted) await _openFile(filename);
    });
    PaintingBinding.instance.systemFonts.addListener(_fontsChanged);
    HardwareKeyboard.instance.addHandler(_released);
    if (_ios) {
      _documents.setMethodCallHandler((_) => _takeOpened());
      _takeOpened();
    }
  }

  @override
  void dispose() {
    input.removeListener(_typed);
    PaintingBinding.instance.systemFonts.removeListener(_fontsChanged);
    HardwareKeyboard.instance.removeHandler(_released);
    _pause?.cancel();
    _moving.dispose();
    _holding.dispose();
    super.dispose();
  }

  // The browser loads fonts for other scripts once a text needs them.
  void _fontsChanged() {
    Sheet.fontsChanged(sheets);
    SheetPainter.fontsChanged();
    setState(() => _draw());
  }

  // Opens the documents whose changes were not saved when the app, or its tab, was closed.
  Future<void> _restore() async {
    final lost = await startFiles(
      modified: () => sheets.any((s) => s.modified),
      failed: () {
        if (mounted) _redraw('Unsaved changes are not kept here. Save them to a file.');
      },
    );
    for (final l in lost) {
      final restored = await _openFile(l.path);
      if (restored == null) continue;
      restoredFile(l, restored);
      _redraw('Restored unsaved changes');
    }
  }

  // Opens what other apps opened in this one on iOS, see AppDelegate.swift.
  Future<void> _takeOpened() async {
    final taken = await _documents.invokeMapMethod<String, List>('take');
    for (final failure in taken?['failures'] ?? []) {
      _redraw(failure as String);
    }
    for (final filename in taken?['opened'] ?? []) {
      await _openFile(filename as String);
    }
  }

  // Shows s, as it was shown before, or else fitted. A new document that is still empty makes
  // room for it.
  void _show(Sheet s, [String status = '']) {
    if (s != sheet) {
      views[sheet] = view.value.clone();
      if (sheet.filename.isEmpty && sheet.untitled == 'Untitled' && !sheet.modified) {
        _forget(sheet);
      }
      if (!sheets.contains(s)) sheets.add(s);
      current = sheets.indexOf(s);
    }
    _redraw(status);
    _showAgain();
  }

  void _forget(Sheet s) {
    closedFile(s);
    views.remove(s);
    s.close();
    sheets.remove(s);
    current = min(current, sheets.length - 1);
  }

  Future<void> _close(Sheet s) async {
    if (s.modified) {
      final close = await showDialog<bool>(
        context: context,
        builder: (context) => AlertDialog(
          title: Text('Close ${s.name}?'),
          content: const Text('Its changes are not saved.'),
          actions: [
            TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
            TextButton(onPressed: () => Navigator.pop(context, true), child: const Text('Close')),
          ],
        ),
      );
      if (close != true) return;
    }
    final shown = s == sheet;
    // What shows after: the same, or else another document, or else a new one.
    final next = shown ? sheets.where((o) => o != s).firstOrNull : sheet;
    _forget(s);
    if (next == null) sheets.add(Sheet.create(3, 3));
    current = next == null ? 0 : sheets.indexOf(next);
    if (!shown) return _redraw();
    _redraw();
    _showAgain();
  }

  // Shows the document as it was shown before, or else fitted.
  void _showAgain() {
    final m = views[sheet];
    if (m == null) return _fit();
    _stop();
    _last = null;
    view.value = m;
  }

  // The translation of the document that keeps it in view (on the axis of the sizes given):
  // centered if it fits, else at most to its edges. With the keyboard, it may also stay where it is
  // in the full size of the view without it, rather than move each time that shows.
  static double _keep(double t, double viewsize, double size, [double? full]) => t.clamp(
    min(viewsize - size, (viewsize - size) / 2),
    max(0.0, ((full ?? viewsize) - size) / 2),
  );
  double get _full {
    final v = View.of(context);
    // Less than 0 for a moment when the window of the browser changes.
    return viewport.height + max(0, v.viewInsets.bottom / v.devicePixelRatio);
  }

  // Keeps the document in view whatever moves the view or changes a size, but not while pinching or
  // moving the view to where it is.
  var _free = false;
  Matrix4? _last; // the view before
  var _lastsize = Size.zero; // and that of the document
  void _settle() {
    if (!_free && _pinch == null && !viewport.isEmpty) {
      final m = _settled(view.value);
      if (m != view.value) view.value = m;
    }
    _last = view.value.clone();
    _lastsize = sheet.size;
  }

  // Zooming leaves the document where it is around the fingers or the pointer, rather than to rock
  // it back to its place each time, as long as a quarter of it, or of the view, still shows. Scrolling
  // doesn't move it further out than it is, see _keep(). When it grows, as with typing, its end stays
  // in view while there is room before it.
  Matrix4 _settled(Matrix4 m) {
    final scale = m.getMaxScaleOnAxis(), size = sheet.size * scale;
    final same = _last?.getMaxScaleOnAxis() == scale, last = same ? _last! : m;
    final before = same ? _lastsize * scale : size;
    double keep(
      double t,
      double last,
      double viewsize,
      double size,
      double before, [
      double? full,
    ]) {
      final room = max(0.0, viewsize - size);
      if (size > before && t > room) t = last = max(room, t - (size - before));
      final slack = min(viewsize, size) * 0.75;
      last = last.clamp(min(0, viewsize - size) - slack, max(0, viewsize - size) + slack);
      final kept = _keep(t, viewsize, size, full);
      return t < kept ? max(t, min(kept, last)) : min(t, max(kept, last));
    }

    final t = m.getTranslation(), l = last.getTranslation();
    return m.clone()..setTranslationRaw(
      keep(t.x, l.x, viewport.width, size.width, before.width),
      keep(t.y, l.y, viewport.height, size.height, before.height, _full),
      0,
    );
  }

  // How much the view would enlarge s to fill it.
  double _fill(Size s) => min(viewport.width / s.width, viewport.height / s.height);

  // The view of r at a scale: in the middle, or its top left if it is larger than the view.
  Matrix4 _viewOf(Rect r, double scale) {
    double middle(double pos, double length, double viewlength) => length * scale > viewlength
        ? _margin - pos * scale
        : (viewlength - length * scale) / 2 - pos * scale;
    final size = sheet.size;
    return Matrix4.translationValues(
      _keep(middle(r.left, r.width, viewport.width), viewport.width, size.width * scale),
      _keep(middle(r.top, r.height, viewport.height), viewport.height, size.height * scale),
      0,
    ).multiplied(Matrix4.diagonal3Values(scale, scale, scale));
  }

  // Shows the whole document if it fits at a size to read it, enlarged up to three times, or else
  // the selection, at such a size.
  void _fit() => WidgetsBinding.instance.addPostFrameCallback((_) {
    final size = sheet.size;
    if (viewport.isEmpty || size.isEmpty) return;
    _stop();
    final whole = _fill(size) * 0.9, r = sheet.selection ?? Rect.zero;
    final near = whole >= 0.7 ? min(whole, 3.0) : min(_fill(r.size) * 0.9, 1.5);
    view.value = _viewOf(whole >= 0.7 ? Offset.zero & size : r, near < 0.7 ? 1.0 : near);
    _fitted = view.value.clone();
  });
  Matrix4? _fitted; // the view that _fit() gave, to fit again when the size of the view changes
  static const _margin = 8.0;

  // Moves the view to another one.
  late final AnimationController _moving =
      AnimationController(vsync: this, duration: const Duration(milliseconds: 300))
        ..addListener(() {
          final t = Curves.easeInOutCubic.transform(_moving.value);
          view.value = Matrix4.fromList([
            for (var i = 0; i < 16; i++) ui.lerpDouble(_from[i], _to[i], t)!,
          ]);
          if (_moving.isCompleted) _free = false;
        });
  var _from = Matrix4.identity(), _to = Matrix4.identity();
  void _moveTo(Matrix4 to) {
    _from = view.value.clone();
    _to = to;
    _free = true;
    _moving.forward(from: 0);
  }

  void _stop() {
    _moving.stop();
    _free = false;
  }

  // Zooms into the grid at p that is level levels inside of the view: from where it shows, it
  // grows or shrinks to fill the view.
  void _enter(Offset p, int level, {bool follow = false}) {
    final r = sheet.gridAt(p, level);
    if (r == null) return;
    final shown = MatrixUtils.transformRect(view.value, r);
    sheet.enter(p, level);
    _continue(shown, Offset.zero & sheet.size, () {
      final all = Offset.zero & sheet.size;
      // Whole, or if it is much higher than the view, by its width.
      final wide = min(viewport.width / all.width * 0.95, 1.0);
      return _viewOf(all, min(max(_fill(all.size) * 0.9, wide), 3.0));
    }, follow);
  }

  // Zooms out by levels: what the view showed shrinks to where it is in what is around it.
  void _leave(int levels, {bool follow = false}) {
    final shown = MatrixUtils.transformRect(view.value, Offset.zero & sheet.size);
    final r = sheet.leave(levels);
    if (r == null) return;
    _continue(shown, r, () {
      // Whole if that is large enough to read, as in _fit(), or else r with some of what is around.
      final whole = min(_fill(sheet.size) * 0.9, 3.0);
      return _viewOf(r, whole >= 0.7 ? whole : max(whole, min(_fill(r.size) * 0.6, 1.0)));
    }, follow);
  }

  // After the view zoomed in or out, shows r of what it shows now where shown was, and moves from
  // there to the view that to gives, once the path above has its place: with follow, to the
  // selection, if that doesn't show it.
  void _continue(Rect shown, Rect r, Matrix4 Function() to, bool follow) {
    sheet.follow(); // this does
    _free = true;
    final scale = shown.width / max(1, r.width);
    view.value = Matrix4.translationValues(
      shown.left - r.left * scale,
      shown.top - r.top * scale,
      0,
    ).multiplied(Matrix4.diagonal3Values(scale, scale, scale));
    _redraw();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      final m = to(), selected = sheet.selection;
      final hidden =
          selected != null &&
          !_covers(Offset.zero & viewport, MatrixUtils.transformRect(m, selected));
      _moveTo(follow && hidden ? _viewOf(selected, m.getMaxScaleOnAxis()) : m);
    });
  }

  // Pinching, or on the desktop Ctrl and the wheel, zooms the picture, and when it ends, the view
  // into the grid that has grown beyond the view, or out of one that has shrunk to a part of it.
  // _aim is what it would do: how many levels, and where that is. Pinching back a little takes that
  // back, to just zoom the picture, and going on again brings it back. On the desktop, going on by
  // _push does it at once, for one pinch to go through many levels.
  double? _pinch; // the scale it began with
  var _onward = true, _turn = 1.0; // as it began, and how far the fingers were at the last turn
  var _fingers = 0; // down on the view
  final _aim = ValueNotifier<(int, Rect)?>(null);
  var _focus = Offset.zero;
  var _viewer = 0; // a new one doesn't go on scaling after the pinch

  // The scale at which a grid of size s has clearly outgrown the width of the view (many are higher
  // than it to begin with), and at which the view has clearly outgrown what it shows.
  double _inside(Size s) => min(viewport.width / s.width * 1.3, 3.2);
  double get _outside => min(_fill(sheet.size), 1.0) * 0.6;
  // The smallest scale to zoom to, which leaves room to go below _outside.
  double get _smallest => max(0.01, min(0.25, _outside / 2));

  static const _back = 1.08; // how much to pinch back, more than fingers do when lifted
  static const _push = 1.5;
  var _most = 1.0; // how far the fingers were at most
  var _aimed = 1.0; // how far the fingers were when _aim began to show
  static const _more = 1.3; // how much to pinch if it began beyond _inside() or _outside

  void _pinchStart() {
    _stop();
    setState(() => _pinch = view.value.getMaxScaleOnAxis());
    _onward = true;
    _turn = _most = 1;
  }

  // After the picture was zoomed around p of the view, by zoomed since the pinch began.
  void _pinchUpdate(Offset p, double zoomed) {
    final began = _pinch;
    if (began == null) return;
    final scale = view.value.getMaxScaleOnAxis();
    _focus = view.toScene(p);
    if (_desktop) sheet.anchorAt(_focus, 1.5 / scale);
    (int, Rect)? aim;
    // How far the fingers went, also where the scale is at its limit.
    final far = max(zoomed, 1 / zoomed), more = far >= _more;
    if (zoomed < 1 && scale < _outside && (more || began >= _outside) && sheet.path.isNotEmpty) {
      aim = (-1, Offset.zero & sheet.size);
    }
    for (var level = 1; zoomed > 1; level++) {
      final r = _desktop ? sheet.anchored(level) : sheet.gridAt(_focus, level);
      if (r == null || scale < _inside(r.size)) break;
      if (more || began < _inside(r.size)) aim = (level, r);
    }
    _turn = _onward ? max(_turn, far) : min(_turn, far);
    if (_onward ? far * _back < _turn : far > _turn * _back) {
      _onward = !_onward;
      _turn = far;
    }
    if (!_onward) aim = null;
    if (aim != _aim.value) {
      if (aim != null && aim.$1 != _aim.value?.$1) HapticFeedback.mediumImpact();
      if (_aim.value == null) _aimed = far;
      _aim.value = aim;
    }
    if (!_desktop) return;
    _most = max(_most, far);
    if (far * _more < _most) {
      _pinchStart(); // the other way, however far it went beyond the limit of the scale
      _zoomed = 1;
    }
    if (aim == null || far < _aimed * _push) return;
    _pinch = _aim.value = null;
    _pass(aim.$1);
    _pinchStart();
    _zoomed = 1;
  }

  // Zooms in or out by levels, on the desktop, where what is under the pointer stays there, and as
  // large as it is, so that zooming all the way out and in again leads back to it.
  void _pass(int levels) {
    final was = sheet.anchored(0), at = sheet.anchor, had = sheet.path.isNotEmpty;
    levels > 0 ? sheet.enterAnchored(levels) : sheet.leave(-levels);
    sheet.follow(); // this does
    final now = sheet.anchored(0), to = sheet.anchor;
    if (was == null || at == null || now == null || to == null) return _redraw();
    _free = true;
    final scale = view.value.getMaxScaleOnAxis() * was.width / max(1, now.width);
    // The path above takes or gives back its place.
    final moved = (had ? _pathheight : 0.0) - (sheet.path.isNotEmpty ? _pathheight : 0.0);
    final p = MatrixUtils.transformPoint(view.value, at) + Offset(0, moved) - to * scale;
    view.value = Matrix4.translationValues(
      p.dx,
      p.dy,
      0,
    ).multiplied(Matrix4.diagonal3Values(scale, scale, scale));
    _redraw();
  }

  void _pinchEnd() {
    _pause?.cancel();
    if (_pinch == null) return;
    final aim = _aim.value;
    _aim.value = null;
    setState(() {
      _pinch = null;
      _viewer++;
    });
    if (!_desktop) {
      if (aim != null) return aim.$1 > 0 ? _enter(_focus, aim.$1) : _leave(-aim.$1);
      return _rest(MatrixUtils.transformPoint(view.value, _focus));
    }
    if (aim != null) _pass(aim.$1);
    // Once the path above has its place.
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (_pinch != null) return; // again
      _free = false;
      _rest(MatrixUtils.transformPoint(view.value, sheet.anchor ?? _focus));
    });
    setState(() {});
  }

  // After pinching at p of the view: large enough for the next pinch to zoom out, and in the view.
  void _rest(Offset p) {
    final least = _outside * 1.01 / view.value.getMaxScaleOnAxis();
    final to = _settled(least > 1 ? _zoomedBy(p, least) : view.value);
    if (to != view.value) _moveTo(to);
  }

  // Scrolls as little as it takes to show the selection, or to fill the view with it if it is
  // larger.
  void _follow() {
    final m = _following(view.value);
    if (m != view.value) view.value = m;
  }

  Matrix4 _following(Matrix4 m) {
    final r = sheet.selection;
    if (r == null || viewport.isEmpty) return m;
    final t = m.getTranslation(), scale = m.getMaxScaleOnAxis();
    double show(double t, double pos, double length, double viewlength) {
      final first = _margin - pos * scale;
      final last = viewlength - _margin - (pos + length) * scale;
      return t.clamp(min(first, last), max(first, last));
    }

    return m.clone()..setTranslationRaw(
      show(t.x, r.left, r.width, viewport.width),
      show(t.y, r.top, r.height, viewport.height),
      0,
    );
  }

  // Keeps showing what matters when the size of the view changes, as with the keyboard.
  void _resized(Size size) {
    if (size == viewport) return;
    viewport = size;
    if (!sheet.editing && view.value == _fitted) return _fit();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _settle();
      if (sheet.editing) _follow();
    });
  }

  // Draws what shows of the document, and half as much again on each side of it, so that moving the
  // view needs this only now and then: if just the view moved, unless what is drawn still covers
  // it. True if it drew.
  bool _draw({bool moved = false}) {
    final all = Offset.zero & sheet.size;
    final shown = MatrixUtils.inverseTransformRect(view.value, Offset.zero & viewport);
    final visible = shown.intersect(all);
    final scale = view.value.getMaxScaleOnAxis(), zoomed = scale / drawnscale;
    if (moved &&
        (visible.isEmpty || drawn.expandToInclude(visible) == drawn) &&
        zoomed > 0.5 &&
        zoomed < 2) {
      return false;
    }
    drawnscale = scale;
    drawn = Rect.fromLTRB(
      shown.left - shown.width / 2,
      shown.top - shown.height / 2,
      shown.right + shown.width / 2,
      shown.bottom + shown.height / 2,
    ).intersect(all);
    ops = drawn.isEmpty ? Int32List(0) : sheet.render(drawn);
    return true;
  }

  void _redraw([String status = '', bool typed = false]) {
    // What is still composed stays in the cell it was typed in, whatever is done next.
    if (!typed && input.text != _sentinel) _resetInput();
    if (_desktop && _pinch != null) {
      _pinch = _aim.value = null; // something else was done before Ctrl was released
      _pause?.cancel();
    }
    if (sheet.follow()) _follow();
    setState(() => _draw());
    changedFile(sheet);
    _settle();
    _fitted = null;
    final finding = searchfocus.hasFocus || replacefocus.hasFocus; // which keep the keyboard
    if (!_desktop && !finding && sheet.editing != _keyboard) _showKeyboard(sheet.editing);
    if (status.isNotEmpty) {
      ScaffoldMessenger.maybeOf(context)
        ?..hideCurrentSnackBar()
        ..showSnackBar(SnackBar(content: Text(status), duration: const Duration(seconds: 2)));
    }
  }

  // On phones and tablets, the keyboard on the screen shows only while text is edited. Without it,
  // keyfocus takes the keys of a real one, so that nothing brings it back.
  void _showKeyboard(bool show) {
    _keyboard = show;
    (show ? inputfocus : keyfocus).requestFocus();
    // The browser shows it by itself.
    if (show && !kIsWeb) SystemChannels.textInput.invokeMethod('TextInput.show');
  }

  void _action(String name) {
    _redraw(sheet.action(name));
    final copied = sheet.copied;
    if (copied != null) _copy(copied);
    _launch();
  }

  // What was copied last, to paste it if the browser doesn't allow to use its clipboard.
  var _copied = '', _refused = false;
  Future<void> _copy(String text) async {
    _copied = text;
    _refused = false;
    try {
      await Clipboard.setData(ClipboardData(text: text));
    } on PlatformException catch (_) {
      _refused = true;
      if (mounted) _redraw('Copied within TreeSheets only');
    }
  }

  // Opens the links that were followed, in the browser or the app for them.
  Future<void> _launch() async {
    for (var url = sheet.launched; url != null; url = sheet.launched) {
      final uri = Uri.tryParse(url);
      var opened = false;
      try {
        opened = uri != null && await launchUrl(uri, mode: LaunchMode.externalApplication);
      } on PlatformException catch (_) {}
      if (!mounted) return;
      if (!opened) _redraw('The link could not be opened.');
    }
  }

  Future<void> _editNote() async {
    final note = sheet.note;
    final edited = !_onecell
        ? '' // for the status
        : await _ask('Note', 'Empty to remove the note', text: note ?? '', multiline: true);
    if (!mounted) return;
    if (edited != null) _redraw(sheet.setNote(edited));
    _focusCells();
  }

  Future<void> _editLink() async {
    final link = sheet.link;
    if (link == null) return _redraw('Select a cell with text, or text in it, to link.');
    var (target, internal) = link;
    final field = TextEditingController(text: target);
    final ok = await showDialog<bool>(
      context: context,
      builder: (context) => StatefulBuilder(
        builder: (context, update) => AlertDialog(
          title: const Text('Link'),
          scrollable: true,
          content: Column(
            mainAxisSize: MainAxisSize.min,
            spacing: 12,
            children: [
              SegmentedButton(
                segments: const [
                  ButtonSegment(value: false, label: Text('Web or file')),
                  ButtonSegment(value: true, label: Text('Cell')),
                ],
                showSelectedIcon: false,
                selected: {internal},
                onSelectionChanged: (s) => update(() => internal = s.first),
              ),
              TextField(
                controller: field,
                autofocus: true,
                autocorrect: false,
                keyboardType: internal ? TextInputType.text : TextInputType.url,
                decoration: InputDecoration(
                  labelText: internal ? 'Text of the cell' : 'Address',
                  hintText: 'Empty to remove the link',
                ),
                onSubmitted: (_) => Navigator.pop(context, true),
              ),
            ],
          ),
          actions: [
            TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
            TextButton(onPressed: () => Navigator.pop(context, true), child: const Text('OK')),
          ],
        ),
      ),
    );
    if (!mounted) return;
    if (ok ?? false) _redraw(sheet.setLink(field.text, internal));
    _focusCells();
  }

  Future<void> _paste(String name) async {
    var text = _copied;
    try {
      if (!_refused) text = (await Clipboard.getData(Clipboard.kTextPlain))?.text ?? '';
    } on PlatformException catch (_) {}
    if (text.isEmpty && name == 'wxID_PASTE') {
      Uint8List? image;
      try {
        image = await Pasteboard.image;
      } on PlatformException catch (_) {}
      if (image != null && image.isNotEmpty) return _setImage(image);
    }
    if (mounted) _redraw(text.isEmpty ? 'Nothing to paste' : sheet.paste(name, text));
  }

  // Asks for an image for the selected cell: on the desktop, a file, and on phones and tablets also
  // a photo.
  Future<void> _addImage() async {
    if (!_onecell) return _redraw(sheet.setImage(Uint8List(0), 0)); // for the status
    final from = _desktop
        ? 'File'
        : await showModalBottomSheet<String>(
            context: context,
            builder: (context) => SafeArea(
              child: Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  for (final (icon, label) in const [
                    (Icons.photo_library_outlined, 'Photos'),
                    (Icons.photo_camera_outlined, 'Camera'),
                    (Icons.folder_open, 'File'),
                  ])
                    ListTile(
                      leading: Icon(icon),
                      title: Text(label),
                      onTap: () => Navigator.pop(context, label),
                    ),
                ],
              ),
            ),
          );
    if (from == null) return;
    try {
      final file = from == 'File'
          ? await openFile(acceptedTypeGroups: [_pictures])
          : await ImagePicker().pickImage(
              source: from == 'Camera' ? ImageSource.camera : ImageSource.gallery,
            );
      if (file != null) await _setImage(await file.readAsBytes());
    } on PlatformException catch (e) {
      if (mounted) _redraw(e.message ?? e.code);
    }
  }

  Future<void> _setImage(Uint8List data) async {
    Uint8List? image;
    try {
      image = await embeddable(data, _desktop ? null : 3000);
    } on Exception catch (_) {}
    if (!mounted) return;
    _redraw(image == null ? 'This image cannot be read.' : sheet.setImage(image, 400));
    _focusCells();
  }

  // Whether what is selected can be one cell, also a new one between cells.
  bool get _onecell => sheet.note != null || (sheet.selection?.isEmpty ?? false);

  // Highlights what is searched for, which A_SEARCHNEXT and A_SEARCHPREV then select.
  void _search() {
    Sheet.search(_searching ? search.text : '', _matchcase);
    setState(() => _draw());
  }

  void _openSearch({bool replace = false}) {
    _searching = true;
    _replacing |= replace;
    _search();
    search.selection = TextSelection(baseOffset: 0, extentOffset: search.text.length);
    searchfocus.requestFocus();
  }

  void _closeSearch() {
    _searching = _replacing = false;
    _search();
    _focusCells();
  }

  // What is typed goes to the cells again.
  void _focusCells() => _desktop ? inputfocus.requestFocus() : _showKeyboard(sheet.editing);

  void _replace(String name) => _redraw(sheet.replace(name, replacement.text));

  // Shows what build makes below the document, which shows what is done there, as often as wanted.
  // It calls done after that.
  Future<void> _showPanel(List<Widget> Function(VoidCallback done) build) async {
    await showModalBottomSheet<void>(
      context: context,
      barrierColor: Colors.transparent,
      isScrollControlled: true, // as high as it needs, also in landscape
      builder: (context) => StatefulBuilder(
        builder: (context, update) => SafeArea(
          child: SingleChildScrollView(
            padding: const EdgeInsets.all(16),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              spacing: 12,
              children: build(() => update(() {})),
            ),
          ),
        ),
      ),
    );
    if (mounted) _focusCells();
  }

  void _pickColor() {
    var which = 'A_CELLCOLOR';
    _showPanel((done) {
      final now = sheet.color(which);
      return [
        SegmentedButton(
          segments: const [
            ButtonSegment(value: 'A_CELLCOLOR', label: Text('Cell')),
            ButtonSegment(value: 'A_TEXTCOLOR', label: Text('Text')),
            ButtonSegment(value: 'A_BORDCOLOR', label: Text('Border')),
          ],
          showSelectedIcon: false,
          selected: {which},
          onSelectionChanged: (s) {
            which = s.first;
            done();
          },
        ),
        Wrap(
          spacing: 4,
          runSpacing: 4,
          children: [
            for (final color in Sheet.colors)
              _Swatch(tsColor(color), color == now, () {
                _redraw(sheet.setColor(which, color));
                done();
              }),
          ],
        ),
        TextButton(
          onPressed: () {
            _action('A_RESETCOLOR');
            done();
          },
          child: const Text('Reset colors'),
        ),
      ];
    });
  }

  // Changes the text size of the selected cells, and the width of their columns.
  void _pickSize() {
    var subgrids = true;
    _showPanel((done) {
      final sizes = sheet.sizes;
      VoidCallback act(String Function() change) => () {
        change();
        _redraw(); // the size shows, so without the status
        done();
      };

      Widget row(
        String label,
        String? size,
        String Function() less,
        String Function() more,
        String Function() reset,
      ) {
        VoidCallback? doing(String Function() change) => size == null ? null : act(change);
        return Row(
          children: [
            Expanded(child: Text(label)),
            IconButton(
              icon: const Icon(Icons.remove),
              tooltip: '$label: less',
              onPressed: doing(less),
            ),
            SizedBox(width: 48, child: Text(size ?? '', textAlign: TextAlign.center)),
            IconButton(
              icon: const Icon(Icons.add),
              tooltip: '$label: more',
              onPressed: doing(more),
            ),
            IconButton(
              icon: const Icon(Icons.restart_alt),
              tooltip: '$label: reset',
              onPressed: doing(reset),
            ),
          ],
        );
      }

      return [
        for (final (label, size, name) in [
          ('Text size', sizes?.$1, 'SIZE'),
          ('Column width', sizes?.$2, 'WIDTH'),
        ])
          row(
            label,
            size?.toString(),
            () => sheet.action('A_DEC$name${subgrids ? '' : 'NH'}'),
            () => sheet.action('A_INC$name${subgrids ? '' : 'NH'}'),
            () => sheet.action('A_RESET$name'),
          ),
        if (sizes?.$3 case final scale?)
          row(
            'Image',
            '$scale%',
            () => sheet.scaleImages(80),
            () => sheet.scaleImages(125),
            () => sheet.action('A_IMAGESCN'),
          ),
        SwitchListTile(
          contentPadding: EdgeInsets.zero,
          title: const Text('Also inside of subgrids'),
          value: subgrids,
          onChanged: (on) {
            subgrids = on;
            done();
          },
        ),
      ];
    });
  }

  Widget _searchBar() {
    // Enter searches or replaces, and stays in the field to go on.
    Widget field(
      TextEditingController text,
      FocusNode focus,
      String hint,
      VoidCallback onEnter,
    ) => Expanded(
      child: TextField(
        controller: text,
        focusNode: focus,
        autocorrect: false,
        textInputAction: TextInputAction.search,
        decoration: InputDecoration(hintText: hint, border: InputBorder.none),
        onChanged: focus == searchfocus ? (_) => _search() : null,
        // A click elsewhere takes the focus on the desktop, where typing goes to the cells then.
        onTapOutside: (_) {
          if (_desktop) inputfocus.requestFocus();
        },
        onSubmitted: (_) {
          onEnter();
          focus.requestFocus();
        },
      ),
    );
    void next() => _action('A_SEARCHNEXT');
    void previous() => _action('A_SEARCHPREV');
    return CallbackShortcuts(
      bindings: {
        const SingleActivator(LogicalKeyboardKey.escape): _closeSearch,
        SingleActivator(LogicalKeyboardKey.keyH, control: !_apple, meta: _apple): () =>
            _openSearch(replace: true),
        const SingleActivator(LogicalKeyboardKey.f3): next,
        const SingleActivator(LogicalKeyboardKey.f3, shift: true): previous,
      },
      child: TextFieldTapRegion(
        child: Padding(
          padding: const EdgeInsets.only(left: 16),
          child: Column(
            children: [
              Row(
                children: [
                  field(
                    search,
                    searchfocus,
                    'Search',
                    () => HardwareKeyboard.instance.isShiftPressed ? previous() : next(),
                  ),
                  _button(Icons.keyboard_arrow_up, 'Previous match', previous),
                  _button(Icons.keyboard_arrow_down, 'Next match', next),
                  IconButton(
                    icon: const Text('Aa'),
                    tooltip: 'Match case',
                    isSelected: _matchcase,
                    onPressed: () {
                      _matchcase = !_matchcase;
                      _search();
                    },
                  ),
                  IconButton(
                    icon: const Icon(Icons.find_replace),
                    tooltip: 'Replace',
                    isSelected: _replacing,
                    onPressed: () => setState(() => _replacing = !_replacing),
                  ),
                  _button(Icons.close, 'Close search', _closeSearch),
                ],
              ),
              if (_replacing)
                Row(
                  children: [
                    field(
                      replacement,
                      replacefocus,
                      'Replace with',
                      () => _replace('A_REPLACEONCEJ'),
                    ),
                    TextButton(
                      onPressed: () => _replace('A_REPLACEONCEJ'),
                      child: const Text('Replace'),
                    ),
                    TextButton(onPressed: () => _replace('A_REPLACEALL'), child: const Text('All')),
                  ],
                ),
            ],
          ),
        ),
      ),
    );
  }

  // Types what changed in the hidden text field, also while an input method still composes it, so
  // that the cell shows it.
  void _typed() {
    final text = input.text;
    if (text != _synced) {
      final was = _synced.runes.toList(), now = text.runes.toList();
      var common = 0;
      while (common < was.length && common < now.length && was[common] == now[common]) {
        common++;
      }
      final typed = String.fromCharCodes(now.skip(common)).replaceAll('\u200B', '');
      var removed = String.fromCharCodes(was.skip(common));
      // Typing over the selected sentinel (as after focusing the field) is no backspace.
      if (typed.isNotEmpty) removed = removed.replaceAll('\u200B', '');
      // The cells have UTF-16 on Windows, but not in a browser there.
      final utf16 = Platform.isWindows && !kIsWeb;
      for (var i = utf16 ? removed.length : removed.runes.length; i > 0; i--) {
        sheet.action('A_BACKSPACE');
      }
      _synced = text;
      _redraw(typed.isEmpty ? '' : sheet.type(typed), true);
    }
    // Let the browser finish its input event before changing the text, and the input method its
    // composition, after which this is called again.
    if (!_composing && text != _sentinel) {
      Timer.run(() {
        if (mounted && !_composing) _resetInput();
      });
    }
  }

  bool get _composing => input.value.composing.isValid && !input.value.composing.isCollapsed;

  // Where the hidden text field is in the view: at the bottom left of the selection, or as close to
  // that as the view shows.
  static const _inputsize = Size(48, 1);
  Offset get _inputAt {
    final r = sheet.selection;
    if (r == null) return Offset.zero;
    final p = MatrixUtils.transformPoint(view.value, r.bottomLeft);
    return Offset(
      p.dx.clamp(0, max(0, viewport.width - _inputsize.width)),
      p.dy.clamp(0, max(0, viewport.height - _inputsize.height)),
    );
  }

  void _resetInput() {
    _synced = _sentinel;
    input.value = const TextEditingValue(
      text: _sentinel,
      selection: TextSelection.collapsed(offset: _sentinel.length),
    );
  }

  KeyEventResult _key(FocusNode node, KeyEvent event) {
    if (event is KeyUpEvent) return KeyEventResult.ignored;
    final ctrl = _ctrl;
    if (_composing && !ctrl) return KeyEventResult.ignored; // for the input method
    final shift = HardwareKeyboard.instance.isShiftPressed;
    // As in the names of the actions: Ctrl moves cells, or by words, Shift extends the selection.
    final extend = shift ? (ctrl ? 'SC' : 'S') : (ctrl ? 'M' : '');
    final jump = shift ? 'S' : (ctrl ? 'C' : '');
    // Shift resizes text and Alt columns, and Ctrl as well not inside of subgrids.
    final alt = HardwareKeyboard.instance.isAltPressed;
    final resize = alt || shift ? '${alt ? 'WIDTH' : 'SIZE'}${ctrl ? 'NH' : ''}' : null;
    final action = switch (event.logicalKey) {
      LogicalKeyboardKey.arrowUp => 'A_${extend}UP',
      LogicalKeyboardKey.arrowDown => 'A_${extend}DOWN',
      LogicalKeyboardKey.arrowLeft => 'A_${extend}LEFT',
      LogicalKeyboardKey.arrowRight => 'A_${extend}RIGHT',
      LogicalKeyboardKey.home => 'A_${jump}HOME',
      LogicalKeyboardKey.end => 'A_${jump}END',
      LogicalKeyboardKey.pageUp when resize != null => 'A_INC$resize',
      LogicalKeyboardKey.pageDown when resize != null => 'A_DEC$resize',
      LogicalKeyboardKey.enter => shift ? 'A_ENTERGRID' : 'A_ENTERCELL',
      LogicalKeyboardKey.insert => 'A_ENTERGRID',
      LogicalKeyboardKey.escape => 'A_CANCELEDIT',
      LogicalKeyboardKey.delete when ctrl => 'A_DELETE_WORD',
      LogicalKeyboardKey.delete => shift ? 'A_DELGRID' : 'A_DELETE',
      LogicalKeyboardKey.backspace => ctrl ? 'A_BACKSPACE_WORD' : 'A_BACKSPACE',
      LogicalKeyboardKey.keyZ when ctrl => shift ? 'wxID_REDO' : 'wxID_UNDO',
      LogicalKeyboardKey.keyY when ctrl => 'wxID_REDO',
      LogicalKeyboardKey.keyB when ctrl => 'wxID_BOLD',
      LogicalKeyboardKey.keyI when ctrl => 'wxID_ITALIC',
      LogicalKeyboardKey.keyU when ctrl => 'wxID_UNDERLINE',
      LogicalKeyboardKey.keyT when ctrl => 'wxID_STRIKETHROUGH',
      LogicalKeyboardKey.keyC when ctrl => 'wxID_COPY',
      LogicalKeyboardKey.keyX when ctrl => 'wxID_CUT',
      LogicalKeyboardKey.keyV when ctrl => shift ? 'A_PASTESTYLE' : 'wxID_PASTE',
      LogicalKeyboardKey.keyA when ctrl => 'wxID_SELECTALL',
      LogicalKeyboardKey.f3 when _searching => shift ? 'A_SEARCHPREV' : 'A_SEARCHNEXT',
      LogicalKeyboardKey.f3 => 'find',
      LogicalKeyboardKey.keyF when ctrl => 'find',
      LogicalKeyboardKey.keyH when ctrl => 'replace',
      LogicalKeyboardKey.keyS when ctrl => 'save',
      LogicalKeyboardKey.keyE when ctrl => 'note',
      LogicalKeyboardKey.keyK when ctrl => 'link',
      LogicalKeyboardKey.f5 => 'A_BROWSE',
      _ => null,
    };
    if (action == null) {
      // Typing on the selected cell with a real keyboard, while the text field has no focus.
      final typed = event.character;
      if (ctrl || typed == null || !keyfocus.hasPrimaryFocus) return KeyEventResult.ignored;
      _redraw(sheet.type(typed));
      return KeyEventResult.handled;
    }
    switch (action) {
      case 'save':
        _save();
      case 'find':
        _openSearch();
      case 'replace':
        _openSearch(replace: true);
      case 'note':
        _editNote();
      case 'link':
        _editLink();
      case 'wxID_PASTE':
        _paste(action);
      default:
        _action(action);
    }
    return KeyEventResult.handled;
  }

  static final _desktop = Platform.isLinux || Platform.isWindows || Platform.isMacOS;
  static const _cts = XTypeGroup(label: 'TreeSheets', extensions: ['cts']);
  static const _pictures = XTypeGroup(
    label: 'Images',
    extensions: ['png', 'jpg', 'jpeg', 'gif', 'webp', 'bmp'],
    mimeTypes: ['image/*'],
    uniformTypeIdentifiers: ['public.image'],
  );

  // The folder of the document, to start the file dialogs in.
  String? _directory() => sheet.filename.isEmpty ? null : File(sheet.filename).parent.path;

  // On the desktop, a click selects, or edits the text of the selected cell, at once, and a second
  // one soon after at the same place is a double click. Dragging then extends the selection, as
  // dragging its knob does, which a click leaves as it is.
  var _lastdown = (Duration.zero, Offset.zero), _onknob = false, _knobdrag = false;
  void _down(PointerDownEvent event) {
    if (event.buttons != kPrimaryMouseButton) return;
    _knobdrag = _atKnob(event.localPosition) && sheet.grab(event.localPosition, 5 / _shrunk);
    if (_knobdrag) return inputfocus.requestFocus();
    final (time, position) = _lastdown;
    final twice =
        event.timeStamp - time < kDoubleTapTimeout &&
        (event.localPosition - position).distance < kDoubleTapSlop;
    _lastdown = twice ? (Duration.zero, Offset.zero) : (event.timeStamp, event.localPosition);
    final followed = _ctrl ? sheet.followLink(event.localPosition) : null;
    final note = sheet.noteAt(event.localPosition);
    _redraw(followed ?? sheet.tap(event.localPosition, twice: twice));
    inputfocus.requestFocus();
    if (followed != null) {
      _launch();
    } else if (note) {
      _editNote();
    }
  }

  // On phones and tablets, a tap selects, and another one in the selected cell edits its text, also
  // near its border, where a mouse would select the line between the cells. While editing, a
  // second one soon after selects the word, and on a line, all cells.
  var _lasttap = (DateTime(0), Offset.zero, false);
  void _tap(TapUpDetails d) {
    var p = d.localPosition;
    final r = sheet.selection, thin = r != null && (r.width == 0 || r.height == 0);
    if (r != null && !thin && r.inflate(4 / view.value.getMaxScaleOnAxis()).contains(p)) {
      final dx = min(4.0, r.width / 2), dy = min(4.0, r.height / 2);
      p = Offset(p.dx.clamp(r.left + dx, r.right - dx), p.dy.clamp(r.top + dy, r.bottom - dy));
    }
    final now = DateTime.now();
    final (time, position, editing) = _lasttap;
    final again =
        now.difference(time) < kDoubleTapTimeout &&
        (d.globalPosition - position).distance < kDoubleTapSlop;
    final twice = again && (editing || thin);
    _lasttap = (twice ? DateTime(0) : now, d.globalPosition, sheet.editing);
    final note = sheet.noteAt(p);
    _redraw(sheet.tap(p, twice: twice));
    if (note) _editNote();
    // Also if it was closed while editing.
    if (sheet.editing) _showKeyboard(true);
  }

  // On phones and tablets, holding a finger on a cell folds or unfolds its grid, or that around it.
  // Until then, a frame closes around what this would do, and lifting or moving the finger, or
  // another one, leaves it.
  static const _holdtime = Duration(milliseconds: 850); // kLongPressTimeout folds too easily
  late final AnimationController _holding = AnimationController(vsync: this, duration: _holdtime);
  (Offset, Rect)? _hold; // where the finger is, and the cell
  void _holdStart(LongPressDownDetails d) {
    final p = d.localPosition, r = _fingers > 1 ? null : sheet.foldAt(p);
    // One that waits on the knob before dragging it folds at most what is selected.
    if (r == null || _onKnob(p) && !_covers(sheet.selection!.inflate(6), r)) return;
    _hold = (p, r);
    _holding.forward(from: 0);
  }

  void _holdCancel() {
    _hold = null;
    _holding.reset();
  }

  void _holdEnd() {
    final hold = _hold;
    _holdCancel();
    if (hold == null) return;
    final (p, was) = hold;
    HapticFeedback.mediumImpact();
    _stop();
    sheet.fold(p);
    // The cell stays where it is, and what is around it moves, as far as the view allows.
    final r = sheet.selection!, scale = view.value.getMaxScaleOnAxis();
    final d = (was.topLeft - r.topLeft) * scale, t = view.value.getTranslation();
    _free = true;
    view.value = view.value.clone()..setTranslationRaw(t.x + d.dx, t.y + d.dy, 0);
    sheet.follow(); // this does
    _redraw();
    _moveTo(_settled(_following(view.value)));
  }

  static bool _covers(Rect a, Rect b) => a.expandToInclude(b) == a;

  // Whether p is about a fingertip around the knob, at the current zoom, unless the selection is
  // too small to aim at. Takes hold of it then.
  bool _onKnob(Offset p) {
    final scale = view.value.getMaxScaleOnAxis();
    return (sheet.selection?.longestSide ?? 0) * scale > 48 && sheet.grab(p, 24 / scale);
  }

  void _move(PointerMoveEvent event) {
    if (event.buttons != kPrimaryMouseButton) return;
    final p = event.localPosition;
    if (_knobdrag ? sheet.dragKnob(p) : sheet.drag(p)) _redraw();
  }

  // Whether p is on the knob, for the mouse, which it isn't smaller for when zoomed out.
  double get _shrunk => min(1, view.value.getMaxScaleOnAxis());
  bool _atKnob(Offset p) {
    final r = sheet.selection;
    return r != null &&
        !r.isEmpty &&
        Rect.fromCircle(center: r.bottomRight, radius: 5 / _shrunk).contains(p);
  }

  void _hover(PointerHoverEvent event) {
    final on = _atKnob(event.localPosition);
    if (on != _onknob) setState(() => _onknob = on);
  }

  // The key of the shortcuts.
  static final _apple = Platform.isMacOS || Platform.isIOS;
  static final _ios = Platform.isIOS && !kIsWeb;
  static bool get _ctrl =>
      _apple ? HardwareKeyboard.instance.isMetaPressed : HardwareKeyboard.instance.isControlPressed;

  // On the desktop, the mouse wheel scrolls (sideways with Shift), and zooms with Ctrl, around the
  // pointer. The browser gives the latter as a scale, as it does for a pinch on the trackpad, whose
  // steps are smaller than those of the wheel.
  void _wheel(PointerSignalEvent event) {
    if (event is PointerScaleEvent && _desktop) {
      return _wheelPinch(event.localPosition, event.scale.clamp(1 / 1.2, 1.2));
    }
    if (event is! PointerScrollEvent) return;
    GestureBinding.instance.pointerSignalResolver.register(event, (_) {
      final d = event.scrollDelta;
      if (_ctrl) {
        (_desktop ? _wheelPinch : _zoom)(event.localPosition, exp(-d.dy / 300));
      } else {
        _halt();
        _scroll(HardwareKeyboard.instance.isShiftPressed && d.dx == 0 ? Offset(d.dy, 0) : d);
      }
    });
  }

  // Zooms by f around p, as a part of a pinch until Ctrl is released, or without it, as for a pinch
  // on the trackpad in the browser, until there is a pause.
  Timer? _pause;
  void _wheelPinch(Offset p, double f) {
    _pinchBy(p, f);
    _pause?.cancel();
    if (!_ctrl) _pause = Timer(const Duration(milliseconds: 300), _pinchEnd);
  }

  bool _released(KeyEvent _) {
    if (_desktop && !_ctrl) _pinchEnd();
    return false;
  }

  var _zoomed = 1.0; // since the pinch began
  void _pinchBy(Offset p, double f) {
    if (_pinch == null) {
      _pinchStart();
      _zoomed = 1;
    }
    _zoom(p, f);
    _pinchUpdate(p, _zoomed *= f);
  }

  // Two fingers on a trackpad scroll and zoom.
  var _trackscale = 1.0;
  void _trackpad(PointerPanZoomUpdateEvent event) {
    _scroll(-event.panDelta);
    if (event.scale != _trackscale) _pinchBy(event.localPosition, event.scale / _trackscale);
    _trackscale = event.scale;
  }

  // On the desktop, dragging with the middle mouse button scrolls.
  void _pan(PointerMoveEvent event) {
    if (event.buttons != kMiddleMouseButton) return;
    _halt();
    _scroll(-event.delta);
  }

  // Ends what still zooms or moves the view.
  void _halt() {
    if (_desktop) _pinchEnd();
    _stop();
  }

  // The listener of the view keeps the document in it.
  void _scroll(Offset d) {
    view.value = Matrix4.translationValues(-d.dx, -d.dy, 0) * view.value;
  }

  // Zooms by f around p of the view.
  void _zoom(Offset p, double f) {
    final s = view.value.getMaxScaleOnAxis();
    f = (s * f).clamp(min(s, _smallest), max(s, 4.0)) / s;
    view.value = _zoomedBy(p, f);
  }

  Matrix4 _zoomedBy(Offset p, double f) =>
      Matrix4.translationValues(p.dx, p.dy, 0) *
      Matrix4.diagonal3Values(f, f, f) *
      Matrix4.translationValues(-p.dx, -p.dy, 0) *
      view.value;

  Future<String?> _ask(
    String title,
    String hint, {
    String text = '',
    bool secret = false,
    bool multiline = false,
  }) => showDialog<String>(
    context: context,
    builder: (context) {
      final field = TextEditingController(text: text);
      return AlertDialog(
        title: Text(title),
        content: TextField(
          controller: field,
          autofocus: true,
          obscureText: secret,
          minLines: multiline ? 4 : null,
          maxLines: multiline ? 10 : 1,
          decoration: InputDecoration(hintText: hint),
          onSubmitted: (s) => Navigator.pop(context, s),
        ),
        actions: [
          TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
          TextButton(onPressed: () => Navigator.pop(context, field.text), child: const Text('OK')),
        ],
      );
    },
  );

  // Opens and saves documents where the file dialogs of the system find them on phones and tablets,
  // see AppDelegate.swift and MainActivity.kt.
  static const _documents = MethodChannel('treesheets/documents');

  // The file to open: on the desktop, from the file dialog of the system, on phones and tablets, a
  // copy of what that gives. On Android, the app saved to its own folder before, whose documents
  // are offered first.
  Future<String?> _fileToOpen() async {
    if (kIsWeb) return pickFile();
    if (_desktop) {
      return (await openFile(acceptedTypeGroups: [_cts], initialDirectory: _directory()))?.path;
    }
    Future<String?> pick() => _documents.invokeMethod<String>('open');
    if (_ios) return pick();
    final folder = await getApplicationDocumentsDirectory();
    final files = folder.existsSync()
        ? [...folder.listSync().whereType<File>().where((f) => f.path.endsWith('.cts'))]
        : <File>[];
    if (files.isEmpty) return pick();
    if (!mounted) return null;
    final filename = await showDialog<String>(
      context: context,
      builder: (context) => SimpleDialog(
        title: const Text('Open'),
        children: [
          for (final f in files)
            SimpleDialogOption(
              onPressed: () => Navigator.pop(context, f.path),
              child: Text(f.uri.pathSegments.last),
            ),
          SimpleDialogOption(
            onPressed: () => Navigator.pop(context, ''),
            child: const Text('Other file…'),
          ),
        ],
      ),
    );
    return filename == '' ? pick() : filename;
  }

  Future<void> _open() async {
    String? filename;
    try {
      filename = await _fileToOpen();
    } on PlatformException catch (e) {
      return _redraw(e.message ?? e.code);
    }
    if (filename != null && filename.isNotEmpty) await _openFile(filename);
  }

  // Shows the document of filename, opened unless it is already, and gives it if it could.
  Future<Sheet?> _openFile(String filename) async {
    final open = sheets.where((s) => s.filename == filename).firstOrNull;
    if (open != null) {
      _show(open);
      return open;
    }
    var (opened, status) = Sheet.open(filename);
    for (var again = false; opened == null && status.isEmpty && mounted; again = true) {
      final name = filename.split(Platform.pathSeparator).last;
      final password = await _ask(
        again ? 'Wrong password' : 'Password',
        'Password of $name',
        secret: true,
      );
      if (password == null) break;
      (opened, status) = Sheet.open(filename, password);
    }
    if (kIsWeb) openedFile(filename, opened);
    opened != null ? _show(opened, status) : _redraw(status);
    return opened;
  }

  Future<void> _save({bool saveas = false}) async {
    if (kIsWeb) {
      final status = await saveFile(sheet, saveas, () => _ask('Save', 'Name of the document'));
      if (mounted && status != null) _redraw(status);
      return;
    }
    if (_ios && (sheet.filename.isEmpty || saveas)) return _exportIOS();
    final s = sheet;
    var status = '';
    try {
      if (s.filename.isEmpty || saveas) {
        final suggested = s.filename.isEmpty ? '${s.untitled}.cts' : s.name;
        var filename = _desktop
            ? (await getSaveLocation(
                acceptedTypeGroups: [_cts],
                initialDirectory: _directory(),
                suggestedName: suggested,
              ))?.path
            : await _documents.invokeMethod<String>('create', suggested);
        if (filename == null || s.closed) return;
        if (_desktop && !filename.endsWith('.cts')) filename = '$filename.cts';
        s.filename = filename;
      }
      status = s.save();
      if (!_desktop && status.isEmpty) {
        s.unsaved = true; // until it is written to its document
        status = await _documents.invokeMethod<String>('save', s.filename) ?? '';
        if (status.isEmpty) s.unsaved = false;
      }
    } on PlatformException catch (e) {
      status = e.message ?? e.code;
    }
    if (!s.closed) changedFile(s);
    if (mounted) _redraw(status.isEmpty ? 'Saved ${s.name}' : status);
  }

  // Saves a copy under the name asked for, and exports it to where the document picker of iOS
  // chooses, where it is saved from then on.
  Future<void> _exportIOS() async {
    final name = await _ask(
      'Save as',
      'Name of the document',
      text: sheet.filename.isEmpty ? '' : sheet.name,
    );
    if (name == null || name.isEmpty) return;
    final previous = sheet.filename, modified = sheet.modified;
    final folder = await Directory.systemTemp.createTemp();
    sheet.filename = '${folder.path}/${name.endsWith('.cts') ? name : '$name.cts'}';
    final status = sheet.save();
    final saved = status.isEmpty
        ? await _documents.invokeMethod<String>('saveas', sheet.filename)
        : null;
    if (saved == null) {
      sheet.filename = previous;
      sheet.unsaved = modified;
    }
    _redraw(saved != null ? 'Saved $saved' : status);
  }

  void _new() => _show(Sheet.create(3, 3));

  void _about() => showAboutDialog(
    context: context,
    applicationName: 'TreeSheets',
    applicationVersion: appBuildName,
    applicationLegalese: '(C) 2026 Wouter van Oortmerssen and Tobias Predel',
    children: const [
      SizedBox(height: 16),
      // The libraries of libTreeSheetsCore, see CMakeLists.txt. View licenses has those of Flutter.
      Text(
        'The Free Form Hierarchical Information Organizer\n\n'
        'Uses:\n'
        'wxWidgets (wxWindows Library Licence)\n'
        'Monocypher (BSD 2-Clause License)\n'
        'libunibreak (zlib License)',
      ),
    ],
  );

  // The actions of the menu, by submenu.
  static const _menu = [
    (
      'Style',
      [
        ('wxID_BOLD', 'Bold'),
        ('wxID_ITALIC', 'Italic'),
        ('wxID_UNDERLINE', 'Underlined'),
        ('wxID_STRIKETHROUGH', 'Strikethrough'),
        ('A_TT', 'Typewriter'),
        ('A_TOGGLECHECK', 'Checkbox'),
        ('A_MINISIZE', 'Shrink text of subgrids'),
        ('A_RESETSTYLE', 'Reset styles'),
      ],
    ),
    (
      'Align',
      [
        ('A_ALIGNAUTO', 'Automatically'),
        ('A_ALIGNLEFT', 'Left'),
        ('A_ALIGNCENTER', 'Center'),
        ('A_ALIGNRIGHT', 'Right'),
        ('A_VALIGNAUTO', 'Vertically automatically'),
        ('A_ALIGNTOP', 'Top'),
        ('A_ALIGNMIDDLE', 'Middle'),
        ('A_ALIGNBOTTOM', 'Bottom'),
      ],
    ),
    (
      'Grid border',
      [
        ('A_BORD0', 'Border 0'),
        ('A_BORD1', 'Border 1'),
        ('A_BORD2', 'Border 2'),
        ('A_BORD3', 'Border 3'),
        ('A_BORD4', 'Border 4'),
        ('A_BORD5', 'Border 5'),
      ],
    ),
    (
      'Grid',
      [
        ('A_ENTERGRID', 'Subgrid'),
        ('A_DELGRID', 'Delete subgrid'),
        ('A_FOLD', 'Fold'),
        ('A_FOLDALL', 'Fold all'),
        ('A_UNFOLDALL', 'Unfold all'),
        ('A_SORT', 'Sort ascending'),
        ('A_SORTD', 'Sort descending'),
        ('A_TRANSPOSE', 'Transpose'),
        ('A_HIFY', 'Hierarchify'),
        ('A_FLATTEN', 'Flatten'),
        ('A_HSWAP', 'Hierarchy swap'),
      ],
    ),
    (
      'Cells',
      [
        ('A_MUP', 'Move up'),
        ('A_MDOWN', 'Move down'),
        ('A_MLEFT', 'Move left'),
        ('A_MRIGHT', 'Move right'),
        ('A_WRAP', 'Wrap in new parent'),
        ('A_INDENT', 'Indent'),
        ('A_OUTDENT', 'Outdent'),
        ('A_COLLAPSE', 'Collapse'),
        ('A_SPLITCELL', 'Split cell at cursor'),
        ('A_IMAGER', 'Remove image'),
        ('A_TAGADD', 'Add text as tag'),
        ('A_TAGREMOVE', 'Remove text from tags'),
      ],
    ),
    (
      'Select',
      [
        ('wxID_SELECTALL', 'All'),
        ('A_SROWS', 'Full rows'),
        ('A_SCOLS', 'Full columns'),
        ('A_LINK', 'Next cell with this text'),
        ('A_LINKREV', 'Previous cell with this text'),
        ('A_LINKIMG', 'Next cell with this image'),
        ('A_LINKIMGREV', 'Previous cell with this image'),
      ],
    ),
    (
      'Mark as',
      [
        ('A_MARKDATA', 'Data'),
        ('A_MARKCODE', 'Operation'),
        ('A_MARKVARD', 'Variable assign'),
        ('A_MARKVARU', 'Variable read'),
        ('A_MARKVIEWH', 'Horizontal view'),
        ('A_MARKVIEWV', 'Vertical view'),
        ('A_MARKFORMULA', 'Formula'),
        ('A_CLRVIEW', 'Clear views'),
      ],
    ),
  ];

  // On phones, a bit narrower than usual, so that undo, the ninth, shows without scrolling.
  Widget _button(IconData icon, String tip, VoidCallback onPressed) => IconButton(
    icon: Icon(icon),
    tooltip: tip,
    style: _desktop
        ? null
        : IconButton.styleFrom(
            minimumSize: Size((MediaQuery.widthOf(context) / 9).clamp(40, 48), 48),
            tapTargetSize: MaterialTapTargetSize.shrinkWrap,
          ),
    onPressed: onPressed,
  );

  // Where the view is, inside of which cells, to go back to them.
  static const _pathheight = 40.0;
  Widget _pathBar(List<String> path) => SizedBox(
    height: _pathheight,
    child: SingleChildScrollView(
      scrollDirection: Axis.horizontal,
      reverse: true, // the end shows
      child: Row(
        children: [
          for (final (i, text) in [sheet.name, ...path].indexed) ...[
            if (i > 0) const Icon(Icons.chevron_right, size: 18),
            TextButton(
              onPressed: i < path.length ? () => _leave(path.length - i) : null,
              style: TextButton.styleFrom(
                minimumSize: const Size(32, 40),
                padding: const EdgeInsets.symmetric(horizontal: 8),
                disabledForegroundColor: Theme.of(context).colorScheme.onSurface,
              ),
              child: ConstrainedBox(
                constraints: const BoxConstraints(maxWidth: 200),
                child: Text(text.trim().isEmpty ? '…' : text, overflow: TextOverflow.ellipsis),
              ),
            ),
          ],
        ],
      ),
    ),
  );

  @override
  Widget build(BuildContext context) {
    final size = sheet.size;
    return Scaffold(
      appBar: AppBar(
        // Opens the list of the open documents, as the button of the drawer does.
        title: Builder(
          builder: (context) => GestureDetector(
            onTap: () => Scaffold.of(context).openDrawer(),
            child: Text('${sheet.name}${sheet.modified ? ' *' : ''}'),
          ),
        ),
        actions: [
          _button(Icons.note_add_outlined, 'New', _new),
          _button(Icons.folder_open, 'Open', _open),
          _button(Icons.save, 'Save', _save),
          _button(Icons.save_as, 'Save as', () => _save(saveas: true)),
          MenuAnchor(
            menuChildren: [
              MenuItemButton(onPressed: _openSearch, child: const Text('Search')),
              MenuItemButton(onPressed: _pickColor, child: const Text('Color')),
              MenuItemButton(onPressed: _pickSize, child: const Text('Size')),
              SubmenuButton(
                menuChildren: [
                  for (final (name, label) in const [
                    ('A_PASTENOSTYLE', 'Without styles'),
                    ('A_PASTETEXT', 'As text'),
                    ('A_PASTETSV', 'As tab-separated grid'),
                  ])
                    MenuItemButton(onPressed: () => _paste(name), child: Text(label)),
                  MenuItemButton(
                    onPressed: () => _action('A_PASTESTYLE'),
                    child: const Text('Style only'),
                  ),
                ],
                child: const Text('Paste'),
              ),
              for (final (group, actions) in _menu)
                SubmenuButton(
                  menuChildren: [
                    for (final (name, label) in actions)
                      MenuItemButton(onPressed: () => _action(name), child: Text(label)),
                  ],
                  child: Text(group),
                ),
              MenuItemButton(onPressed: () => _action('wxID_EXECUTE'), child: const Text('Run')),
            ],
            builder: (context, menu, _) => _button(
              Icons.more_vert,
              'Show menu',
              () => menu.isOpen ? menu.close() : menu.open(),
            ),
          ),
        ],
      ),
      drawer: Drawer(
        child: SafeArea(
          child: ListView(
            children: [
              ListTile(title: Text('Documents', style: Theme.of(context).textTheme.titleLarge)),
              for (final (i, s) in sheets.indexed)
                ListTile(
                  selected: i == current,
                  leading: const Icon(Icons.description_outlined),
                  title: Text('${s.name}${s.modified ? ' *' : ''}'),
                  trailing: IconButton(
                    icon: const Icon(Icons.close),
                    tooltip: 'Close',
                    onPressed: () => _close(s),
                  ),
                  onTap: () {
                    Navigator.pop(context);
                    _show(s);
                  },
                ),
              const Divider(),
              for (final (icon, label, onTap) in [
                (Icons.note_add_outlined, 'New', _new),
                (Icons.folder_open, 'Open…', _open),
                (
                  Icons.school_outlined,
                  'Tutorial',
                  () => _show(Sheet.tutorial(Platform.localeName)),
                ),
                (Icons.info_outline, 'About', _about),
              ])
                ListTile(
                  leading: Icon(icon),
                  title: Text(label),
                  onTap: () {
                    Navigator.pop(context);
                    onTap();
                  },
                ),
            ],
          ),
        ),
      ),
      body: Column(
        children: [
          if (_searching) _searchBar(),
          if (sheet.path case final path when path.isNotEmpty) _pathBar(path),
          Expanded(
            child: LayoutBuilder(
              builder: (context, constraints) {
                _resized(constraints.biggest);
                _draw(moved: true); // as when the viewport grows
                final viewer = InteractiveViewer(
                  key: ValueKey(_viewer),
                  transformationController: view,
                  constrained: false,
                  minScale: _smallest,
                  maxScale: 4,
                  onInteractionStart: _desktop
                      ? null
                      : (d) => d.pointerCount < 2 ? _stop() : _pinchStart(),
                  onInteractionUpdate: _desktop
                      ? null
                      : (d) => _pinchUpdate(d.localFocalPoint, d.scale),
                  onInteractionEnd: _desktop ? null : (_) => _pinchEnd(),
                  boundaryMargin: const EdgeInsets.all(double.infinity), // see _settle()
                  // On the desktop, dragging selects, see _wheel() for scrolling and zooming.
                  panEnabled: !_desktop,
                  scaleEnabled: !_desktop,
                  child: Listener(
                    onPointerDown: _desktop ? _down : null,
                    onPointerMove: _desktop ? _move : null,
                    // On the desktop, _down() and _move() take the mouse at once, without the
                    // wait of a GestureDetector to tell a click from a double click.
                    child: GestureDetector(
                      onTapUp: _desktop ? null : _tap,
                      child: RawGestureDetector(
                        gestures: {
                          if (!_desktop)
                            LongPressGestureRecognizer:
                                GestureRecognizerFactoryWithHandlers<LongPressGestureRecognizer>(
                                  () => LongPressGestureRecognizer(duration: _holdtime),
                                  (recognizer) => recognizer
                                    ..onLongPressDown = _holdStart
                                    ..onLongPressCancel = _holdCancel
                                    ..onLongPress = _holdEnd,
                                ),
                          if (!_desktop)
                            _KnobDrag: GestureRecognizerFactoryWithHandlers<_KnobDrag>(
                              () => _KnobDrag(
                                (p) => _fingers == 0 && _onKnob(p), // not a second finger
                                (p) {
                                  if (sheet.dragKnob(p)) _redraw();
                                },
                              ),
                              (_) {},
                            ),
                        },
                        // Moving the view doesn't paint again.
                        child: MouseRegion(
                          cursor: _onknob
                              ? SystemMouseCursors.resizeUpLeftDownRight
                              : MouseCursor.defer,
                          onHover: _desktop ? _hover : null,
                          child: RepaintBoundary(
                            child: CustomPaint(
                              size: size,
                              painter: SheetPainter(
                                ops,
                                drawnscale * MediaQuery.devicePixelRatioOf(context),
                              ),
                            ),
                          ),
                        ),
                      ),
                    ),
                  ),
                );
                return Stack(
                  children: [
                    Positioned.fill(
                      child: Listener(
                        onPointerDown: (_) {
                          if (++_fingers > 1) _holdCancel();
                        },
                        onPointerMove: _desktop ? _pan : null,
                        onPointerUp: (_) => _fingers--,
                        onPointerCancel: (_) => _fingers--,
                        onPointerSignal: _wheel,
                        onPointerPanZoomStart: (_) {
                          _stop();
                          _trackscale = 1;
                        },
                        onPointerPanZoomUpdate: _desktop ? _trackpad : null,
                        onPointerPanZoomEnd: _desktop ? (_) => _pinchEnd() : null,
                        child: viewer,
                      ),
                    ),
                    Positioned.fill(
                      child: IgnorePointer(child: CustomPaint(painter: _AimPainter(_aim, view))),
                    ),
                    Positioned.fill(
                      child: IgnorePointer(
                        child: CustomPaint(painter: _HoldPainter(_holding, () => _hold?.$2, view)),
                      ),
                    ),
                    // Takes the typed text, see _sentinel. It is at the selection, as input methods
                    // show their candidates there.
                    AnimatedBuilder(
                      animation: view,
                      builder: (context, child) {
                        final p = _inputAt;
                        return Positioned(
                          left: p.dx,
                          top: p.dy,
                          width: _inputsize.width,
                          height: _inputsize.height,
                          child: child!,
                        );
                      },
                      child: IgnorePointer(
                        child: Focus(
                          focusNode: keyfocus,
                          autofocus: !_desktop,
                          onKeyEvent: _key,
                          child: TextField(
                            controller: input,
                            focusNode: inputfocus,
                            autofocus: _desktop,
                            autocorrect: false,
                            showCursor: false,
                            enableInteractiveSelection: false,
                            onTapOutside: (_) {}, // keeps the focus, see _down()
                            style: const TextStyle(fontSize: 1, color: Color(0x00000000)),
                            decoration: const InputDecoration(border: InputBorder.none),
                            onSubmitted: (_) {
                              _action('A_ENTERCELL');
                              if (_desktop || _keyboard) inputfocus.requestFocus();
                            },
                          ),
                        ),
                      ),
                    ),
                  ],
                );
              },
            ),
          ),
          SafeArea(
            top: false,
            child: SingleChildScrollView(
              scrollDirection: Axis.horizontal,
              child: Row(
                children: [
                  _button(Icons.arrow_back, 'Left', () => _action('A_LEFT')),
                  _button(Icons.arrow_upward, 'Up', () => _action('A_UP')),
                  _button(Icons.arrow_downward, 'Down', () => _action('A_DOWN')),
                  _button(Icons.arrow_forward, 'Right', () => _action('A_RIGHT')),
                  _button(Icons.edit, 'Edit cell (Enter)', () => _action('A_ENTERCELL')),
                  _button(Icons.grid_on, 'Subgrid (Shift+Enter)', () => _action('A_ENTERGRID')),
                  _button(Icons.close, 'Stop editing (Escape)', () => _action('A_CANCELEDIT')),
                  _button(Icons.backspace_outlined, 'Delete', () => _action('A_DELETE')),
                  _button(Icons.undo, 'Undo', () => _action('wxID_UNDO')),
                  _button(Icons.redo, 'Redo', () => _action('wxID_REDO')),
                  _button(Icons.cut, 'Cut', () => _action('wxID_CUT')),
                  _button(Icons.copy, 'Copy', () => _action('wxID_COPY')),
                  _button(Icons.paste, 'Paste', () => _paste('wxID_PASTE')),
                  _button(Icons.palette_outlined, 'Color', _pickColor),
                  _button(Icons.format_size, 'Size', _pickSize),
                  _button(
                    (sheet.note ?? '').isEmpty ? Icons.sticky_note_2_outlined : Icons.sticky_note_2,
                    'Note',
                    _editNote,
                  ),
                  _button(Icons.image_outlined, 'Image', _addImage),
                  _button(Icons.link, 'Link', _editLink),
                  _button(Icons.open_in_new, 'Open link', () => _action('A_BROWSE')),
                  _button(Icons.center_focus_strong, 'Go to the selection', _fit),
                  _button(Icons.zoom_in, 'Zoom into the grid', () {
                    final r = sheet.selection;
                    if (r != null) _enter(r.center, 1, follow: true);
                  }),
                  _button(Icons.zoom_out, 'Zoom out', () => _leave(1, follow: true)),
                ],
              ),
            ),
          ),
        ],
      ),
    );
  }
}

// The image as a document can have it: an upright PNG or JPEG, on phones and tablets not wider or
// higher than limit, as photos are.
Future<Uint8List> embeddable(Uint8List data, int? limit) async {
  final buffer = await ui.ImmutableBuffer.fromUint8List(data);
  var longest = 0, shrink = 1.0;
  final codec = await ui.instantiateImageCodecWithSize(
    buffer,
    getTargetSize: (width, height) {
      longest = max(width, height);
      if (limit != null && longest > limit) shrink = limit / longest;
      return ui.TargetImageSize(width: (width * shrink).round());
    },
  );
  final png = data[0] == 0x89, jpeg = data[0] == 0xFF;
  final turned = jpeg && (img.decodeJpgExif(data)?.imageIfd.orientation ?? 1) != 1;
  if ((png || jpeg) && !turned && shrink == 1) return data;
  final image = (await codec.getNextFrame()).image;
  final pixels = (await image.toByteData(format: ui.ImageByteFormat.rawStraightRgba))!;
  final (width, height) = (image.width, image.height);
  var opaque = true;
  for (var i = 3; i < pixels.lengthInBytes && opaque; i += 4) {
    opaque = pixels.getUint8(i) == 255;
  }
  if (!opaque || !jpeg && longest <= 1000) {
    return (await image.toByteData(format: ui.ImageByteFormat.png))!.buffer.asUint8List();
  }
  return compute(
    (_) => img.encodeJpg(
      img.Image.fromBytes(width: width, height: height, bytes: pixels.buffer, numChannels: 4),
      quality: 90,
    ),
    null,
  );
}

// A color to choose, checked if it is the one now.
class _Swatch extends StatelessWidget {
  final Color color;
  final bool checked;
  final VoidCallback onTap;
  const _Swatch(this.color, this.checked, this.onTap);

  @override
  Widget build(BuildContext context) => Semantics(
    button: true,
    selected: checked,
    label: '#${(color.toARGB32() & 0xFFFFFF).toRadixString(16).padLeft(6, '0')}',
    child: Material(
      color: color,
      shape: RoundedRectangleBorder(
        side: const BorderSide(color: Color(0xFFA0A0A0)),
        borderRadius: BorderRadius.circular(8),
      ),
      clipBehavior: Clip.antiAlias,
      child: InkWell(
        onTap: onTap,
        child: SizedBox.square(
          dimension: 38,
          child: checked
              ? Icon(
                  Icons.check,
                  color: color.computeLuminance() > 0.4 ? Colors.black : Colors.white,
                )
              : null,
        ),
      ),
    ),
  );
}

// On phones and tablets, takes a drag that begins on the knob of the selection as soon as it moves,
// before InteractiveViewer would pan with it, and drags the knob. Without moving, it is a tap on
// the cell.
class _KnobDrag extends OneSequenceGestureRecognizer {
  final bool Function(Offset) grab;
  final void Function(Offset) drag;
  _KnobDrag(this.grab, this.drag);

  var _start = Offset.zero, _dragging = false;

  @override
  void addAllowedPointer(PointerDownEvent event) {
    if (!grab(event.localPosition)) {
      if (!_dragging) resolve(GestureDisposition.rejected); // a second finger, to pinch
      return;
    }
    super.addAllowedPointer(event);
    _start = event.position;
    _dragging = false;
  }

  @override
  void handleEvent(PointerEvent event) {
    if (event is PointerMoveEvent) {
      if (!_dragging && (event.position - _start).distance > kTouchSlop / 3) {
        _dragging = true;
        resolve(GestureDisposition.accepted);
      }
      if (_dragging) drag(event.localPosition);
    }
    if (event is PointerUpEvent || event is PointerCancelEvent) stopTrackingPointer(event.pointer);
  }

  @override
  void rejectGesture(int pointer) => stopTrackingPointer(pointer);

  @override
  void didStopTrackingLastPointer(int pointer) {
    if (!_dragging) resolve(GestureDisposition.rejected);
  }

  @override
  String get debugDescription => 'knob drag';
}

// Shows what a pinch would zoom into or out of, see _aim.
class _AimPainter extends CustomPainter {
  final ValueNotifier<(int, Rect)?> aim;
  final TransformationController view;
  _AimPainter(this.aim, this.view) : super(repaint: Listenable.merge([aim, view]));

  @override
  void paint(Canvas canvas, Size size) {
    final a = aim.value;
    if (a == null) return;
    final all = Offset.zero & size;
    final r = MatrixUtils.transformRect(view.value, a.$2);
    canvas.clipRect(all);
    canvas.drawPath(
      Path()
        ..fillType = PathFillType.evenOdd
        ..addRect(all)
        ..addRect(r),
      Paint()..color = const Color(0x55000000),
    );
    canvas.drawRect(
      r.intersect(all.deflate(2)),
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = 4
        ..color = const Color(0xFF5B7FA6),
    );
  }

  @override
  bool shouldRepaint(_AimPainter old) => false;
}

// Draws the frame that closes around the cell to fold while a finger is held on it, see _holdStart().
class _HoldPainter extends CustomPainter {
  final Animation<double> holding;
  final Rect? Function() cell;
  final TransformationController view;
  _HoldPainter(this.holding, this.cell, this.view) : super(repaint: holding);

  @override
  void paint(Canvas canvas, Size size) {
    final r = cell(), t = (holding.value - 0.3) / 0.7; // a tap is over before it shows
    if (r == null || t <= 0) return;
    final all = (Offset.zero & size).deflate(2);
    final frame = MatrixUtils.transformRect(view.value, r).inflate(2).intersect(all);
    if (frame.isEmpty) return;
    const color = Color(0xFF5B7FA6);
    canvas.drawRect(frame, Paint()..color = color.withValues(alpha: 0.15 * t));
    final line = (Path()..addRect(frame)).computeMetrics().first;
    canvas.drawPath(
      line.extractPath(0, line.length * t),
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = 4
        ..color = color,
    );
  }

  @override
  bool shouldRepaint(_HoldPainter old) => false;
}

// Draws the ops of Sheet.render().
class SheetPainter extends CustomPainter {
  final Int32List ops;
  final double scale; // about how many pixels of the screen one of the layout takes
  SheetPainter(this.ops, this.scale) : super(repaint: _loaded);

  static final _loaded = ValueNotifier(0); // counts the images decoded, to paint them
  static final _images = <int, ui.Image?>{};
  static final _texts = <(String, int, int, int), TextPainter>{};

  static void fontsChanged() => _texts.clear();

  ui.Image? _image(int i) {
    if (_images.containsKey(i)) return _images[i];
    _images[i] = null;
    ui.decodeImageFromList(Sheet.image(i), (image) {
      _images[i] = image;
      _loaded.value++;
    });
    return null;
  }

  TextPainter _text(String s, int size, int style, int color) {
    if (_texts.length > 5000) _texts.clear();
    return _texts.putIfAbsent(
      (s, size, style, color),
      () => TextPainter(
        text: TextSpan(text: s, style: fontStyle(size, style, tsColor(color))),
        textDirection: TextDirection.ltr,
      )..layout(),
    );
  }

  @override
  void paint(Canvas canvas, Size size) {
    Paint? pen = Paint()..style = PaintingStyle.stroke;
    Paint? brush = Paint();
    var textcolor = 0, fontsize = 12, fontstyle = 0;
    canvas.save();
    var i = 0;
    int next() => ops[i++];
    Offset point() => Offset(next() + 0.5, next() + 0.5);
    void shape(void Function(Paint) draw) {
      if (brush case final b?) draw(b);
      if (pen case final p?) draw(p);
    }

    while (i < ops.length) {
      switch (Op.values[next()]) {
        case Op.pen:
          pen = Paint()
            ..style = PaintingStyle.stroke
            ..color = tsColor(next())
            ..strokeWidth = next().toDouble();
          next(); // dotted and dashed lines are drawn solid
        case Op.noPen:
          pen = null;
        case Op.brush:
          brush = Paint()..color = tsColor(next());
        case Op.noBrush:
          brush = null;
        case Op.textColor:
          textcolor = next();
        case Op.font:
          fontsize = next();
          fontstyle = next();
        case Op.text:
          final x = next(), y = next(), n = next();
          final height = fontsize * 4 / 3;
          if (height * scale < 1.5) {
            // Too small to read, and there can be very many: a bar.
            canvas.drawRect(
              Rect.fromLTWH(x + 0.0, y + height * 0.3, n * height * 0.5, height * 0.5),
              Paint()..color = tsColor(textcolor).withAlpha(90),
            );
            i += n;
            continue;
          }
          // Of a view, as fromCharCodes() would walk the list up to i.
          final s = String.fromCharCodes(Int32List.sublistView(ops, i, i + n));
          i += n;
          _text(
            s,
            fontsize,
            fontstyle,
            textcolor,
          ).paint(canvas, Offset(x.toDouble(), y.toDouble()));
        case Op.line:
          final (a, b) = (point(), point());
          if (pen != null) canvas.drawLine(a, b, pen);
        case Op.lines:
        case Op.polygon:
          final polygon = ops[i - 1] == Op.polygon.index;
          final n = next();
          final path = Path()..addPolygon([for (var k = 0; k < n; k++) point()], polygon);
          polygon
              ? shape((p) => canvas.drawPath(path, p))
              : pen != null
              ? canvas.drawPath(path, pen)
              : null;
        case Op.rect:
          final x = next(), y = next(), w = next(), h = next();
          final r = Rect.fromLTWH(x.toDouble(), y.toDouble(), w.toDouble(), h.toDouble());
          if (brush != null) canvas.drawRect(r, brush);
          if (pen != null) canvas.drawRect(Rect.fromLTWH(x + 0.5, y + 0.5, w - 1.0, h - 1.0), pen);
        case Op.roundedRect:
          final r = RRect.fromRectAndRadius(
            Rect.fromLTWH(next() + 0.5, next() + 0.5, next() - 1.0, next() - 1.0),
            Radius.circular(next() / 100),
          );
          shape((p) => canvas.drawRRect(r, p));
        case Op.ellipse:
          final r = Rect.fromLTWH(next() + 0.5, next() + 0.5, next() - 1.0, next() - 1.0);
          shape((p) => canvas.drawOval(r, p));
        case Op.picture:
          final index = next(), fold = next();
          final r = Rect.fromLTWH(next() + 0.0, next() + 0.0, next() + 0.0, next() + 0.0);
          if (fold != 0) {
            // The icon of a folded grid: a box with a plus.
            final p = Paint()
              ..color = const Color(0xFF808080)
              ..style = PaintingStyle.stroke;
            final b = r.deflate(r.width / 6);
            canvas.drawRect(b, p);
            canvas.drawLine(
              b.centerLeft + Offset(b.width / 4, 0),
              b.centerRight - Offset(b.width / 4, 0),
              p,
            );
            canvas.drawLine(
              b.topCenter + Offset(0, b.height / 4),
              b.bottomCenter - Offset(0, b.height / 4),
              p,
            );
          } else if (_image(index) case final image?) {
            canvas.drawImageRect(
              image,
              Rect.fromLTWH(0, 0, image.width.toDouble(), image.height.toDouble()),
              r,
              Paint()..filterQuality = FilterQuality.medium,
            );
          }
        case Op.bend:
          // Where the line from a cell turns towards a child.
          final a = point(), up = next() != 0;
          final from = up ? a + const Offset(0, 8) : a;
          final to = a + Offset(8, up ? 0 : 7);
          final path = Path()
            ..moveTo(from.dx, from.dy)
            ..arcToPoint(to, radius: Radius.elliptical(8, up ? 8 : 7), clockwise: up);
          if (pen != null) canvas.drawPath(path, pen);
        case Op.scale:
          canvas.restore();
          canvas.save();
          canvas.scale(next() / 1000, next() / 1000);
      }
    }
    canvas.restore();
  }

  @override
  bool shouldRepaint(SheetPainter old) => old.ops != ops;
}

// TreeSheets for phones and tablets: shows and edits a document of the cells of TreeSheets, which
// lay it out and draw it (see core.dart).
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:file_selector/file_selector.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';
import 'package:path_provider/path_provider.dart';

import 'core.dart';

void main(List<String> args) => runApp(TreeSheetsApp(args.isEmpty ? null : args.first));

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

class _SheetPageState extends State<SheetPage> {
  late Sheet sheet;
  Int32List ops = Int32List(0);
  final input = TextEditingController(text: _sentinel);
  final inputfocus = FocusNode();
  final view = TransformationController();
  var viewport = Size.zero;

  @override
  void initState() {
    super.initState();
    final (opened, status) = widget.filename != null ? Sheet.open(widget.filename!) : (null, '');
    sheet = opened ?? Sheet.create(3, 3);
    ops = sheet.render(Offset.zero & sheet.size);
    // The status shows once the page is built.
    if (status.isNotEmpty) WidgetsBinding.instance.addPostFrameCallback((_) => _redraw(status));
  }

  void _redraw([String status = '']) {
    setState(() => ops = sheet.render(Offset.zero & sheet.size));
    if (status.isNotEmpty) {
      ScaffoldMessenger.maybeOf(context)
        ?..hideCurrentSnackBar()
        ..showSnackBar(SnackBar(content: Text(status), duration: const Duration(seconds: 2)));
    }
  }

  void _action(String name) => _redraw(sheet.action(name));

  void _typed(String text) {
    if (text == _sentinel) return;
    // Typing over the selected sentinel (as after focusing the field) is no backspace.
    final typed = text.replaceAll('\u200B', '');
    if (typed.isEmpty) {
      for (var i = text.length; i < _sentinel.length; i++) {
        sheet.action('A_BACKSPACE');
      }
      _redraw();
    } else {
      _redraw(sheet.type(typed));
    }
    input.value = const TextEditingValue(
      text: _sentinel,
      selection: TextSelection.collapsed(offset: _sentinel.length),
    );
  }

  KeyEventResult _key(FocusNode node, KeyEvent event) {
    if (event is KeyUpEvent) return KeyEventResult.ignored;
    final ctrl = HardwareKeyboard.instance.isControlPressed;
    final shift = HardwareKeyboard.instance.isShiftPressed;
    final action = switch (event.logicalKey) {
      LogicalKeyboardKey.arrowUp => 'A_UP',
      LogicalKeyboardKey.arrowDown => 'A_DOWN',
      LogicalKeyboardKey.arrowLeft => 'A_LEFT',
      LogicalKeyboardKey.arrowRight => 'A_RIGHT',
      LogicalKeyboardKey.enter => 'A_ENTERCELL',
      LogicalKeyboardKey.escape => 'A_CANCELEDIT',
      LogicalKeyboardKey.delete => shift ? 'A_DELGRID' : 'A_DELETE',
      LogicalKeyboardKey.backspace => 'A_BACKSPACE',
      LogicalKeyboardKey.keyZ when ctrl => shift ? 'wxID_REDO' : 'wxID_UNDO',
      LogicalKeyboardKey.keyY when ctrl => 'wxID_REDO',
      LogicalKeyboardKey.keyB when ctrl => 'wxID_BOLD',
      LogicalKeyboardKey.keyI when ctrl => 'wxID_ITALIC',
      LogicalKeyboardKey.keyS when ctrl => 'save',
      _ => null,
    };
    if (action == null) return KeyEventResult.ignored;
    action == 'save' ? _save() : _action(action);
    return KeyEventResult.handled;
  }

  static final _desktop = Platform.isLinux || Platform.isWindows || Platform.isMacOS;
  static const _cts = XTypeGroup(label: 'TreeSheets', extensions: ['cts']);

  // The folder of the document, to start the file dialogs in.
  String? _directory() => sheet.filename.isEmpty ? null : File(sheet.filename).parent.path;

  // On the desktop, a click selects, or edits the text of the selected cell, at once, and a second
  // one soon after at the same place is a double click. Dragging then extends the selection.
  var _lastdown = (Duration.zero, Offset.zero);
  void _down(PointerDownEvent event) {
    if (event.buttons != kPrimaryMouseButton) return;
    final (time, position) = _lastdown;
    final twice =
        event.timeStamp - time < kDoubleTapTimeout &&
        (event.localPosition - position).distance < kDoubleTapSlop;
    _lastdown = twice ? (Duration.zero, Offset.zero) : (event.timeStamp, event.localPosition);
    _redraw(sheet.tap(event.localPosition, twice: twice));
    inputfocus.requestFocus();
  }

  void _move(PointerMoveEvent event) {
    if (event.buttons == kPrimaryMouseButton && sheet.drag(event.localPosition)) _redraw();
  }

  // On the desktop, the mouse wheel scrolls (sideways with Shift), and zooms with Ctrl, around the
  // pointer. Handled here, inside InteractiveViewer, so before it, which would zoom.
  void _wheel(PointerSignalEvent event) {
    if (event is! PointerScrollEvent) return;
    GestureBinding.instance.pointerSignalResolver.register(event, (_) {
      var m = view.value.clone();
      var d = event.scrollDelta;
      if (HardwareKeyboard.instance.isControlPressed) {
        final p = MatrixUtils.transformPoint(m, event.localPosition);
        final s = m.getMaxScaleOnAxis();
        final f = (s * exp(-d.dy / 300)).clamp(0.25, 4.0) / s;
        m =
            Matrix4.translationValues(p.dx, p.dy, 0) *
            Matrix4.diagonal3Values(f, f, 1) *
            Matrix4.translationValues(-p.dx, -p.dy, 0) *
            m;
      } else {
        if (HardwareKeyboard.instance.isShiftPressed && d.dx == 0) d = Offset(d.dy, 0);
        m = Matrix4.translationValues(-d.dx, -d.dy, 0) * m;
      }
      // Keeps the document in view.
      final s = m.getMaxScaleOnAxis(), t = m.getTranslation();
      final size = sheet.size * s;
      m.setTranslationRaw(
        t.x.clamp(min(0.0, viewport.width - size.width), 0.0),
        t.y.clamp(min(0.0, viewport.height - size.height), 0.0),
        0,
      );
      view.value = m;
    });
  }

  Future<String> _folder() async => (await getApplicationDocumentsDirectory()).path;

  Future<String?> _ask(String title, String hint, [String text = '']) => showDialog<String>(
    context: context,
    builder: (context) {
      final field = TextEditingController(text: text);
      return AlertDialog(
        title: Text(title),
        content: TextField(
          controller: field,
          autofocus: true,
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

  // The file to open: on the desktop, from the file dialog of the system, on phones and tablets,
  // of the documents in the folder of the app, which can save to them, unlike to what their file
  // dialogs give.
  Future<String?> _fileToOpen() async {
    if (_desktop) {
      return (await openFile(acceptedTypeGroups: [_cts], initialDirectory: _directory()))?.path;
    }
    final folder = await _folder();
    final files = Directory(folder).existsSync()
        ? Directory(folder).listSync().whereType<File>().where((f) => f.path.endsWith('.cts'))
        : <File>[];
    if (!mounted) return null;
    var filename = await showDialog<String>(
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
    if (filename == '') filename = await _ask('Open', 'Path of a .cts file', '$folder/');
    return filename;
  }

  Future<void> _open() async {
    final filename = await _fileToOpen();
    if (filename == null || filename.isEmpty) return;
    var (opened, status) = Sheet.open(filename);
    while (opened == null && status.contains('password') && mounted) {
      final password = await _ask('Password', 'Password of $filename');
      if (password == null) break;
      (opened, status) = Sheet.open(filename, password);
    }
    if (opened != null) {
      sheet.close();
      sheet = opened;
    }
    _redraw(status);
  }

  Future<void> _save({bool saveas = false}) async {
    if (sheet.filename.isEmpty || saveas) {
      String? filename;
      if (_desktop) {
        filename = (await getSaveLocation(
          acceptedTypeGroups: [_cts],
          initialDirectory: _directory(),
          suggestedName: sheet.filename.isEmpty ? 'Untitled.cts' : sheet.filename.split('/').last,
        ))?.path;
      } else {
        final name = await _ask('Save', 'Name of the document');
        if (name != null && name.isNotEmpty) filename = '${await _folder()}/$name';
      }
      if (filename == null) return;
      sheet.filename = filename.endsWith('.cts') ? filename : '$filename.cts';
    }
    final status = sheet.save();
    _redraw(status.isEmpty ? 'Saved ${sheet.filename}' : status);
  }

  void _new() {
    sheet.close();
    sheet = Sheet.create(3, 3);
    _redraw();
  }

  Widget _button(IconData icon, String tip, VoidCallback onPressed) =>
      IconButton(icon: Icon(icon), tooltip: tip, onPressed: onPressed);

  @override
  Widget build(BuildContext context) {
    final size = sheet.size;
    return Scaffold(
      appBar: AppBar(
        title: Text(
          sheet.filename.isEmpty
              ? 'TreeSheets'
              : '${sheet.filename.split('/').last}${sheet.modified ? ' *' : ''}',
        ),
        actions: [
          _button(Icons.note_add_outlined, 'New', _new),
          _button(Icons.folder_open, 'Open', _open),
          _button(Icons.save, 'Save', _save),
          _button(Icons.save_as, 'Save as', () => _save(saveas: true)),
          PopupMenuButton<String>(
            onSelected: _action,
            itemBuilder: (context) => [
              for (final (name, label) in const [
                ('wxID_BOLD', 'Bold'),
                ('wxID_ITALIC', 'Italic'),
                ('A_TT', 'Typewriter'),
                ('A_TOGGLECHECK', 'Checkbox'),
                ('A_ENTERGRID', 'Subgrid'),
                ('A_DELGRID', 'Delete subgrid'),
                ('A_FOLD', 'Fold'),
                ('A_SORT', 'Sort ascending'),
                ('A_SORTD', 'Sort descending'),
                ('A_TRANSPOSE', 'Transpose'),
                ('A_HIFY', 'Hierarchify'),
                ('A_FLATTEN', 'Flatten'),
                ('A_WRAP', 'Wrap in new parent'),
                ('A_SPLITCELL', 'Split cell at cursor'),
                ('wxID_EXECUTE', 'Run'),
              ])
                PopupMenuItem(value: name, child: Text(label)),
            ],
          ),
        ],
      ),
      body: Column(
        children: [
          Expanded(
            child: LayoutBuilder(
              builder: (context, constraints) {
                viewport = constraints.biggest;
                return InteractiveViewer(
                  transformationController: view,
                  constrained: false,
                  minScale: 0.25,
                  maxScale: 4,
                  boundaryMargin: const EdgeInsets.all(200),
                  // On the desktop, dragging selects, see _wheel() for scrolling and zooming.
                  panEnabled: !_desktop,
                  scaleEnabled: !_desktop,
                  child: Listener(
                    onPointerSignal: _wheel,
                    onPointerDown: _desktop ? _down : null,
                    onPointerMove: _desktop ? _move : null,
                    // On the desktop, _down() and _move() take the mouse at once, without the
                    // wait of a GestureDetector to tell a click from a double click.
                    child: GestureDetector(
                      onTapUp: _desktop
                          ? null
                          : (d) {
                              _redraw(sheet.tap(d.localPosition));
                              inputfocus.requestFocus();
                              // Also when focused, after the keyboard on the screen was closed.
                              SystemChannels.textInput.invokeMethod('TextInput.show');
                            },
                      onDoubleTapDown: _desktop
                          ? null
                          : (d) => _redraw(sheet.tap(d.localPosition, twice: true)),
                      onDoubleTap: _desktop ? null : () {},
                      child: CustomPaint(
                        size: size,
                        painter: SheetPainter(ops, () => setState(() {})),
                      ),
                    ),
                  ),
                );
              },
            ),
          ),
          // Takes the typed text, see _sentinel.
          SizedBox(
            height: 1,
            child: Focus(
              onKeyEvent: _key,
              child: TextField(
                controller: input,
                focusNode: inputfocus,
                autofocus: true,
                autocorrect: false,
                enableSuggestions: false,
                showCursor: false,
                enableInteractiveSelection: false,
                style: const TextStyle(fontSize: 1, color: Color(0x00000000)),
                decoration: const InputDecoration(border: InputBorder.none),
                onChanged: _typed,
                onSubmitted: (_) {
                  _action('A_ENTERCELL');
                  inputfocus.requestFocus();
                },
              ),
            ),
          ),
          SingleChildScrollView(
            scrollDirection: Axis.horizontal,
            child: Row(
              children: [
                _button(Icons.arrow_back, 'Left', () => _action('A_LEFT')),
                _button(Icons.arrow_upward, 'Up', () => _action('A_UP')),
                _button(Icons.arrow_downward, 'Down', () => _action('A_DOWN')),
                _button(Icons.arrow_forward, 'Right', () => _action('A_RIGHT')),
                _button(Icons.edit, 'Edit cell (Enter)', () => _action('A_ENTERCELL')),
                _button(Icons.close, 'Stop editing (Escape)', () => _action('A_CANCELEDIT')),
                _button(Icons.backspace_outlined, 'Delete', () => _action('A_DELETE')),
                _button(Icons.undo, 'Undo', () => _action('wxID_UNDO')),
                _button(Icons.redo, 'Redo', () => _action('wxID_REDO')),
                _button(Icons.zoom_in, 'Zoom into the grid', () {
                  sheet.zoom(1);
                  _redraw();
                }),
                _button(Icons.zoom_out, 'Zoom out', () {
                  sheet.zoom(-1);
                  _redraw();
                }),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

// Draws the ops of Sheet.render().
class SheetPainter extends CustomPainter {
  final Int32List ops;
  final VoidCallback imageloaded;
  SheetPainter(this.ops, this.imageloaded);

  static final _images = <int, ui.Image?>{};
  static final _texts = <(String, int, int, int), TextPainter>{};

  ui.Image? _image(int i) {
    if (_images.containsKey(i)) return _images[i];
    _images[i] = null;
    ui.decodeImageFromList(Sheet.image(i), (image) {
      _images[i] = image;
      imageloaded();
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
          final s = String.fromCharCodes(ops, i, i + n);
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
          final x = next() + 0.5, y = next() + 0.5, up = next() != 0;
          final p = Paint()
            ..color = const Color(0xFF808080)
            ..style = PaintingStyle.stroke;
          canvas.drawPath(
            Path()
              ..moveTo(x, up ? y + 8 : y)
              ..quadraticBezierTo(x, up ? y + 4 : y + 4, x + 4, y + 4)
              ..lineTo(x + 8, y + 4),
            p,
          );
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

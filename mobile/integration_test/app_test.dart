import 'package:material_ui/material_ui.dart';

import 'dart:io' if (dart.library.js_interop) 'package:treesheets/web/io.dart';

import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:image/image.dart' as img;
import 'package:integration_test/integration_test.dart';
import 'package:treesheets/core.dart';
import 'package:treesheets/files.dart'
    if (dart.library.js_interop) 'package:treesheets/web/files.dart';
import 'package:treesheets/main.dart';

// Opens the document that --dart-define=TS_FILE=<path> names (the tutorial), and edits it as a
// user would, with a screenshot after each step on phones and tablets (the desktop has none). The
// browser has no such file, and opens the tutorial from the menu.
void main() {
  final binding = IntegrationTestWidgetsFlutterBinding.ensureInitialized();
  testWidgets('edit the tutorial', (tester) async {
    const file = String.fromEnvironment('TS_FILE');
    await loadCore();
    if (kIsWeb) tester.testTextInput.register(); // or else the browser takes back what is entered
    // The browser has no status bar, for which the places tapped at below leave room.
    const app = TreeSheetsApp(file == '' ? null : file);
    await tester.pumpWidget(
      kIsWeb ? const Padding(padding: EdgeInsets.only(top: 60), child: app) : app,
    );
    await tester.pumpAndSettle();
    Sheet sheet() => (tester.state(find.byType(SheetPage)) as dynamic).sheet as Sheet;
    var n = 0;
    Future<void> step(String name) async {
      await tester.pumpAndSettle(const Duration(milliseconds: 500));
      await tester.pump(const Duration(milliseconds: 500)); // for the last frame to show
      if (Platform.isAndroid || Platform.isIOS) await binding.takeScreenshot('${++n}_$name');
    }

    // Scrolls to the button below the document, which has more than fit on a phone.
    Future<void> press(String tip) async {
      while (find.byType(SnackBar).evaluate().isNotEmpty) {
        await tester.pump(const Duration(milliseconds: 100)); // which covers the buttons
      }
      await tester.ensureVisible(find.byTooltip(tip));
      await tester.pumpAndSettle();
      await tester.tap(find.byTooltip(tip));
      await tester.pumpAndSettle();
    }

    if (kIsWeb) {
      await tester.tap(find.byTooltip('Open navigation menu'));
      await tester.pumpAndSettle();
      await tester.tap(find.text('Tutorial'));
    }
    await step('open');
    if (file.isNotEmpty) expect(find.text(file.split('/').last), findsOneWidget);
    // A cell of the basics in the tutorial, which is larger on the desktop.
    final cell = kIsWeb || Platform.isAndroid || Platform.isIOS
        ? const Offset(220, 420)
        : const Offset(400, 560);
    await tester.tapAt(cell);
    await step('select');
    await tester.tapAt(cell);
    await step('edit');
    // What the keyboard types, after the sentinels of the hidden text field.
    await tester.enterText(find.byType(TextField), '\u200B\u200BHallo ');
    await step('type');
    await press('Undo');
    await step('undo');
    // Copies a cell into a new row below it, changes that, and searches for a text and replaces it.
    Future<void> copyAndSearch() async {
      if (sheet().editing) await press('Stop editing (Escape)');
      await tester.pumpAndSettle();
      final before = sheet().size;
      for (final button in ['Copy', 'Down', 'Paste']) {
        await press(button);
      }
      await step('paste');
      expect(sheet().size.height, greaterThan(before.height));
      // Colors the text of the new cell red.
      if (sheet().selection!.isEmpty) await press('Up');
      await press('Color');
      await tester.tap(find.text('Text'));
      await tester.pumpAndSettle();
      await tester.tap(find.bySemanticsLabel('#ff0000'));
      await step('color');
      expect(sheet().color('A_TEXTCOLOR'), 0x0000FF);
      await tester.tapAt(const Offset(200, 200)); // beside the sheet, which closes
      await tester.pumpAndSettle();
      expect(find.text('Reset colors'), findsNothing);
      // Makes its text larger, and its column wider.
      final (textsize, colwidth, image) = sheet().sizes!;
      await press('Size');
      await tester.tap(find.byTooltip('Text size: more'));
      await tester.tap(find.byTooltip('Column width: more'));
      await step('size');
      expect(sheet().sizes, (textsize + 1, colwidth + 5, image));
      await tester.tapAt(const Offset(200, 200));
      await tester.pumpAndSettle();
      await tester.tap(find.byTooltip('Show menu'));
      await step('menu');
      await tester.tap(find.text('Search'));
      await tester.pumpAndSettle();
      await tester.enterText(find.widgetWithText(TextField, 'Search'), 'grid');
      await tester.tap(find.byTooltip('Next match'));
      await step('search');
      final match = sheet().selection;
      await tester.tap(find.byTooltip('Next match'));
      await tester.pumpAndSettle();
      expect(sheet().selection, isNot(match));
      await tester.tap(find.byTooltip('Replace'));
      await tester.pumpAndSettle();
      await tester.enterText(find.widgetWithText(TextField, 'Replace with'), 'table');
      await tester.tap(find.text('All'));
      await step('replace');
      expect(sheet().action('A_SEARCHNEXT'), 'No matches for search.');
      await tester.tap(find.byTooltip('Close search'));
      await step('close');
      expect(find.byTooltip('Next match'), findsNothing);
      // Gives a cell of a new document a note, and links it to the one above.
      await tester.tap(find.byTooltip('New'));
      await tester.pumpAndSettle();
      for (final text in ['Hallo', 'Welt']) {
        sheet().type(text);
        sheet().action('A_ENTERCELL');
      }
      await press('Up');
      await press('Note');
      await tester.enterText(find.widgetWithText(TextField, 'Empty to remove the note'), 'A\nB');
      await step('note');
      await tester.tap(find.text('OK'));
      await tester.pumpAndSettle();
      expect(sheet().note, 'A\nB');
      await press('Link');
      await tester.tap(find.text('Cell'));
      await tester.pumpAndSettle();
      await tester.enterText(find.widgetWithText(TextField, 'Text of the cell'), 'Hallo');
      await step('link');
      await tester.tap(find.text('OK'));
      await tester.pumpAndSettle();
      expect(sheet().link, ('Hallo', true));
      final linked = sheet().selection;
      await press('Open link');
      expect(sheet().selection, isNot(linked));
      // Puts an image into that, which shows smaller than its pixels.
      final wide = img.encodePng(img.Image(width: 800, height: 200));
      expect(sheet().setImage(wide, 400), '');
      await press('Size');
      expect(find.text('50%'), findsOneWidget);
      await tester.tap(find.byTooltip('Image: more'));
      await step('image');
      expect(sheet().sizes!.$3, 63);
      // A photo is turned upright and made smaller, what is fine already stays the same.
      final photo = img.Image(width: 400, height: 200)..exif.imageIfd.orientation = 6;
      final upright = img.decodeJpg(await embeddable(img.encodeJpg(photo), 100))!;
      expect((upright.width, upright.height), (50, 100));
      expect(await embeddable(wide, 800), same(wide));
    }

    final path = find.byIcon(Icons.chevron_right);
    TransformationController view() =>
        tester.widget<InteractiveViewer>(find.byType(InteractiveViewer)).transformationController!;

    Offset viewAt() => tester.getTopLeft(find.byType(InteractiveViewer));

    // Types with an input method, which composes a text before it commits it.
    Future<void> compose() async {
      await tester.tapAt(const Offset(200, 200)); // closes the sizes
      await tester.pumpAndSettle();
      await tester.tap(find.byTooltip('New'));
      await tester.pumpAndSettle();
      Future<void> tap(Offset p) async {
        await tester.pump(const Duration(milliseconds: 500)); // or else it is a double click
        await tester.tapAt(MatrixUtils.transformPoint(view().value, p) + viewAt());
        await tester.pumpAndSettle();
      }

      await press('Edit cell (Enter)');
      await tester.showKeyboard(find.byType(TextField));
      const sentinel = '\u200B\u200B';
      Future<void> enter(String text, [int composed = 0]) async {
        tester.testTextInput.updateEditingValue(
          TextEditingValue(
            text: text,
            selection: TextSelection.collapsed(offset: text.length),
            composing: composed == 0
                ? TextRange.empty
                : TextRange(start: text.length - composed, end: text.length),
          ),
        );
        await tester.pump(const Duration(milliseconds: 10));
      }

      String text() {
        sheet().action('A_END'); // or else all cells are selected if all of the text is
        sheet().action('wxID_SELECTALL');
        sheet().action('wxID_COPY');
        final copied = sheet().copied ?? '';
        sheet().action('A_END');
        return copied;
      }

      // The cell shows what is composed, which the committed text then replaces.
      await enter('${sentinel}n', 1);
      await enter('${sentinel}ni', 2);
      expect(text(), 'ni');
      await enter('$sentinel\u4F60', 1);
      await enter('$sentinel\u4F60');
      expect(text(), '\u4F60');
      // Emojis that share their first half in UTF-16.
      await enter('$sentinel\u{1F600}', 2);
      await enter('$sentinel\u{1F601}');
      expect(text(), '\u4F60\u{1F601}');
      // Keyboards on the screen may send no key for a backspace, but just the shorter text.
      await enter('${sentinel}abc');
      await enter('\u200B');
      expect(text(), '\u4F60\u{1F601}ab');
      await enter('\u200B');
      await enter('');
      expect(text(), '\u4F60');
      // What is composed stays in its cell when another one is selected, and isn't typed there.
      await enter('${sentinel}ha', 2);
      final first = sheet().selection!; // which the text made larger
      await tap(first.bottomCenter + Offset(0, first.height / 2));
      if (!sheet().editing) await press('Edit cell (Enter)');
      await tester.showKeyboard(find.byType(TextField));
      expect(text(), '');
      // The text field is at the cell, where input methods then show their candidates.
      final cell = MatrixUtils.transformRect(view().value, sheet().selection!).shift(viewAt());
      final field = tester.getRect(find.byType(TextField));
      expect((field.topLeft - cell.bottomLeft).distance, lessThan(2));
      await enter('${sentinel}b');
      expect(text(), 'b');
      await tap(first.center);
      if (!sheet().editing) await press('Edit cell (Enter)');
      expect(text(), '\u4F60ha');
      await step('composed');
    }

    if (!Platform.isAndroid && !Platform.isIOS) {
      await press('Stop editing (Escape)');
      final ctrl = Platform.isMacOS ? LogicalKeyboardKey.metaLeft : LogicalKeyboardKey.controlLeft;
      final mouse = TestPointer(9, PointerDeviceKind.mouse)..hover(cell);
      Future<void> wheel(double step) async {
        await tester.sendEventToBinding(mouse.scroll(Offset(0, step)));
        await tester.pump();
      }

      // Dragging with the middle button scrolls, and doesn't select.
      final selection = sheet().selection, y = view().value.getTranslation().y;
      final drag = await tester.startGesture(
        cell,
        kind: PointerDeviceKind.mouse,
        buttons: kMiddleMouseButton,
      );
      for (final d in [-60.0, 60.0]) {
        await drag.moveBy(Offset(0, d));
        await tester.pumpAndSettle();
        expect(view().value.getTranslation().y, moreOrLessEquals(d < 0 ? y - 60 : y));
      }
      await drag.up();
      expect(sheet().selection, selection);
      // Dragging the knob down onto the next cell selects both, and a click on it changes nothing.
      final corner = MatrixUtils.transformPoint(view().value, selection!.bottomRight) + viewAt();
      final knob = await tester.startGesture(corner, kind: PointerDeviceKind.mouse);
      expect(sheet().selection, selection);
      for (var i = 0; i < 6; i++) {
        await knob.moveBy(const Offset(-2, 5));
        await tester.pump();
      }
      await knob.up();
      expect(sheet().selection!.topLeft, selection.topLeft);
      expect(sheet().selection!.height, greaterThan(selection.height));
      await tester.tapAt(cell);
      await tester.pumpAndSettle();
      expect(sheet().selection, selection);
      // Shift and Enter put a grid into the cell, as the button does.
      final size = sheet().size;
      await tester.sendKeyDownEvent(LogicalKeyboardKey.shiftLeft);
      await tester.sendKeyEvent(LogicalKeyboardKey.enter);
      await tester.sendKeyUpEvent(LogicalKeyboardKey.shiftLeft);
      await tester.pumpAndSettle();
      final grid = sheet().size;
      expect(grid.height, greaterThan(size.height));
      await press('Undo');
      expect(sheet().size, size);
      await press('Subgrid (Shift+Enter)');
      expect(sheet().size, grid);
      await press('Undo');

      // Ctrl and the wheel zoom through the levels, in and out.
      final before = view().value.clone();
      await tester.sendKeyDownEvent(ctrl);
      var steps = 0;
      for (; path.evaluate().isEmpty && steps < 40; steps++) {
        await wheel(-53);
      }
      expect(path, findsWidgets);
      for (var i = 0; path.evaluate().isNotEmpty && i < 80; i++) {
        await wheel(53);
      }
      expect(path, findsNothing);
      await tester.sendKeyUpEvent(ctrl);
      await tester.pumpAndSettle();
      // A step before, releasing Ctrl does it, unless the wheel is turned back: then the view stays.
      for (final back in [true, false]) {
        view().value = before.clone();
        await tester.pump();
        await tester.sendKeyDownEvent(ctrl);
        for (var i = 1; i < steps; i++) {
          await wheel(-53);
        }
        if (back) await wheel(53);
        expect(path, findsNothing);
        final zoomed = view().value.clone();
        await tester.sendKeyUpEvent(ctrl);
        await tester.pumpAndSettle();
        expect(path, back ? findsNothing : findsWidgets);
        if (back) expect(view().value, zoomed);
      }
      // Zooming all the way out and in again leads back to what is under the pointer, also with a
      // pause between.
      Future<void> through(double step) async {
        await tester.sendKeyDownEvent(ctrl);
        for (var i = 0; i < 80; i++) {
          await wheel(step);
        }
        await tester.sendKeyUpEvent(ctrl);
        await tester.pumpAndSettle();
      }

      await through(-53);
      final inside = sheet().path, there = view().toScene(cell - viewAt());
      expect(inside, isNotEmpty);
      await through(53);
      expect(path, findsNothing);
      await through(-53);
      expect(sheet().path, inside);
      expect((view().toScene(cell - viewAt()) - there).distance, lessThan(2));
      // Without a pause, it takes no longer to get in after going on at the limit.
      await tester.sendKeyDownEvent(ctrl);
      for (var i = 0; i < 160; i++) {
        await wheel(i < 80 ? 53 : -53);
      }
      await tester.sendKeyUpEvent(ctrl);
      await tester.pumpAndSettle();
      expect(sheet().path, inside);
      expect((view().toScene(cell - viewAt()) - there).distance, lessThan(2));
      // The button shows the selection.
      await press('Zoom out');
      final selected = MatrixUtils.transformRect(view().value, sheet().selection!);
      expect(
        (Offset.zero & tester.getSize(find.byType(InteractiveViewer))).contains(selected.center),
        true,
      );
      while (path.evaluate().isNotEmpty) {
        await press('Zoom out');
      }
      await copyAndSearch();
      return compose(); // the rest is for touch
    }
    // The keyboard shows only while editing: not after a tap on another cell, and again after a
    // second tap in that, wherever: also near its border, and on the knob at its bottom right.
    // In the browser, the field takes the focus back after a simulated tap, unlike after a real one,
    // so this isn't checked there.
    void keyboard(bool shows, [String? reason]) {
      final focus = tester.widget<TextField>(find.byType(TextField)).focusNode!;
      if (!kIsWeb) expect(focus.hasFocus, shows, reason: reason);
    }

    keyboard(true);
    const other = Offset(220, 510); // the cell of step (3)
    // Of the cell of step (2), which is selected.
    final edges = MatrixUtils.transformRect(
      tester
          .widget<InteractiveViewer>(find.byType(InteractiveViewer))
          .transformationController!
          .value,
      sheet().selection!,
    ).shift(tester.getTopLeft(find.byType(InteractiveViewer)));
    for (final p in [cell, edges.topLeft, edges.bottomRight, edges.bottomLeft]) {
      await tester.tapAt(other);
      await tester.pump(const Duration(milliseconds: 500));
      keyboard(false, 'other cell, before $p');
      await tester.tapAt(cell);
      await tester.pump();
      keyboard(false, 'selected, before $p');
      await tester.tapAt(p);
      await tester.pump();
      keyboard(true, 'tapped again at $p');
    }
    await step('again');
    await press('Stop editing (Escape)'); // stops editing, the cell stays selected
    // Drags the knob of the selection down onto the cell of step (3), which selects both.
    final knob = await tester.startGesture(edges.bottomRight + const Offset(3, 3));
    for (var y = 460.0; y <= 520; y += 10) {
      await knob.moveTo(Offset(edges.right + 3, y));
      await tester.pump();
    }
    await knob.up();
    await step('knob');
    await tester.tap(find.byTooltip('Open navigation menu'));
    await step('drawer');
    await tester.tap(find.text('Tutorial').last);
    await step('tutorial');
    await tester.tap(find.byTooltip('Open navigation menu'));
    await step('documents');
    await tester.tapAt(const Offset(390, 500)); // beside the drawer, which closes
    await tester.pumpAndSettle();
    // Spreading two fingers zooms into the table between them, here two levels, which the path above
    // shows, and pinching them out of it, one level. The path goes back to the root.
    Future<void> pinch(double from, double to) async {
      const middle = Offset(200, 620);
      final a = await tester.startGesture(middle - Offset(0, from / 2), pointer: 7);
      final b = await tester.startGesture(middle + Offset(0, from / 2), pointer: 8);
      for (var i = 1; i <= 20; i++) {
        final d = Offset(0, (from + (to - from) * i / 20) / 2);
        await a.moveTo(middle - d);
        await b.moveTo(middle + d);
        await tester.pump();
      }
      await a.up();
      await b.up();
    }

    expect(path, findsNothing);
    await pinch(80, 340);
    await step('inside');
    expect(path, findsNWidgets(2));
    await pinch(340, 60);
    await step('outside');
    expect(path, findsOneWidget);
    await tester.tap(find.widgetWithText(TextButton, 'Tutorial'));
    await step('root');
    expect(path, findsNothing);
    // The whole document shows centered, and stays there when a finger moves a bit.
    final before = view().value.clone();
    final finger = await tester.startGesture(const Offset(200, 450));
    await finger.moveBy(const Offset(25, 0));
    await tester.pump();
    await finger.moveBy(const Offset(-25, 0));
    await finger.up();
    await step('still');
    expect(view().value, before);
    // Holding a finger on a cell folds the grid it is in, so that the document gets smaller, and
    // again unfolds it, but lifting it before doesn't.
    final document = find.byWidgetPredicate((w) => w is CustomPaint && w.painter is SheetPainter);
    Size size() => tester.getSize(document);
    Future<void> hold(Offset p, int ms) async {
      final finger = await tester.startGesture(p);
      await tester.pump(Duration(milliseconds: ms));
      await finger.up();
    }

    // In the grid of the basics, near the top.
    final shown = tester.getRect(document), unfolded = size();
    final inside = shown.topLeft + Offset(shown.width * 0.35, shown.height * 0.11);
    await hold(inside, 600);
    await step('held');
    expect(size(), unfolded);
    await hold(inside, 1100);
    await step('folded');
    expect(size().height, lessThan(unfolded.height));
    await press('Undo');
    await step('unfolded');
    expect(size(), unfolded);
    await copyAndSearch();
    await compose();
  });
}

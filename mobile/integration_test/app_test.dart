import 'package:material_ui/material_ui.dart';

import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:integration_test/integration_test.dart';
import 'package:treesheets/main.dart';

// Opens the document that --dart-define=TS_FILE=<path> names (the tutorial), and edits it as a
// user would, with a screenshot after each step on phones and tablets (the desktop has none).
void main() {
  final binding = IntegrationTestWidgetsFlutterBinding.ensureInitialized();
  testWidgets('edit the tutorial', (tester) async {
    const file = String.fromEnvironment('TS_FILE');
    await tester.pumpWidget(TreeSheetsApp(file.isEmpty ? null : file));
    await tester.pumpAndSettle();
    var n = 0;
    Future<void> step(String name) async {
      await tester.pumpAndSettle(const Duration(milliseconds: 500));
      if (Platform.isAndroid || Platform.isIOS) await binding.takeScreenshot('${++n}_$name');
    }

    await step('open');
    if (file.isNotEmpty) expect(find.text(file.split('/').last), findsOneWidget);
    const cell = Offset(220, 420); // the cell of step (2) of the tutorial
    await tester.tapAt(cell);
    await step('select');
    await tester.tapAt(cell);
    await step('edit');
    // What the keyboard types, after the sentinels of the hidden text field.
    await tester.enterText(find.byType(TextField), '\u200B\u200BHallo ');
    await step('type');
    await tester.tap(find.byIcon(Icons.undo));
    await step('undo');
    if (!Platform.isAndroid && !Platform.isIOS) return; // the rest is for touch
    // The keyboard shows only while editing: not after a tap on another cell, and again after a
    // second tap in that, wherever: also near its border, and on the knob at its bottom right.
    bool keyboard() => tester.widget<TextField>(find.byType(TextField)).focusNode!.hasFocus;
    expect(keyboard(), true);
    const other = Offset(220, 510); // the cell of step (3)
    const edges = Rect.fromLTRB(56, 398, 382, 451); // of the cell of step (2)
    for (final p in [cell, edges.topLeft, edges.bottomRight, edges.bottomLeft]) {
      await tester.tapAt(other);
      await tester.pump(const Duration(milliseconds: 500));
      expect(keyboard(), false, reason: 'other cell, before $p');
      await tester.tapAt(cell);
      await tester.pump();
      expect(keyboard(), false, reason: 'selected, before $p');
      await tester.tapAt(p);
      await tester.pump();
      expect(keyboard(), true, reason: 'tapped again at $p');
    }
    await step('again');
    await tester.tap(find.byIcon(Icons.close)); // stops editing, the cell stays selected
    // Drags the knob of the selection down onto the cell of step (3), which selects both.
    final knob = await tester.startGesture(const Offset(385, 454));
    for (var y = 460.0; y <= 520; y += 10) {
      await knob.moveTo(Offset(385, y));
      await tester.pump();
    }
    await knob.up();
    await step('knob');
    await tester.tap(find.byTooltip('Open navigation menu'));
    await step('drawer');
    await tester.tap(find.text('Tutorial'));
    await step('tutorial');
    await tester.tap(find.byTooltip('Open navigation menu'));
    await step('documents');
  });
}

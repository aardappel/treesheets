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
  });
}

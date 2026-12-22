// The files of the browser, see web/files.dart. Elsewhere, the app uses those of the system.
import 'core.dart';

Future<void> loadCore() async {}

typedef Lost = ({String path, String key, bool named});

Future<List<Lost>> startFiles({
  required bool Function() modified,
  required void Function() failed,
}) => throw UnsupportedError('');
Future<String?> pickFile() => throw UnsupportedError('');
void openedFile(String path, Sheet? sheet) => throw UnsupportedError('');
void restoredFile(Lost lost, Sheet sheet) => throw UnsupportedError('');
Future<String?> saveFile(Sheet sheet, bool saveas, Future<String?> Function() askname) =>
    throw UnsupportedError('');
void changedFile(Sheet sheet) => throw UnsupportedError('');
void closedFile(Sheet sheet) => throw UnsupportedError('');

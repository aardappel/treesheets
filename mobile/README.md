# TreeSheets for phones and tablets

A Flutter app on the cells of TreeSheets: `libTreeSheetsCore`, built from the same sources as the
TreeSheets desktop app (see `src/core.h` and "Two frontends on the same cells" in `AGENTS.md`).

```sh
flutter run -d linux                      # try it out on Linux, optionally with a .cts file
flutter run -d windows                    # or on Windows, with Visual Studio
flutter run                               # or on an iPhone or its simulator, on a Mac with Xcode
flutter build apk                         # Android, with the NDK and the CMake of the Android SDK
```

It opens and saves TreeSheets files (with the file dialogs of the system on the desktop, in its own folder on
Android, and with the document picker of iOS, also from iCloud Drive or Dropbox, or when other apps open them in it), and shows and edits them: tap
a cell to select it, tap it again to edit its text, then double tap to select a word, drag the knob of the selection to
extend it, hold a cell to fold or unfold its grid (or the one it is in), pinch to zoom. Spreading two fingers until a grid outgrows the screen zooms into it, as Zoom In does in
the wx app, and pinching until the view is much smaller than the screen zooms out of it; the path above the document
shows where you are, and goes back. The title (or ☰) lists the open documents, to switch between them, and opens the
tutorial, in the language of the device.

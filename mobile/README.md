# TreeSheets for phones and tablets

A Flutter app on the cells of TreeSheets: `libTreeSheetsCore`, built from the same sources as the
TreeSheets desktop app (see `src/core.h` and "Two frontends on the same cells" in `AGENTS.md`). "The Flutter app" in the `README.md` of the repository has what each platform needs to build it.

```sh
flutter run -d linux                      # try it out on Linux, optionally with a .cts file
flutter run -d windows                    # or on Windows, with Visual Studio
flutter run -d macos                      # or on a Mac, with Xcode and CMake
flutter run                               # or on an iPhone or its simulator, on a Mac with Xcode
./build_web.sh --core-only && flutter run -d chrome   # or in the browser, with Emscripten
flutter build apk                         # Android, with the NDK and the CMake of the Android SDK
```

It opens and saves TreeSheets files with the file dialogs of the system, on phones and tablets also in other apps, such
as iCloud Drive, Dropbox, Google Drive or Cryptomator, and on iOS when other apps open them in it. It shows and edits
them like this:

| | Phones and tablets | Desktop |
| --- | --- | --- |
| Select a cell | Tap it | Click it |
| Edit its text | Tap it again | Click it again |
| Select a word | Double tap while editing | Double click |
| Extend the selection | Drag its knob | Drag, or drag its knob |
| Fold or unfold a grid | Hold a cell that has it, or that is in it | Fold in the menu |
| Scroll | Drag | Mouse wheel (sideways with Shift), drag with the middle mouse button, or two fingers on the trackpad |
| Zoom | Pinch | Ctrl (Cmd on macOS) and the mouse wheel, or pinch on the trackpad |

Spreading two fingers until a grid outgrows the screen zooms into it, as Zoom In does in the wx app, and pinching until
the view is much smaller than the screen zooms out of it. A blue frame shows this before you lift the fingers: moving them
back a little takes it back, to just look closer or from further away. Ctrl and the mouse wheel do the same once Ctrl is
released, and a pinch on the trackpad when it ends. They also do it when you go on zooming against the blue frame, so
that you get through many levels at once. The buttons below do this as well. The path above
the document shows where you are, and goes back.

The menu has the other actions on the cells, by kind, such as marking them as operations and running these. A text that
begins with `=` is a formula. With a keyboard, Shift and the arrows extend the selection, and Ctrl (Cmd on macOS and iOS)
and the arrows move the selected cells. Shift+Enter (or the grid button below the document) puts a grid into the cell.

Cut, copy and paste keep the styles and grids of cells within the app, and are tab-separated or indented text for other
apps. Search in the menu (Ctrl+F) highlights the cells with a text in all open documents, goes from one to the next, and
replaces it (Ctrl+H).

Color in the menu (or the palette below the document) colors the selected cells, their text, or the border of their grid.
Size, next to it, makes their text larger or smaller, and their columns wider or narrower.

A triangle in the corner of a cell marks a note, which opens with a tap on it. Note below the document (Ctrl+E) edits
that of the selected cell, and Link (Ctrl+K) what its text, or the selected part, links to: a web page, a file, or the
nearest cell with a text. Open link (F5), or on the desktop Ctrl and a click on it (Cmd on macOS), goes there.

Image puts a picture into the selected cell, from a file, or on phones and tablets also a photo from the library or the
camera, and Paste one from the clipboard. It shows at most 400 wide at first, which Size changes. Photos larger than 3000
pixels are made smaller on phones and tablets.

Unsaved changes are kept in the app a few seconds after they were made, and when you leave it. If it was closed, or ended
by the system, before they were saved, it restores them when it starts the next time. Documents of other apps then have to
be saved where they were by choosing the place again. Those of a document with a password are encrypted there too.

The title (or ☰) lists the open documents, to switch between them, and opens the tutorial, in the language of the
device, and About, which has the version of the app.

## The browser

Documents stay on the device, they are not sent to the server:

- Chrome and Edge open files and save them in place, after they asked for it once. The other browsers download a file each
  time it is saved.
- Unsaved changes are kept in the storage of the browser, a few seconds after they were made. If the tab was closed, the
  app restores them when it is opened the next time. Those of a document with a password are encrypted there too.
- The browser keeps some keys for itself, such as Ctrl+N and Ctrl+W.
- For scripts that its own font doesn't have, such as Chinese or Arabic, and for emoji, the app loads fonts from Google
  Fonts, which learns the scripts and the address of the device from that, but not the text.

The cells are WebAssembly there (`TreeSheetsCore.wasm`), which `lib/web/ffi.dart` calls in place of `dart:ffi`.
`lib/web/files.dart` has the files.

## Publishing

Each release (see "Git, CI and releases" in `AGENTS.md`) also goes to the internal testers on Google Play and to
TestFlight, for each of the two that the repository has the secrets for. Releasing it to all is then done by hand in the
Play Console and in App Store Connect. The version is that of the release, and the build number that of the CI run.

Google Play:

1. Create the app `com.strlen.treesheets` in the Play Console, and choose to provide the app signing key: that of the
   APKs on GitHub, so that these and the app from Google Play install over each other.
2. Upload the first bundle to the internal testing track by hand (`flutter build appbundle`, signed with the same key as
   the APK), as the API only takes updates.
3. Create a service account in the Google Cloud console with the Google Play Android Developer API enabled, invite it in
   the Play Console with the permission to release to testing tracks, and store its JSON key as the secret
   `PLAY_SERVICE_ACCOUNT`.

App Store:

1. Create the app with the bundle ID `com.strlen.treesheets` in App Store Connect, with a membership of the Apple
   Developer Program.
2. Create an API key there with the role Admin, which signing in the cloud needs, and store it as the secrets
   `APPSTORE_KEY` (the text of the `.p8` file), `APPSTORE_KEY_ID`, `APPSTORE_ISSUER_ID` and `APPSTORE_TEAM_ID`.
3. Answer the questions on encryption for the first build: TreeSheets has its own, for files with a password.

F-Droid builds each release from its tag, by the recipe `metadata/com.strlen.treesheets.yml` in
[fdroiddata](https://gitlab.com/fdroid/fdroiddata), and needs no secret. It finds the release by the `fdroid.txt` that is
released next to the APK, and publishes that APK, with our signature, only if its own build is identical. So both have to
be built the same way: a change in how `build.yml` builds the APK (the path, the arguments, the version of the CMake or
the NDK) may need one in the recipe as well. The description and the screenshots there are those in `fastlane/`.

The icon of iOS is made from `ios/icon.svg`, that of Android is `ic_launcher_foreground.xml`.

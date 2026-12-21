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

The icon of iOS is made from `ios/icon.svg`, that of Android is `ic_launcher_foreground.xml`.

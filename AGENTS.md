# AGENTS.md

Guidance for AI coding agents working on TreeSheets, a free-form hierarchical data organizer
(hierarchical spreadsheet) written in C++20 on top of wxWidgets. See `README.md` for the user-facing
overview; this file covers what you need to change the code safely.

## Repository layout

| Path | Contents |
| ---- | -------- |
| `src/` | All source code (≈14k lines, almost entirely headers) |
| `mobile/` | Flutter app for phones and tablets (Android, iOS, the Linux, Windows and macOS desktop, and the browser) on the cells, through `libTreeSheetsCore` |
| `TS/` | User-facing data: `docs/`, `examples/*.cts`, `images/`, `scripts/*.lobster`, `translations/`, `readme*.html` |
| `tests/` | `render.cpp` and what it expects the cells to draw, see [Building](#building) |
| `cmake/` | CMake modules: `Lobster.cmake`, `WxPdfDoc.cmake`, `Monocypher.cmake`, `Unibreak.cmake`, `EmbedFiles.cmake`, `Localization.cmake`, `Packaging.cmake`, `MacSign.cmake` (signs the macOS bundle before the .dmg is made, ad hoc or with a Developer ID), `UpdateScriptReference.cmake` |
| `platform/` | Per-OS files: Linux desktop/metainfo/MIME, `lsan.supp`, `toolchain-mingw64.cmake`; macOS `Info.plist`/icon, `TreeSheets.entitlements`, `toolchain-mingw64.cmake`; Windows `.rc`/icon |
| `.github/workflows/build.yml` | CI: Linux (x64, arm64; .deb and AppImage), Windows MSVC (x64, arm64), macOS (universal), the Android APK, the Flutter app on Windows, on macOS, on iOS (in the simulator, with `mobile/integration_test`) and for the browser (in Chrome, with the same test, packed as a ZIP file), then a release per release marker tag |
| `.claude/skills/treesheets-agent/` | Skill and wire protocol for driving a running TreeSheets over its agent socket |
| `.claude-plugin/` | `marketplace.json` and `plugin.json` that publish that skill as the Claude Code plugin `treesheets` |

### Unity build: one translation unit

`src/main.cpp` is the only TreeSheets `.cpp` file (plus `src/lobster_impl.cpp` for the Lobster
bindings, `src/stdafx.cpp` for the MSVC PCH, and `src/macos.mm` on macOS). It defines the global
constants and the `A_*` action enum, then `#include`s every other header in dependency order
inside `namespace treesheets` (the Lobster implementation in `treesheets_impl.h` comes first):

```
drawing.h image.h text.h cell.h grid.h selection.h encryption.h evaluator.h sheet.h
document.h system.h wxtools.h tscanvas.h commands.h tsframe.h agent_server.h tsapp.h
```

Without the GUI (`wxUSE_GUI=0`), `core.h` takes the place of `document.h` to `tsapp.h`, and the C
functions of `capi.h` follow the struct.

As a result:
- New headers must be added to that include list at the right position. Headers have no
  include guards or includes of their own. They rely on what comes before them.
- All system/wx/std includes go in `src/stdafx.h` (the precompiled header), which also does
  `using namespace std;`.
- Everything is one namespace, so avoid short global names that can clash with Windows
  headers. For example, `TA_*`, `DT_*`, `SW_*` and `WM_*` are macros in `wingdi.h`/`winuser.h`.
  Such clashes build on Linux but break the Windows build.
- Some headers are included inside a struct scope. Don't add namespace-level `inline`
  variables there. Use `static inline` members or function-local statics.
- The cells (`drawing.h` to `sheet.h`) do without wx's GUI, so that another frontend can
  use them: they take a `Sheet`, not a `Document`, use `Rect`/`Point`, and draw through the
  `DC` template parameter (`Painter` in `wxtools.h`, `Core::Painter` in `core.h`). The target
  `TreeSheetsCore` compiles them with `wxUSE_GUI=0` (`cmake --build <builddir> --target
  TreeSheetsCore`), as Linux CI does for `test-render`. GUI-only includes go in the `#if wxUSE_GUI` part of
  `stdafx.h`.

### Two frontends on the same cells

The wxWidgets app (`TreeSheets`) and the Flutter app in `mobile/` share all of `drawing.h` to
`sheet.h`. `Core` in `core.h` is the `Sheet` of the Flutter app, as `Document` is that of the wx
app: it lays out and draws the cells with the fonts of Flutter, which it measures through callbacks,
and records what is drawn as a list of ints (`Core::ops`) that `mobile/lib/main.dart` draws. The
app calls the C functions of `capi.h` through `dart:ffi` (`mobile/lib/core.dart`), and does each
action by the name of its `A_*`/`wxID_*` constant (`ts_action()`, which lists the actions it
offers). So an action belongs in `Sheet::Action` (with the view through its virtual functions)
whenever it doesn't need wx's GUI, and both apps have it.

`-DTREESHEETS_CORE_ONLY=ON` builds just `libTreeSheetsCore`, with wx's base library alone and
position independent code. `mobile/linux/CMakeLists.txt` and `mobile/windows/CMakeLists.txt` add
the repository that way (on Windows as `TreeSheetsCore.dll`, with MSVC), `mobile/ios/build_core.sh`
builds it as `TreeSheetsCore.framework` for the SDK of the app (devices or simulator; wx's base library
needs a few settings for iOS, see `CMakeLists.txt`), and for `mobile/macos` as `libTreeSheetsCore.dylib`, and
`mobile/android/app/build.gradle.kts` builds it with the NDK (and the CMake of the Android SDK,
version 4.1.2) for each Android ABI, for Android 9 (API 28) and later, which have `getentropy()`.
`mobile/build_web.sh` builds it for the browser with Emscripten, as `TreeSheetsCore.js` and
`TreeSheetsCore.wasm`, which `mobile/lib/web/ffi.dart` calls in place of `dart:ffi`: a new kind of
callback or pointer in `core.dart` has to work there as well. The app has no `dart:io` in the browser
(`mobile/lib/web/io.dart`) and opens and saves files through `mobile/lib/web/files.dart`.
Then wx is always built from source, statically, without what the cells don't need (wxWebRequest,
wxSecretStore). Build and run the
app with Flutter (`flutter run -d linux` or `flutter build apk` in `mobile/`, a file to open as
argument on Linux). After changing `capi.h`, change `core.dart` to match.

CI builds the APK with the Flutter version pinned in `build.yml` (keep it in step with the one
`mobile/pubspec.lock` was made with) and releases it as `TreeSheets-X.Y.Z.apk`, with the version
code of the run number. It is signed with the key in the repository secrets `ANDROID_KEYSTORE`
(the `.jks` file in base64), `ANDROID_KEYSTORE_PASSWORD` (of the store and the key) and
`ANDROID_KEY_ALIAS`, or, without them, with the debug key of the runner, which differs from build
to build, so that an APK then doesn't install over the last one. The Flutter app on Windows and macOS is
built to check it, and the one on iOS is tested in the simulator (`flutter drive` with
`mobile/integration_test`, screenshots as artifact); neither is released on GitHub. The one for the
browser is released as `TreeSheets-X.Y.Z-web.zip`, which `mobile/package_web.sh` makes, with the
scripts of `mobile/web_package` that serve it on the user's computer (the Windows job tries
`start.bat`). When the files of a release change, change the table under "Installation" in
`README.md`.

A release also goes to the testers of the app stores (`publish-android`, `publish-ios`), once the
repository has the secrets for them: see "Publishing" in `mobile/README.md`. F-Droid builds the
APK itself and compares it with the released one, so keep that build reproducible (see there too).

### Core types

| File | Type | Role |
| ---- | ---- | ---- |
| `drawing.h` | `Point`, `Rect` | Geometry and colors of the cells, without wx's GUI types |
| `cell.h` | `Cell` | A node: `Text`, optional `Grid *grid`, colors, style, note, `parent` |
| `grid.h` | `Grid` | 2D array of `Cell`s, layout, rendering, most structural operations |
| `text.h` | `Text` | Cell text, editing, cursor handling, drawing (with `textruns.h` / `bidi.h` for RTL text), line wrapping (libunibreak) |
| `selection.h` | `Selection` | A rectangular selection in a grid, or a text cursor range in one cell |
| `sheet.h` | `Sheet`, `Shared` | A document apart from the GUI (cells, selection, tags, undo, reading and writing the file) and what the cells need of `sys` (the settings they are drawn with, images) |
| `encryption.h` | `Encryption` | Password protected files (Monocypher: Argon2id key, XChaCha20-Poly1305) |
| `document.h` | `Document` | One open file, a `Sheet` as shown and edited: saving, rendering entry points, and `Action(int)`, the dispatcher for every `A_*`/`wxID_*` command, which leaves those on the cells to `Sheet::Action` |
| `evaluator.h` | `Evaluator` | Cell operations/formulas (see `TS/examples/operation-reference.cts`) |
| `system.h` | `System` (`sys`) | Global state, beyond `Shared`: settings (`sys->cfg`, wxConfig), file loading, fonts, images |
| `commands.h` | `Command` | The table of the commands in the menus: names, keys, help texts, settings that are checked |
| `tsframe.h` | `TSFrame` | Main window: menus, toolbar, tabs, key and menu event routing |
| `tscanvas.h` | `TSCanvas` | Per-tab drawing surface (paint, mouse, keyboard) |
| `wxtools.h` | | wx helpers, `DrawText`, `TextLayoutCache` (direct Pango on wxGTK3), embedded file lookup |
| `tsapp.h` | `TSApp` | Startup and command-line parsing |
| `agent_server.h` | | Local token-authenticated socket for running Lobster scripts (`-a`) |
| `script_interface.h`, `treesheets_impl.h`, `lobster_impl.cpp` | | Lobster scripting API |

### Common change patterns

- **New command/menu item:** add an `A_*` value to the enum in `main.cpp`, add it to
  the table in `commands.h` with `Item(A_FOO, _("&Label"), "CTRL+N", _("Help text"))` (a toolbar button
  in `tsframe.h` if needed), and handle it in `Sheet::Action` in `sheet.h` if it only changes the cells and the
  selection (calling the view through the virtual functions there, such as `UpdateLayout()` and
  `Refresh()`), or else in `Document::Action` in `document.h`. Return a status string, or
  `nullptr`/empty on success, following the surrounding cases. To offer it in the Flutter app as well, list it in `ts_action()`
  (`capi.h`) and add it to the menu or the buttons of `mobile/lib/main.dart`. Users can change the
  keys, which are stored by the label. Linux quirks: `Ctrl+Shift+U` is taken by GTK's Unicode
  input, and `CTRLORALT` means Alt on Linux/Windows and Ctrl on macOS.
- **Modifying the document:** call `AddUndo` on the affected cell/grid **before** changing it,
  as the existing actions do. Then trigger relayout/refresh the same way nearby code does
  (`canvas->Refresh()`, `ResetChildren()`, ...).
- **New setting:** a field on `System`, read in `System`'s constructor with `cfg->Read("name", ...)`,
  written with `sys->cfg->Write(...)` where it changes, and usually a `Toggle` in the Options menu (`commands.h`).
- **New Lobster builtin:** add a pure virtual to `ScriptInterface` (`script_interface.h`),
  implement it in `treesheets_impl.h`, and register it in `lobster_impl.cpp` with the
  `BUILTIN(name, "args", "types", "returns", "doc")` macro (exposed as `ts.<name>`), with argument validation (`vm.BuiltinError(...)` on invalid input). Then
  regenerate `TS/docs/script_reference.html` with
  `cmake --build <builddir> --target update-script-reference` (this needs a display).
- **File format change:** bump `TS_VERSION` in `main.cpp`, write the new data in the relevant
  `Save()`/`Write()` (`cell.h`, `grid.h`, `text.h`, `sheet.h`), read it behind
  `if (sys->versionlastloaded >= N)` in the loaders so older files still open, and update
  `TS/docs/file_format_spec.txt`. Files from a newer version are rejected, so bump only when
  necessary.
- **Images, translations, the tutorial/operation reference `.cts` files and Lobster's standard
  modules** are compiled into the executable (`cmake/EmbedFiles.cmake` generates
  `embedded_{images,translations,examples,lobster}.h`); the `.cts` files are used when they are not
  on disk. `libTreeSheetsCore` has the tutorials of the Flutter app (`app-tutorial*.cts`, see
  `ts_tutorial()`), which explain its gestures and buttons. They share the text on formulas with
  `tutorial*.cts`, so change that in both, and all of them in every language. Adding a PNG/SVG under `TS/images` or a
  `ts.mo` under `TS/translations` needs a CMake re-configure, but no code for the file lookup.

## Building

CMake ≥ 3.25 and a C++20 compiler are required. wxWidgets 3.4.0, Lobster, wxPdfDocument, Monocypher
and libunibreak are pinned (URL + SHA256) in `CMakeLists.txt` and `cmake/*.cmake` and are fetched
with `FetchContent`. Keep the `URL` lines in exactly that shape, because the Flathub manifest
scrapes these files to keep its dependency versions in sync. A new dependency also needs its
archive in the Flathub manifest before the first release that uses it, or the Flathub update fails.

```sh
cmake -S . -B _build -DCMAKE_BUILD_TYPE=Release -DTREESHEETS_BUNDLE_WXWIDGETS=ON
cmake --build _build -j            # binary only (add --config Release with MSVC)
cmake --build _build --target package -j   # .deb / .dmg / Inno Setup installer + zip
```

Options: `ENABLE_LOBSTER` (ON), `ENABLE_WXPDFDOC` (ON), `ENABLE_IPO` (ON; turn it OFF for faster
iteration), `ENABLE_ASAN` (OFF), `ENABLE_CLANG_TIDY` (OFF), `TREESHEETS_BUNDLE_WXWIDGETS` (OFF; ON
builds wx statically from source even when a system wx exists), and on Linux/BSD
`TREESHEETS_RELOCATABLE_INSTALLATION`. To skip downloads in extra build dirs, point
`FETCHCONTENT_SOURCE_DIR_WXWIDGETS` / `_LOBSTER` / `_WXPDFDOC` at an existing `_deps/*-src`.
On Linux, the build links GTK3/Pango directly when `gtk+-3.0` is found (`TREESHEETS_USE_PANGO`).

**Windows cross-check from Linux:** Windows CI uses MSVC, and it catches problems that
Linux GCC/Clang does not, such as Windows macro clashes and missing transitive includes (e.g.
`<span>`). Before pushing, build with MinGW as well (on macOS, use Homebrew's `mingw-w64` with
`platform/osx/toolchain-mingw64.cmake`):

```sh
cmake -S . -B _build_win32 -DCMAKE_TOOLCHAIN_FILE=platform/linux/toolchain-mingw64.cmake \
      -DCMAKE_BUILD_TYPE=Release -DENABLE_IPO=OFF
cmake --build _build_win32 --target TreeSheets -j$(nproc)
```

The resulting `.exe` runs under Wine. CI's Windows arm64 build uses `-DENABLE_LOBSTER=OFF`, so
code must compile without Lobster (`#ifdef ENABLE_LOBSTER`).

`cmake --build <builddir> --target test-render` compares what the cells draw of the example documents
(the draw list of `Core`, with a font of fixed measures) with `tests/render/*.txt`, as Linux CI does.
After an intended change in layout or drawing, or in those documents, run `update-render-tests` and
check the diff. There are no other tests: verification means building on all relevant platforms and
exercising the running app.

## Running and testing

Command-line flags (`src/tsapp.h`): `-i` starts a separate instance (without it, the file is
passed to an already running TreeSheets), `-p` runs in portable mode (settings in
`TreeSheets.ini` in the working directory rather than the user config), `-a` opens the agent
socket, `-m` starts minimized. For scripted tests, use `-i -p` from a scratch directory, so you
don't touch the user's running instance, open tabs or settings.

- **Agent socket (`-a`):** run Lobster against the open document and read results back (see
  `TS/docs/AGENT_SOCKET.md`). Use the
  `treesheets-agent` skill, whose `SKILL.md` documents the newline-delimited JSON protocol. This is
  the preferred way to set up documents and check the model state (`ts.goto_selection()`,
  `ts.get_text()`, `ts.agent_result(...)`). Lobster's standard modules (`std`, `stdtype`, `vec`,
  `color`) are compiled into the executable, so a bare build directory runs scripts as is.
- **UI input (keys, mouse, dialogs):** never drive the user's live display. Use a separate
  X server/compositor (e.g. headless sway with Xwayland plus `xdotool`/`import -window`).
  Move the pointer in several small `xdotool mousemove` steps for drags.
- **Debug output:** TreeSheets writes stderr with `fputws`, which makes stderr wide-oriented, so
  plain `fprintf(stderr, ...)` output is silently lost. Use `fwprintf(stderr, L"...")`, or write
  to a file.
- **ASAN:** configure with `-DENABLE_ASAN=ON -DENABLE_IPO=OFF -DCMAKE_BUILD_TYPE=Debug`. Run with
  `LSAN_OPTIONS=suppressions=platform/linux/lsan.supp`, since the remaining reports are
  fontconfig/Pango process-lifetime caches.
- **Wine:** Arabic shaping/bidi and text metrics differ from real Windows, so don't judge RTL
  rendering there.

## Code style and contribution rules

From the maintainer (see "Contributing" in `README.md`):

- Match the existing code in format **and** spirit: dense, terse, few comments, no copy-paste,
  and no needless abstractions. The code puts each piece of functionality in one place, so keep it that way.
- Be economical with features. Every menu item or UI element has a cost. Performance matters.
- Keep changes small and focused, with no unrelated changes bundled in, and test on multiple platforms.
- Formatting: `.clang-format` (Google-based, 4-space indent, 100 columns, `Type *p`). Format only
  the lines you touch; don't reformat whole files.
- Naming: types in `PascalCase`, functions in `PascalCase`, fields/locals in lowercase without
  separators (`versionlastloaded`, `hovershade`), globals prefixed `g_`, actions `A_*`.
- Use `static_cast` over C casts and brace-initialize fields (`int x {0};`).
- All user-visible strings go through `_("...")` so they can be translated.

## Translations

gettext catalogs are in `TS/translations/<lang>/ts.po`, and the template is `TS/translations/ts.pot`.
After changing UI strings, run the targets `update-pot` → `update-po` → (translate) → `update-mo`
(see README "Translating"). The `update-pot` target extracts only from `commands.h`, `tsframe.h`, `document.h`,
`sheet.h`, `system.h`, `wxtools.h`, `image.h` and `treesheets_impl.h`. If you add `_()` strings
elsewhere, extend `pot_sources` in `cmake/Localization.cmake`. The compiled `.mo` files are embedded
into the binary, so rebuild after `update-mo`.

## Git, CI and releases

- Upstream is `aardappel/treesheets`, whose default and CI branch is `master`. Every push to
  `master` builds all platforms, but only a release marker tag publishes a release:
  `git push upstream <commit>:refs/tags/release-bugfix` (or `release-minor`, `release-major`).
  This pushes the tag without creating it locally, so the marker can be reused. To release new
  commits, push them with the marker in one push (`git push upstream master
  HEAD:refs/tags/release-bugfix`). The `master` run then skips its builds and only the run of the
  marker builds.
- The `version` job in `build.yml` bumps the newest `vX.Y.Z` tag (2.3.6 becomes 2.3.7, 2.4.0 or
  3.0.0), and all builds use that version. The release is made only when all Linux, Windows and
  macOS builds, the APK and the web app succeed. It is tagged `vX.Y.Z` on the marked commit
  (which must be on `master`) and becomes the latest release. Its notes list the commits since the
  last release of the same level: any `v*` for bugfix, `v*.*.0` for minor, `v*.0.0` for major.
  Then the marker is deleted. If the run fails, fix it and re-push the marker with `-f`.
- Builds that are not released use the last release version. Keep version arguments quoted in
  the Windows steps: PowerShell splits an unquoted `-DTREESHEETS_VERSION=2.0.0` at the first dot.
- The Linux job also makes an AppImage from the build of the `.deb`: it installs into an `AppDir`,
  links `docs`, `examples` and `scripts` next to the executable (TreeSheets looks there before the
  absolute install paths), and bundles the libraries with `linuxdeploy` and its GTK plugin. It
  embeds `gh-releases-zsync` update information, and its `.zsync` file is released next to it, so
  AppImageUpdate and AppImage managers find new releases. It is built on the oldest supported Ubuntu LTS (`ubuntu-22.04`, glibc 2.35, GCC 11), because the AppImage
  catalog (appimage.github.io) rejects AppImages that need a newer glibc. Move it on only when that
  release reaches its end of support. To test it without FUSE, run it with
  `APPIMAGE_EXTRACT_AND_RUN=1` and `-i -p`.
- A release also goes to the Microsoft Store (`publish-windows`), once the repository has the secrets
  `MSSTORE_TENANT_ID`, `MSSTORE_SELLER_ID`, `MSSTORE_CLIENT_ID` and `MSSTORE_CLIENT_SECRET` (of an
  Entra application with the role Manager in Partner Center). When the client secret expires, it has
  to be renewed there. `package-msix` packs the Windows ZIP files as an `.msixbundle` with
  `platform/win/msix/pack.ps1` in every build. The first submission is made by hand in Partner
  Center, with that artifact. The listing is changed there as well.
- The macOS app of a release is signed with a Developer ID and notarized by Apple, once the
  repository has the secrets `MACOS_CERTIFICATE` (the "Developer ID Application" certificate with
  its private key, a `.p12` file in base64), `MACOS_CERTIFICATE_PASSWORD`, `APPSTORE_KEY`,
  `APPSTORE_KEY_ID` and `APPSTORE_ISSUER_ID` (a team key of App Store Connect, see
  `mobile/README.md`). Otherwise, and in all other builds, it is signed ad hoc. After the first
  notarized release, remove "First start on macOS" from `README.md`. The hardened runtime that this
  needs kills the app when it runs a Lobster script, which is compiled to memory, without the
  entitlement in `platform/osx/TreeSheets.entitlements` (`allow-jit` is not enough).
- Releases before v2.0.0 are tagged with the CI run number. Refer to those as `refs/tags/<n>`,
  since numeric tags can collide with branch names. The Debian epoch is 3 so that 2.x packages
  upgrade them.
- Commit messages: imperative, sentence-case subject that describes the user-visible effect
  ("Keep the cell under the pointer in place when hover zooming"), with a body that explains the why.
  "Fixes #N" in the message closes the issue on push to `master`.
- CI caches the whole `_build` directory per OS/arch/compiler (for the iOS simulator, that of
  `libTreeSheetsCore`), keyed on `CMakeLists.txt` and `cmake/**`. Changing those files causes one
  cold build (~10+ min on Windows/macOS). Keep the compiler id in any cache key you touch. After the
  builds of a push, the `purge-caches` job deletes caches unused for two days and those of release
  marker tags, to stay under the 10 GB limit.
- Windows CI stays on MSVC. MinGW is only for local cross-checking.
- Don't commit build directories (`_build*/`, `build/`, `install_*`) or scratch files.

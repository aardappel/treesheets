Welcome to the TreeSheets productivity tool!
============================================

<p align="center">
 <img width="890" alt="TreeSheets on macOS showing a calendar, todo list, projects and research notes as nested grids" src=".github/screenshot-macos.png" />
</p>


[TreeSheets](https://strlen.com/treesheets/) is a "hierarchical spreadsheet" that is a great replacement for spreadsheets, mind mappers, outliners, PIMs, text editors and small databases.

Suitable for any kind of data organization, such as todo lists, calendars, project management, brainstorming, organizing ideas, planning, requirements gathering, presentation of information, etc.

It's like a spreadsheet, immediately familiar, but much more suitable for complex data because it's hierarchical.
It's like a mind mapper, but more organized and compact.
It's like an outliner, but in more than one dimension.
It's like a text editor, but with structure.

Community
---------
If you like, you are kindly invited to join the [Discord channel](https://discord.gg/HAfKkJz) and 
the [Google group](https://groups.google.com/group/treesheets) for discussion. The community maintains a wiki on this [GitHub page](https://github.com/aardappel/treesheets/wiki).

Installation
------------

Get the file for your system from the [latest release](https://github.com/aardappel/treesheets/releases/latest).
The names there also contain the version, shown as `…` here:

| Your system | File to download | How to install it |
| ----------- | ---------------- | ----------------- |
| **Windows** | `TreeSheets-…-winx64.exe` | Open it and follow the installer |
| **macOS** (any Mac) | `TreeSheets-…-macOS.dmg` | Open it and drag TreeSheets into Applications, then see [below](#first-start-on-macos) |
| **Linux** | `TreeSheets-…-x86_64.AppImage` | Nothing to install, see [below](#linux) |
| **Android** 9 or newer | `TreeSheets-….apk` | Open it on the phone or tablet, and allow the installation when asked |
| **Browser** | `TreeSheets-…-web.zip` | Unpack it and start it, see [below](#in-the-browser) |

If you aren't sure, these are the right ones for nearly all computers. The other files are for special cases:

- Windows on ARM (such as Snapdragon laptops): the files with `winarm64` rather than `winx64`.
- Windows without an installation, such as on a USB stick: the `.zip` rather than the `.exe`. Unpack it, and start
  `TreeSheets.exe`.
- Linux on ARM (such as a Raspberry Pi with a 64-bit system): the files with `aarch64` or `arm64`.
- You don't need the `.zsync` files (AppImage tools update with them) and the source code.

The Android and browser apps are new and do less than TreeSheets for Windows, macOS and Linux so far.

### First start on macOS

The app is not signed with an Apple Developer ID, so macOS blocks it when you first open it. You only need to allow it
once:

- On macOS 15 and later, try to open it, then go to System Settings > Privacy & Security and click "Open Anyway".
- On older versions, right-click the app, choose Open, and confirm.
- Or run `xattr -dr com.apple.quarantine /Applications/TreeSheets.app` in Terminal.

### Linux

Choose what suits you best:

- **AppImage**, for most distributions: make the file executable, in its properties in the file manager or with
  `chmod +x TreeSheets-*.AppImage`, and open it.
- **Debian, Ubuntu, Linux Mint** and others based on them: download `treesheets_…_amd64.deb` instead, and install it with
  `sudo apt install ./treesheets_*_amd64.deb`.
- **Flatpak**: install [TreeSheets from Flathub](https://flathub.org/apps/com.strlen.TreeSheets), which also updates it.

The AppImage and the Debian package need a distribution from 2022 or newer (they are built on Ubuntu 22.04).

### In the browser

Unpack the ZIP file and open the folder in it:

- On Windows, double-click `start.bat`. If Windows warns about it, choose "More info" and "Run anyway".
- On Linux and macOS, run `sh start.sh` in a terminal in that folder. This needs Python 3.

TreeSheets then opens in your browser, at `http://localhost:8123`. Keep the window of the script open while you use it.
Your documents stay on your computer.

To offer it to others, copy the folder `app` to any web server with HTTPS.

Source Code
-----------
This repository contains all the files needed to build TreeSheets for various platforms.

### License

TreeSheets has been licensed under the ZLIB license (see ZLIB_LICENSE.txt).

![Workflow status](https://github.com/aardappel/treesheets/actions/workflows/build.yml/badge.svg)

### Structure

`src` contains all source code. The code is dense, terse, and with few comments, typical for a codebase that was never
intended to be used by more than one person (me). On the positive side, you'll find the code very small and simple,
with all functionality easy to find and only in one place (no copy pasting or over-engineering). Enjoy.

`mobile` contains an app for phones and tablets, made with [Flutter](https://flutter.dev). It works on the same
cells as the desktop app (all of `src` up to `sheet.h`), which it uses as a library, so both open, show and edit the
same files the same way.

`TS` is the folder that contains all user-facing files, typically the build process results in an executable to be put
in the root of this folder, and distributing to users is then a matter of giving them this folder.

`.claude/skills/treesheets-agent` is a skill that lets Claude Code inspect and script the document open in a
running TreeSheets, see `TS/docs/AGENT_SOCKET.md`. Outside this repository, you can install it as a plugin:

```
/plugin marketplace add aardappel/treesheets
/plugin install treesheets@treesheets
```

Claude Code doesn't auto-update plugins from third-party marketplaces by default. To get new versions of the
skill automatically, enable it under `/plugin` → Marketplaces → treesheets → Enable auto-update.

Ideas for future features and known bugs are tracked in the [issues](https://github.com/aardappel/treesheets/issues).


Building
--------
TreeSheets comes in two forms, built from the same cells:

- **The desktop app** for Windows, macOS and Linux, made with [wxWidgets](https://www.wxwidgets.org). This is
  TreeSheets as you know it, with all its features.
- **The Flutter app** in `mobile`, for phones and tablets with Android or iOS. It is new, and does less so far: it
  opens, shows, edits and saves documents. It also runs on Linux, Windows and macOS, to try it out on a desktop, and in
  the browser.

### The desktop app (wxWidgets)

This project uses CMake to enable compilation on various platforms and CPack on top of it to package the produced binaries. The build, installation and packaging instructions are within `CMakeLists.txt`.
If you're comfortable with a C++ compiler and CMake, these steps will get you a working build of TreeSheets:

1. Clone this repository

```sh
git clone https://github.com/aardappel/treesheets
```

2. Change the working directory to the working tree

```sh
cd treesheets
```

3. Configure the build system

```sh
cmake -S . -B _build -DCMAKE_BUILD_TYPE=Release
```

   On Windows ARM this needs the Visual Studio C++ compiler.
   With a Visual Studio generator, open `_build/TreeSheets.sln` after configuring and select
   Debug or Release in the IDE. Accept project reloads when CMake regenerates the solution.

4. Build and package for binary distribution

```sh
cmake --build _build --target package -j
```

   | Platform | Result |
   | -------- | ------ |
   | Windows | A ZIP archive for portable usage and an installer |
   | macOS | A disk image for Drag and Drop installation |
   | Linux | A binary Debian package |

   Alternatively, to only build without packaging:

```sh
cmake --build _build -j
```

   On Windows, append `--config Release`.

5. Install (optional)

```sh
cmake --install _build
```

   - **macOS:** append `--prefix <directory>` to specify another installation root for the bundle.
   - **Linux:** usually requires root privileges, e.g. run this command with `sudo`.

If you do not have `wxWidgets` installed separately (e.g. as shared library on your distribution or operating system) or want to build it within the TreeSheets CMake project as a static library anyway, add `-DTREESHEETS_BUNDLE_WXWIDGETS=ON` to the build configuration. This builds wxWidgets from source with `wxBUILD_SHARED` and `wxBUILD_INSTALL` set to off, even if an installed wxWidgets is found, so that the wxWidgets libraries are statically linked into TreeSheets and no additional wxWidgets files get installed.

CMake downloads dependencies as needed and reuses them on subsequent builds. Leave
[`FETCHCONTENT_FULLY_DISCONNECTED`](https://cmake.org/cmake/help/latest/module/FetchContent.html#variable:FETCHCONTENT_FULLY_DISCONNECTED)
at its default `OFF`. Setting it to `ON` skips downloads and updates, so adding or changing a dependency
can break an existing build. If CMake reports that a dependency's source directory is missing while
this option is enabled, reset the saved setting (on Windows or any other platform):

```sh
cmake -S . -B _build -DFETCHCONTENT_FULLY_DISCONNECTED=OFF
```

This persists in `_build/CMakeCache.txt`; you do not need to repeat it for each build. Use `ON` only
when intentionally reusing already populated dependencies whose versions have not changed.

### The Flutter app (Android, iOS, the Linux, Windows and macOS desktop, and the browser)

You don't need to build the desktop app first: the build of the Flutter app also builds the cells, as a library
(CMake with `-DTREESHEETS_CORE_ONLY=ON`, and the base library of wxWidgets, without its GUI, from source). This makes
the first build take a few minutes, on Android once for each processor type.

1. Install the [Flutter SDK](https://docs.flutter.dev/get-started/install).

2. Install what Flutter needs for the platform. `flutter doctor` checks it.

   | App for | Build on | Needs |
   | ------- | -------- | ----- |
   | Android | Linux, macOS or Windows | A JDK (17 or newer) and the Android SDK, see [below](#android) |
   | iOS | macOS | Xcode with the iOS simulator, and CMake (`brew install cmake`) |
   | Linux | Linux | `clang`, `cmake`, `ninja`, `pkg-config` and the GTK 3 development files |
   | Windows | Windows | Visual Studio with the "Desktop development with C++" workload |
   | macOS | macOS | Xcode and CMake (`brew install cmake`) |
   | The browser | Linux or macOS | CMake and Emscripten, see [below](#the-browser) |

3. Change the working directory to the app

```sh
cd mobile
```

4. Build and start it, for development

```sh
flutter run                           # on the connected phone, or the emulator or simulator that runs
flutter run -d linux                  # or on the desktop: linux, windows or macos
./build_web.sh --core-only && flutter run -d chrome   # or in the browser
```

5. Or build it for use

   | App for | Command | Result in `mobile/build` |
   | ------- | ------- | ------ |
   | Android | `flutter build apk --release` | `app/outputs/flutter-apk/app-release.apk` |
   | iOS | `flutter run --release` | Installed on the connected iPhone, see [below](#ios) |
   | Linux | `flutter build linux --release` | The folder `linux/x64/release/bundle` |
   | Windows | `flutter build windows --release` | The folder `windows/x64/runner/Release` |
   | macOS | `flutter build macos --release` | `macos/Build/Products/Release/treesheets.app` |
   | The browser | `./build_web.sh` | The folder `web`, see [below](#the-browser) |

   On the desktop, the folder (or the `.app`) is the whole app. Its executable takes a `.cts` file to open, or else
   starts with a new document:

```sh
build/linux/x64/release/bundle/treesheets ../TS/examples/tutorial.cts
build/macos/Build/Products/Release/treesheets.app/Contents/MacOS/treesheets ../TS/examples/tutorial.cts
```

#### Android

The build uses the NDK and the CMake of the Android SDK. With its command line tools (or the SDK Manager of Android
Studio):

```sh
sdkmanager "platform-tools" "platforms;android-36" "ndk;28.2.13676358" "cmake;4.1.2"
flutter config --android-sdk <path of the Android SDK>
```

To run it on a phone, connect that over USB with USB debugging on. The APK holds the library for 64-bit and 32-bit ARM
phones and x86_64 emulators, and runs on Android 9 and newer. Built like this, it is signed with the debug key, so it
can be installed directly (`adb install`), but not published. Each release has a signed one as `TreeSheets-X.Y.Z.apk`.

The app opens and saves documents in its own folder. To put a document there from a computer (with a build for
development):

```sh
adb push mydoc.cts /data/local/tmp/
adb shell run-as com.strlen.treesheets cp /data/local/tmp/mydoc.cts app_flutter/
```

#### iOS

For the simulator, start that first (`open -a Simulator`). To run the app on an iPhone, open `ios/Runner.xcworkspace` in
Xcode once, and choose your team (an Apple ID will do) under Signing & Capabilities of the target Runner.

The app opens documents with the document picker of iOS, also from iCloud Drive or Dropbox, and saves them back there,
as it does with what other apps open in it. Save as chooses where a document goes, and the Files app shows the folder of
the app under On My iPhone > TreeSheets.

#### The browser

The cells are built as WebAssembly, with [Emscripten](https://emscripten.org/docs/getting_started/downloads.html).
Install it once, in a folder of your choice (CI uses this version):

```sh
git clone https://github.com/emscripten-core/emsdk
cd emsdk
./emsdk install 7.0.5
./emsdk activate 7.0.5
```

On Arch Linux, `pacman -S emscripten` does as well, with `. /etc/profile.d/emscripten.sh` in place of `emsdk_env.sh`
below. After changing from one to the other, delete `mobile/build/core-web`.

Then, in each new terminal, put it into the `PATH`, and build the app in `mobile`:

```sh
. <path of emsdk>/emsdk_env.sh
./build_web.sh
```

`build_web.sh` builds the cells and then runs `flutter build web`, which gets its arguments. With `--core-only`, it only
builds the cells, for `flutter run`: do this again after changing the C++ code.

The result in `build/web` is the whole app, but it needs a web server, also to try it out:

```sh
python3 -m http.server 8000 -d build/web     # then open http://localhost:8000
```

Each release has it as `TreeSheets-X.Y.Z-web.zip`, which `./package_web.sh X.Y.Z` makes of `build/web`, with scripts that
start such a server.

To publish it, copy the folder to any web server for static files. It has to use HTTPS, or else the browser gives no
access to the clipboard and keeps no unsaved changes. The app from the ZIP file
runs at any path of the server. If yours isn't at the root, build it for its path,
which begins and ends with a slash:

```sh
./build_web.sh --base-href=/treesheets/
```

Which browsers save files in place, and what is kept in them, is in [mobile/README.md](mobile/README.md#the-browser).

#### Testing

The test in `integration_test` opens a document and edits it, on any of the platforms (choose one with `-d`). On phones
and tablets, it also tries the gestures, and leaves a screenshot after each step in `build/screenshots`.

```sh
flutter drive --driver=test_driver/integration_test.dart --target=integration_test/app_test.dart \
  --dart-define=TS_FILE=$PWD/../TS/examples/tutorial.cts
```

In the browser, it opens the tutorial from the menu, and needs Chrome and a
[ChromeDriver](https://googlechromelabs.github.io/chrome-for-testing/) of the same version:

```sh
./build_web.sh --core-only
chromedriver --port=4444 &
flutter drive --driver=test_driver/integration_test.dart --target=integration_test/app_test.dart -d web-server \
  --browser-name=chrome --headless --browser-dimension=402x874@1 --debug
```

How to use the app, and how it gets into the app stores, is in `mobile/README.md`.

Translating
-----------
The user interface is translated with [gettext](https://www.gnu.org/software/gettext/). The translations live in
`TS/translations/<language>/ts.po`, and the template they are derived from is `TS/translations/ts.pot`. You need the
gettext tools (`xgettext`, `msgmerge`, `msgfmt`, and `msginit` for new languages), which are usually already present
on Linux and macOS, or see [here](https://mlocati.github.io/articles/gettext-iconv-windows.html) for Windows. After
configuring the build as described above (step 3), the workflow is driven by three CMake targets:

| Step | Command | What it does |
| ---- | ------- | ------------ |
| 1 | `cmake --build _build --target update-pot` | Extracts the translatable strings from the source code into `ts.pot` |
| 2 | `cmake --build _build --target update-po` | Merges the new strings from `ts.pot` into all `ts.po` files |
| 3 | Translate the new (empty or fuzzy) entries in your language's `ts.po`, e.g. with [Poedit](https://poedit.net/) or a text editor | |
| 4 | `cmake --build _build --target update-mo` | Compiles all `ts.po` files into the binary `ts.mo` files the program loads |

Step 1 is normally done by the developer after changing strings in the source code. To add a new language, run this
inside `TS/translations` (replace `lang` with a code like `it`, or `pt_BR`), then continue with step 3:

```sh
msginit --input ts.pot --locale=lang --output=lang/ts.po
```

More details can be found in `TS/translations/readme_translations.txt`.

Contributing
------------
I welcome contributions, especially in the form of neatly prepared pull requests. The main thing to keep in mind when
contributing is to keep as close as you can to both the format and the spirit of the existing code, even if it goes
against the grain of how you program normally. That means not only using the same formatting and naming conventions
(which should be easy), but the same non-redundant style of code (no under-engineering, e.g. copy pasting,
and no over engineering, e.g. needless abstractions).

Also be economic in terms of features: treesheets tries to accomplish a lot with few features, additional user
interface elements (even menu items) have a cost, and features that are only useful for very few people should
probably not be in the master branch. Needless to say, performance is important too. When in doubt, ask me :)

Try to keep your pull requests small (don't bundle unrelated changes) and make sure you've done extensive testing
before you submit, preferrably on multiple platforms.

If you add, remove or change a `uses:` line in `.github/workflows/build.yml`, update
`.github/workflows/actions.lock` as well, since every action the workflow uses must be listed there. Install the
GitHub CLI extension once with `gh extension install github/gh-actions-lock`, then run `gh actions-lock` at the root
of the repository and commit both files.

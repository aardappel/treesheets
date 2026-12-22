#!/bin/sh
# Builds the web app into build/web, with the cells of TreeSheets (see src/core.h) as WebAssembly,
# which `flutter run -d chrome` needs in web/ as well. This needs Emscripten (emcmake) in the PATH.
# Arguments go to `flutter build web`, such as --base-href=/treesheets/, or are --core-only to only
# build the cells.
set -e
cd "$(dirname "$0")"
emcmake cmake -S .. -B build/core-web -DCMAKE_BUILD_TYPE=Release -DTREESHEETS_CORE_ONLY=ON \
    -DENABLE_IPO=OFF
cmake --build build/core-web --target TreeSheetsCore --parallel
cp build/core-web/TreeSheetsCore.js build/core-web/TreeSheetsCore.wasm web/
[ "$1" = --core-only ] && exit
# The browser gets the cells that belong to the app, rather than others from its cache.
version=$(cat web/TreeSheetsCore.* | cksum | cut -d ' ' -f 1)
flutter build web --release --no-web-resources-cdn --dart-define=TS_CORE_VERSION="$version" "$@"

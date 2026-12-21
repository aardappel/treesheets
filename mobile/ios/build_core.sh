#!/bin/sh
# Builds the cells of TreeSheets (see src/core.h) as a library, on iOS TreeSheetsCore.framework, for
# the SDK and the architectures of the app that Xcode builds, for iOS or macOS, and puts it into the
# app, signed like it.
set -e
build="$PROJECT_DIR/../build/ios/core-$PLATFORM_NAME"
if [ "$PLATFORM_NAME" = macosx ]; then
    system="-DCMAKE_OSX_DEPLOYMENT_TARGET=$MACOSX_DEPLOYMENT_TARGET"
    library=Release/libTreeSheetsCore.dylib
else
    system="-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos
        -DCMAKE_OSX_DEPLOYMENT_TARGET=$IPHONEOS_DEPLOYMENT_TARGET"
    library=Release-$PLATFORM_NAME/TreeSheetsCore.framework
fi
# Without the settings of the build of the app, which would apply to that of the library too.
clean() {
    env -i HOME="$HOME" DEVELOPER_DIR="$DEVELOPER_DIR" \
        PATH="/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin" "$@"
}
mkdir -p "$build"
clean cmake -S "$PROJECT_DIR/../.." -B "$build" -G Xcode $system \
    -DTREESHEETS_CORE_ONLY=ON -DENABLE_IPO=OFF > "$build.log" || { cat "$build.log"; exit 1; }
clean cmake --build "$build" --target TreeSheetsCore --config Release -- -quiet \
    -sdk "$PLATFORM_NAME" ARCHS="$ARCHS" ONLY_ACTIVE_ARCH=NO CODE_SIGNING_ALLOWED=NO
folder="$TARGET_BUILD_DIR/$FRAMEWORKS_FOLDER_PATH"
copy="$folder/$(basename "$library")"
mkdir -p "$folder"
rm -rf "$copy"
cp -R "$build/$library" "$copy"
if [ -n "$EXPANDED_CODE_SIGN_IDENTITY" ] && [ "$CODE_SIGNING_ALLOWED" != NO ]; then
    codesign --force --sign "$EXPANDED_CODE_SIGN_IDENTITY" --timestamp=none "$copy"
fi

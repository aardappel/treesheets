#!/bin/sh
# Builds the cells of TreeSheets (see src/core.h) as TreeSheetsCore.framework for the SDK and the
# architectures of the app that Xcode builds, and puts it into the app, signed like it.
set -e
build="$PROJECT_DIR/../build/ios/core-$PLATFORM_NAME"
# Without the settings of the build of the app, which would apply to that of the framework too.
clean() {
    env -i HOME="$HOME" DEVELOPER_DIR="$DEVELOPER_DIR" \
        PATH="/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin" "$@"
}
clean cmake -S "$PROJECT_DIR/../.." -B "$build" -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_DEPLOYMENT_TARGET="$IPHONEOS_DEPLOYMENT_TARGET" \
    -DTREESHEETS_CORE_ONLY=ON -DENABLE_IPO=OFF > "$build.log" || { cat "$build.log"; exit 1; }
clean cmake --build "$build" --target TreeSheetsCore --config Release -- -quiet \
    -sdk "$PLATFORM_NAME" ARCHS="$ARCHS" ONLY_ACTIVE_ARCH=NO CODE_SIGNING_ALLOWED=NO
framework="$TARGET_BUILD_DIR/$FRAMEWORKS_FOLDER_PATH/TreeSheetsCore.framework"
mkdir -p "$TARGET_BUILD_DIR/$FRAMEWORKS_FOLDER_PATH"
rm -rf "$framework"
cp -R "$build/Release-$PLATFORM_NAME/TreeSheetsCore.framework" "$framework"
if [ -n "$EXPANDED_CODE_SIGN_IDENTITY" ] && [ "$CODE_SIGNING_ALLOWED" != NO ]; then
    codesign --force --sign "$EXPANDED_CODE_SIGN_IDENTITY" --timestamp=none "$framework"
fi

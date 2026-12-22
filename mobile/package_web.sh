#!/bin/sh
# Packs what build_web.sh has built into build/TreeSheets-<version>-web.zip, with scripts that start
# it on a computer (web_package/), for the version given.
set -e
cd "$(dirname "$0")"
name=TreeSheets-$1-web
rm -rf "build/$name" "build/$name.zip"
mkdir "build/$name"
cp web_package/* ../ZLIB_LICENSE.txt "build/$name"
cp -r build/web "build/$name/app"
cd "build/$name/app"
# At any path of a web server.
sed 's|<base href="/">|<base href="./">|' ../../web/index.html > index.html
grep -q '<base href="./">' index.html
# What this build of the app doesn't load: other renderers, and files for debugging.
find . -name '*.symbols' -o -name '*.js.map' | xargs rm
rm -r canvaskit/skwasm* canvaskit/wimp* canvaskit/webparagraph
cd ../..
zip -qr9 "$name.zip" "$name"

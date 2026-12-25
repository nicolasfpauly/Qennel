#!/bin/sh
set -eu
cd "$(dirname "$0")"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
app="$stage/Qennel.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" build
swiftc -target arm64-apple-macosx13.0 -module-cache-path "$PWD/build/cache" main.swift Firmware.swift -o "$app/Contents/MacOS/Qennel"
cp -X Info.plist "$app/Contents/"
cp -X profile.json pipeline.py headless.js Qennel.html Qennel.icns "$app/Contents/Resources/"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
"$app/Contents/MacOS/Qennel" --test --backup-test
ditto -c -k --norsrc --keepParent "$app" build/Qennel.zip

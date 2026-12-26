#!/bin/sh
set -eu
cd "$(dirname "$0")"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
app="$stage/Qennel.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" build
sh dsp.sh
python3 host/build.py
mkdir -p "$app/Contents/Helpers"
while read -r engine; do cp -X "build/synth/$engine" "$app/Contents/Helpers/"; done < build/engines.txt
cp -X build/engines.txt "$app/Contents/Resources/"
swiftc -import-objc-header Preview.h build/Preview.o Preview.swift -target arm64-apple-macosx13.0 -module-cache-path "$PWD/build/cache" main.swift Firmware.swift -o "$app/Contents/MacOS/Qennel"
cp -X Info.plist "$app/Contents/"
cp -X field-guide.css guide-ui.css op-1.svg profile.json presets.json pipeline.py headless.js Qennel.html Qennel.icns KNL.icns KNLBadge.png capture.knl "$app/Contents/Resources/"
cp -X dsp/LICENSE dsp/NOTICE "$app/Contents/Resources/"
cp -RX fonts "$app/Contents/Resources/"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
"$app/Contents/MacOS/Qennel" --test --backup-test
ditto -c -k --norsrc --keepParent "$app" build/Qennel.zip

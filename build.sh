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
swiftc -import-objc-header Preview.h build/Preview.o Preview.swift -target arm64-apple-macosx13.0 -module-cache-path "$PWD/build/cache" main.swift Reader.swift Firmware.swift Opus.swift Studio.swift Companion.swift SampleStudio.swift DigHost.swift SampleDrop.swift Oplug.swift DiskMedia.swift Projects.swift -lsqlite3 -o "$app/Contents/MacOS/Qennel"
cp -X Info.plist "$app/Contents/"
python3 bundle-guide.py "$app/Contents/Resources/knls.html"
cp -X Reader.css field-guide.css guide-ui.css media.js projects.js intelligence.js sample.js op-1.svg profile.json pipeline.py headless.js Qennel.html Qennel.icns KNL.icns OPMOD.icns KNLBadge.png capture.knl "$app/Contents/Resources/"
python3 -c 'import json,sys; json.dump(json.load(open("presets.json")) + json.load(open("shanti.json")),sys.stdout,separators=(",",":"))' > "$app/Contents/Resources/presets.json"
cp -X host/sdk/plugins/shanti/NOTICE "$app/Contents/Resources/Shanti-NOTICE"
cp -X host/sdk/plugins/shanti/LICENSE "$app/Contents/Resources/Shanti-LICENSE"
cp -X dsp/LICENSE dsp/NOTICE "$app/Contents/Resources/"
cp -RX fonts "$app/Contents/Resources/"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
"$app/Contents/MacOS/Qennel" --test --backup-test
ditto -c -k --norsrc --keepParent "$app" build/Qennel.zip

# The public ZIP always uses op1.fun. The optional local bundle has the AU shortcut instead.
if [ "${1:-}" = "--local" ] || [ -f .qennel-local ]; then
    sed -i '' 's/<a id=opFun href=/<a id=opFun hidden href=/;s/<button id=openDig hidden title=/<button id=openDig title=/' "$app/Contents/Resources/Qennel.html"
    codesign --force --sign - "$app"
    codesign --verify --deep --strict "$app"
    ditto -c -k --norsrc --keepParent "$app" build/Qennel-local.zip
fi

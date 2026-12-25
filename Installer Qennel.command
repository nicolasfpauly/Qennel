#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
if ! xcode-select -p >/dev/null 2>&1; then
  echo "Installe les outils Apple puis relance cet installateur."
  xcode-select --install
  exit 1
fi
echo "Compilation et tests de Qennel…"
sh build.sh
if pgrep -x Qennel >/dev/null; then
  echo "Quitte Qennel après toute opération en cours, puis relance cet installateur."
  exit 1
fi
target="$(/usr/bin/osascript -e 'POSIX path of (choose file of type {"com.apple.application-bundle"} with prompt "Sélectionne la copie de Qennel utilisée dans le Dock")')"
target="${target%/}"
[[ "$(basename "$target")" == "Qennel.app" && ! -L "$target" && -d "$target" ]] || exit 1
id="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$target/Contents/Info.plist")"
[[ "$id" == "design.nfp.Qennel" ]] || { echo "Identifiant inattendu. Installation annulée."; exit 1; }
stage="$(mktemp -d "$(dirname "$target")/.qennel.XXXXXXXX")"
ditto -x -k build/Qennel.zip "$stage"
codesign --verify --strict --deep "$stage/Qennel.app"
backup="${target%.app}-backup-$(date +%Y%m%d-%H%M%S).app"
[[ ! -e "$backup" ]] || exit 1
mv "$target" "$backup"
if ! mv "$stage/Qennel.app" "$target"; then
  mv "$backup" "$target"
  exit 1
fi
rmdir "$stage" 2>/dev/null || true
echo "Ancienne version conservée dans $backup"
open "$target"

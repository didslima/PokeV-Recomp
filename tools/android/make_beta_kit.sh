#!/bin/bash
# The zip handed to the Android beta testers: the release APK, the guide and the tracked tools/ and runtime/ sources
# that prepare_beta.sh needs (no game files: only what git tracks, plus the beta's own scripts).
# Usage: tools/android/make_beta_kit.sh <release.apk> <version> <out_dir>
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
APK=$(realpath "${1:?apk}") VER=${2:?version}
mkdir -p "${3:?out_dir}"
OUT=$(realpath "$3")
NAME=PokeV-Recomp-v$VER-android-kit
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
mkdir "$TMP/$NAME"
cd "$REPO"
{ git ls-files tools runtime LICENSE\*; echo tools/android/prepare_beta.sh; echo tools/android/make_beta_kit.sh; } |
    sort -u | tar -cf - -T - | tar -xf - -C "$TMP/$NAME"
cp docs/android/BETA.md "$TMP/$NAME/README.md"
cp docs/android/BETA.pt-BR.md "$TMP/$NAME/LEIAME.md"
cp "$APK" "$TMP/$NAME/PokeV-Recomp-v$VER-android-arm64.apk"
rm -f "$OUT/$NAME.zip"
(cd "$TMP" && zip -qr "$OUT/$NAME.zip" "$NAME")
ls -l "$OUT/$NAME.zip"

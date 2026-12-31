#!/bin/bash
# Android beta tester's setup, on a Linux PC (or Windows with WSL2, through the Windows adb.exe): builds lasgame.so (the game's recompiled code) from the tester's OWN game
# files, installs the APK and copies everything to the phone. lasgame.so is Nintendo code recompiled: never shared.
#
# Usage: tools/android/prepare_beta.sh <game_dir> [--apk <file.apk>] [--work <dir>] [--no-phone]
#   <game_dir>: holds exefs/ and romfs.bin (or romfs/), as PokeV-Recomp on the PC writes them.
#   --no-phone: only build lasgame.so.
# Needs podman, and adb unless --no-phone (ADB=<path> to choose it; in WSL: adb.exe, the only one that sees USB). Never touches the phone's saves or settings, never uninstalls the app.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/../.." && pwd)
PKG=com.pokevrecomp.android
FILES=/storage/emulated/0/Android/data/$PKG/files
# If memory runs out, the system kills the build first, not the tester's other programs.
export PODMAN_ARGS="--oom-score-adj=1000 ${PODMAN_ARGS:-}"
die() { echo "ERROR: $*" >&2; exit 1; }
step() { echo; echo "== $*"; }
# In WSL the USB cable is Windows': its adb.exe, which takes Windows paths and ends its lines in CR.
ADB=${ADB:-adb}
if [ "$ADB" = adb ] && grep -qi microsoft /proc/version; then ADB=adb.exe; fi
hostpath() { case $ADB in *.exe) wslpath -w "$1" ;; *) echo "$1" ;; esac; }
phone() { "$ADB" shell "$@" | tr -d '\r'; }
push() { "$ADB" push "$(hostpath "$1")" "$2"; }

GAME= APK= WORK= PHONE=1
while [ $# -gt 0 ]; do
    case $1 in
        --apk) APK=$2; shift 2 ;;
        --work) WORK=$2; shift 2 ;;
        --no-phone) PHONE=0; shift ;;
        -h|--help) sed -n '2,9p' "$0"; exit 0 ;;
        *) GAME=$1; shift ;;
    esac
done
# (a Windows drive seen from WSL is many times slower to compile on: the work stays in the Linux disk)
[ -n "$WORK" ] || case $HERE in /mnt/*) WORK=$HOME/pokev-beta-work ;; *) WORK=$HERE/beta-work ;; esac
[ -n "$GAME" ] || die "give the game folder (with exefs/ and romfs.bin). See --help."
[ -f "$GAME/exefs/main" ] && [ -f "$GAME/exefs/sdk" ] && [ -f "$GAME/exefs/subsdk0" ] ||
    die "$GAME/exefs has no main, sdk and subsdk0."
[ -f "$GAME/romfs.bin" ] || [ -d "$GAME/romfs" ] || die "$GAME has neither romfs.bin nor romfs/."
[ -n "$APK" ] || APK=$(ls "$HERE"/*.apk 2>/dev/null | head -n 1 || true)
[ -f "$APK" ] || die "APK not found (use --apk <file>)."
command -v podman >/dev/null || die "install podman."
command -v unzip >/dev/null || die "install unzip."
RAM=$(awk '/^MemTotal/ {print int($2 / 1048576)}' /proc/meminfo)
[ "$RAM" -ge 11 ] || echo "WARNING: only $RAM GB of RAM visible; the build may be killed (on WSL, see the guide)."

# The build ID of the NSO (offset 0x40): only 4.0.0, Violet or Scarlet.
ID=$(od -An -tx1 -j64 -N8 "$GAME/exefs/main" | tr -d ' \n')
grep -q "'$ID'" "$HERE/tools/sv_patches.py" || die "this is not Scarlet/Violet 4.0.0 (build $ID)."

SERIAL_ARGS=()
if [ "$PHONE" = 1 ]; then
    command -v "$ADB" >/dev/null || die "$ADB not found: install adb (on WSL, put adb.exe in the Windows PATH)."
    N=$("$ADB" devices | tr -d '\r' | awk 'NR>1 && $2=="device"' | wc -l)
    [ "$N" -ge 1 ] || die "no phone: turn on USB debugging and accept the prompt on its screen."
    [ "$N" = 1 ] || [ -n "${ANDROID_SERIAL:-}" ] || die "more than one device: set ANDROID_SERIAL."
    [ "$(phone getprop ro.product.cpu.abi)" = arm64-v8a ] || die "the device is not arm64."
    [ -z "$(phone pidof $PKG)" ] || die "PokeV-Recomp is open on the phone: close it and run again."
fi

mkdir -p "$WORK/apklib" "$WORK/gen" "$WORK/pypkgs"
WORK=$(realpath "$WORK")
GAME=$(realpath "$GAME")
APK=$(realpath "$APK")
# (the container gets a copy: mounting the tester's own folder would relabel its files on SELinux systems)
rm -rf "$WORK/exefs" && mkdir -p "$WORK/exefs"
cp -L "$GAME"/exefs/* "$WORK/exefs/"

step "Build images (first time only; downloads a few GB)"
podman image exists pokev-android-build ||
    podman build -t pokev-android-build -f "$HERE/tools/android/Containerfile" "$HERE/tools/android"
PY=docker.io/library/python:3.12-slim
[ -f "$WORK/pypkgs/.ok" ] || {
    podman run --rm $PODMAN_ARGS -v "$WORK/pypkgs:/pk:z" $PY pip install -q --target /pk capstone==5.0.9 unicorn==2.1.4 lz4==4.4.5
    touch "$WORK/pypkgs/.ok"
}

step "Generating the game's C code"
# (reused only while the game's programs and the generator are the same)
STAMP=$(cat "$GAME/exefs/main" "$GAME/exefs/sdk" "$GAME/exefs/subsdk0" "$HERE"/tools/*.py "$HERE/runtime/hle/hle_symbols.txt" |
        sha256sum | cut -c1-64)
if [ "$(cat "$WORK/gen/.stamp" 2>/dev/null)" != "$STAMP" ]; then
    rm -f "$WORK/gen/.stamp"
    podman run --rm $PODMAN_ARGS -v "$HERE:/src:z" -v "$WORK/exefs:/exefs:ro,z" -v "$WORK/gen:/gen:z" -v "$WORK/pypkgs:/pk:ro,z" \
        -e PYTHONPATH=/pk -e PYTHONUTF8=1 -e PYTHONDONTWRITEBYTECODE=1 -w /src/tools $PY bash -ec '
        python3 gen.py main /exefs/main 0x7000000000 /gen/main --simd asm > /gen/gen_main.log 2>&1
        python3 gen.py sdk /exefs/sdk 0x7008000000 /gen/sdk --simd asm --hle ../runtime/hle/hle_symbols.txt > /gen/gen_sdk.log 2>&1
        python3 gen.py subsdk0 /exefs/subsdk0 0x700a000000 /gen/subsdk0 --simd asm > /gen/gen_subsdk0.log 2>&1' ||
        die "the generator failed: see $WORK/gen/gen_*.log (if it says Killed, memory ran out: close other programs)."
    echo "$STAMP" > "$WORK/gen/.stamp"
fi

step "Compiling lasgame.so (slow; uses a lot of CPU and memory)"
unzip -o -q -j "$APK" lib/arm64-v8a/libmain.so -d "$WORK/apklib"
MAIN_LIB_DIR=$WORK/apklib ANDROID_BUILD_IMAGE=pokev-android-build "$HERE/tools/android/build_gamelib.sh" \
    "$WORK/gen" "$WORK/lib" > "$WORK/build.log" 2>&1 || die "the build failed: see $WORK/build.log"
ls -lh "$WORK/lib/lasgame.so"
[ "$PHONE" = 1 ] || { echo; echo "Done (nothing copied to the phone)."; exit 0; }

step "Installing the APK"
"$ADB" install -r "$(hostpath "$APK")" || die "not installed. If a version with another signature is there, uninstalling ERASES the save and the
app's files: copy $FILES/save to the PC first, uninstall it yourself and run again."
# The first start makes the app's folder, with the app as its owner.
if ! "$ADB" shell "[ -d $FILES ]"; then
    "$ADB" shell am start -n $PKG/com.pokevrecomp.PokeVActivity >/dev/null
    sleep 8
    "$ADB" shell am force-stop $PKG
fi

step "Copying the files to the phone (romfs is ~10 GB)"
"$ADB" shell "mkdir -p $FILES/extracted/exefs"
for f in "$GAME"/exefs/*; do push "$f" "$FILES/extracted/exefs/"; done
if [ -f "$GAME/romfs.bin" ]; then
    SIZE=$(stat -Lc %s "$GAME/romfs.bin")
    if [ "$(phone "stat -c %s $FILES/extracted/romfs.bin 2>/dev/null")" = "$SIZE" ]; then
        echo "romfs.bin is already on the phone (same size)."
    else
        push "$GAME/romfs.bin" "$FILES/extracted/romfs.bin"
    fi
else
    push "$GAME/romfs" "$FILES/extracted/"
fi
push "$WORK/lib/lasgame.so" "$FILES/extracted/lasgame.so"
push "$WORK/lib/lasgame.so.id" "$FILES/extracted/lasgame.so.id"
echo
echo "Done. Open PokeV-Recomp on the phone."

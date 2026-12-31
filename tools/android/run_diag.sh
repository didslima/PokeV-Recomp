#!/bin/bash
# Build and run the Phase A guest memory + Vulkan diagnostic on a connected Android arm64 device.
set -euo pipefail
cd "$(dirname "$0")/../.."
IMG=${ANDROID_BUILD_IMAGE:-pokev-android-build}
OUT=build/android-diag/diag_guest_mem_arm64
mkdir -p build/android-diag

podman run --rm -v "$PWD:/src:z" -w /src "$IMG" bash -c '
  CC="$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android30-clang"
  "$CC" -O2 -Wall -Wl,-z,max-page-size=16384 tools/android/diag_guest_mem.c -ldl -o '"$OUT"'
'

SERIAL=${1:-}
ADB=(adb)
if [ -n "$SERIAL" ]; then ADB+=(-s "$SERIAL"); fi
"${ADB[@]}" push "$OUT" /data/local/tmp/diag_guest_mem
"${ADB[@]}" shell chmod +x /data/local/tmp/diag_guest_mem
"${ADB[@]}" shell /data/local/tmp/diag_guest_mem

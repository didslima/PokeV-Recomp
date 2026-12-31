#!/bin/bash
# Cross-compile user-generated PokeV-Recomp C code into an Android arm64-v8a lasgame.so.
# Uses the pinned NDK inside pokev-android-build (no proprietary game files are stored in git).
#
# Usage:
#   tools/android/build_gamelib.sh <generated_dir> <out_dir> [gamelib_id_prefix]
#
# Example:
#   tools/android/build_gamelib.sh /path/to/generated /tmp/pokev-android-gamelib android-dev
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
GEN_DIR=${1:?usage: build_gamelib.sh <generated_dir> <out_dir> [gamelib_id_prefix]}
OUT_DIR=${2:?usage: build_gamelib.sh <generated_dir> <out_dir> [gamelib_id_prefix]}
ID_PREFIX=${3:-android-dev}
IMG=${ANDROID_BUILD_IMAGE:-pokev-android-build:latest}
JOBS=${JOBS:-$(nproc)}
OPT=${GENOPT:--O1 -DGUEST_VOLATILE}
ARCH=${GENARCH:-}
HOT_GIANTS_O1=${HOT_GIANTS_O1:-1}
FNPROF=${FNPROF:-0}
# PGO=gen: instrumented library that writes its profile to $PGO_PATH every 20 s (the app is killed, not exited).
# PGO=<file.profdata>: optimize with that profile (llvm-profdata merge of the .profraw).
PGO=${PGO:-}
PGO_PATH=${PGO_PATH:-/storage/emulated/0/Android/data/com.pokevrecomp.android/files/pgo.profraw}
if [ "$FNPROF" = "0" ]; then
    OPT="$OPT -DLARECOMP_NO_FNPROF"
fi

GEN_DIR=$(realpath "$GEN_DIR")
mkdir -p "$OUT_DIR"
OUT_DIR=$(realpath "$OUT_DIR")

BUILD_ID=$(cut -c1-16 "$GEN_DIR/main/main_build_id.txt" | tr -d '\r\n ')
FULL_ID="${ID_PREFIX}-${BUILD_ID}"
echo "[build_gamelib] gen=$GEN_DIR out=$OUT_DIR id=$FULL_ID jobs=$JOBS opt='$OPT' arch='$ARCH'"

PGO_MOUNT=()
if [ -n "$PGO" ] && [ "$PGO" != "gen" ]; then
    PGO_MOUNT=(-v "$(realpath "$PGO"):/pgo.profdata:ro,z")
    PGO=use
fi

# MAIN_LIB_DIR: a folder with the libmain.so to link against (a released APK's, for who never built the app).
LIB_MOUNT=()
if [ -n "${MAIN_LIB_DIR:-}" ]; then
    LIB_MOUNT=(-v "$(realpath "$MAIN_LIB_DIR"):/mainlib:ro,z")
fi

podman run --rm ${PODMAN_ARGS:-} "${PGO_MOUNT[@]}" "${LIB_MOUNT[@]}" \
    -e PGO="$PGO" \
    -e PGO_PATH="$PGO_PATH" \
    -v "$REPO:/src:z" \
    -v "$GEN_DIR:/gen:ro,z" \
    -v "$OUT_DIR:/out:z" \
    -e JOBS="$JOBS" \
    -e OPT="$OPT" \
    -e ARCH="$ARCH" \
    -e HOT_GIANTS_O1="$HOT_GIANTS_O1" \
    -e FULL_ID="$FULL_ID" \
    -w /out \
    "$IMG" bash -euo pipefail -c '
    CC="$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android30-clang"
    OBJ="/out/obj"
    mkdir -p "$OBJ/main" "$OBJ/sdk" "$OBJ/subsdk0"
    CFLAGS="$OPT $ARCH -g0 -fno-strict-aliasing -fno-plt -Wno-return-type -Wno-unused-label -fvisibility=hidden -fPIC -I/src/runtime"
    [ "$PGO" = "gen" ] && CFLAGS="$CFLAGS -fprofile-generate"
    [ "$PGO" = "use" ] && CFLAGS="$CFLAGS -fprofile-use=/pgo.profdata -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin"
    MAIN_LIB=$(find /mainlib /src/android/app/build/intermediates/cxx -name libmain.so 2>/dev/null | head -n 1 || true)
    if [ -z "$MAIN_LIB" ]; then
        MAIN_LIB=$(find /src/android/app/.cxx -name libmain.so 2>/dev/null | head -n 1 || true)
    fi

    LIST="/out/sources.txt"
    : > "$LIST"
    for m in main sdk subsdk0 subsdk1; do
        [ -d "/gen/$m" ] || continue
        mkdir -p "$OBJ/$m"
        for f in /gen/$m/*.c; do
            [ -f "$f" ] || continue
            b=$(basename "$f" .c)
            echo "$f $OBJ/$m/$b.o" >> "$LIST"
        done
    done
    TOTAL=$(wc -l < "$LIST")
    echo "[build_gamelib] compiling $TOTAL generated C files with $JOBS workers..."

    # Compile in parallel, skipping up-to-date objects for fast incremental resume.
    # Mirror runtime/gamebuild.c cold_giant(): single functions with >1000 labels
    # (outside the known hot list) compile at -O0 to avoid LLVM quadratic cliffs.
    export CC CFLAGS HOT_GIANTS_O1
    cat "$LIST" | xargs -P "$JOBS" -n 2 sh -c '\''
        src="$1"; obj="$2"
        [ -f "$obj" ] && [ "$obj" -nt "$src" ] && exit 0
        flags="$CFLAGS"
        defs=$(grep -c "^void f_.*(Cpu \*c) {" "$src" || true)
        if [ "$defs" = "1" ]; then
            labels=$(grep -c "^L_" "$src" || true)
            if [ "${labels:-0}" -gt 1000 ]; then
                fn=$(grep -m1 "^void f_.*(Cpu \*c) {" "$src" | sed "s/^void \\(f_[^(]*\\)(.*/\\1/")
                keep_o1=0
                if [ "$HOT_GIANTS_O1" = "1" ]; then
                    case " $fn " in
                        *" f_7000b71428 "*|*" f_7000bad638 "*|*" f_7000b68be8 "*|*" f_7000b99860 "*|*" f_700314f92c "*|*" f_700072f248 "*|*" f_7002e265b0 "*|*" f_7000732990 "*|*" f_7000767290 "*|*" f_7000c48760 "*|*" f_7000765000 "*|*" f_7000bc1ee0 "*|*" f_7002d87f88 "*|*" f_700104e2cc "*|*" f_7002dbd354 "*|*" f_7002d85258 "*|*" f_7002edebec "*|*" f_7002d7d948 "*|*" f_7000fccb5c "*|*" f_7000c0cb38 "*|*" f_7002d7af68 "*|*" f_7000d6e3a0 "*|*" f_7002df019c "*) keep_o1=1 ;;
                    esac
                fi
                if [ "$keep_o1" = "0" ]; then
                    echo "[build_gamelib] giant $src ($fn, $labels labels) -> -O0"
                    flags=$(echo "$flags" | sed "s/-O[0-9s]/-O0/g")
                fi
            fi
        fi
        $CC $flags -c "$src" -o "$obj.tmp" && mv -f "$obj.tmp" "$obj"
    '\'' _

    echo "[build_gamelib] compiling gamelib_entry.c..."
    $CC $CFLAGS -DGAMELIB_ID="\"$FULL_ID\"" -c /src/tools/gamelib_entry.c -o "$OBJ/gamelib_entry.o"

    RSP="/out/link.rsp"
    awk "{print \$2}" "$LIST" > "$RSP"
    echo "$OBJ/gamelib_entry.o" >> "$RSP"

    PGO_LINK=""
    if [ "$PGO" = "gen" ]; then
        cat > /out/pgo_dump.c <<PGOEOF
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
int __llvm_profile_write_file(void);
void __llvm_profile_set_filename(const char *);
static void *dump(void *u) {
    for (;;) {
        sleep(20);
        unlink("$PGO_PATH.tmp");
        __llvm_profile_set_filename("$PGO_PATH.tmp");
        if (!__llvm_profile_write_file()) rename("$PGO_PATH.tmp", "$PGO_PATH");
    }
    return u;
}
__attribute__((constructor)) static void pgo_start(void) {
    pthread_t t;
    pthread_create(&t, 0, dump, 0);
}
PGOEOF
        $CC -O1 -fPIC -c /out/pgo_dump.c -o "$OBJ/pgo_dump.o"
        echo "$OBJ/pgo_dump.o" >> "$RSP"
        PGO_LINK="-fprofile-generate"
    fi

    echo "[build_gamelib] linking lasgame.so (16 KB aligned)..."
    LINK_EXTRA=""
    if [ -n "$MAIN_LIB" ]; then
        echo "[build_gamelib] linking against DT_NEEDED libmain.so ($MAIN_LIB)"
        LINK_EXTRA="-L$(dirname "$MAIN_LIB") -lmain"
    else
        LINK_EXTRA="-Wl,--allow-shlib-undefined"
    fi
    "$CC" -shared $PGO_LINK -Wl,-z,max-page-size=16384 -Wl,--build-id=none -Wl,-Bsymbolic-functions \
        -o /out/lasgame.so.tmp @"$RSP" $LINK_EXTRA -lm
    mv -f /out/lasgame.so.tmp /out/lasgame.so
    echo "$FULL_ID" > /out/lasgame.so.id
    ls -lh /out/lasgame.so /out/lasgame.so.id
'

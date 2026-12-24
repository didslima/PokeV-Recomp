#!/bin/bash
# PokeV-Recomp release for macOS, Apple Silicon (the counterpart of tools/za/dist-linux.sh):
# build/dist/PokeV-Recomp-macos-arm64.dmg. No game code or game files: the start screen reads the player's own (zaimport)
# and recompiles the game on their Mac (lasgen = tools/gen.py frozen by PyInstaller, zig = the compiler).
# Ad-hoc signed, not notarized (that needs a paid Apple developer account): macOS asks before the first start.
# No HD texture pack maker, as on Linux (docs/HD-TEXTURES.md).
#
# Needs: Xcode command line tools, cmake, ninja, the .NET 10 SDK. Downloads once, pinned and hash-checked where the
# tools allow: the libraries (tools/build_deps_macos.sh), zig, sse2neon, the helpers' Python packages, LibHac (NuGet).
set -euo pipefail
cd "$(dirname "$0")/../.."
[ "$(uname -s)-$(uname -m)" = Darwin-arm64 ] || { echo "dist-macos: needs an Apple Silicon Mac"; exit 1; }
for t in cmake ninja dotnet; do
    command -v $t >/dev/null || { echo "dist-macos: $t missing (brew install cmake ninja dotnet)"; exit 1; }
done
MIN=15.0  # (the Makefile's APP_MIN)
OUT=build/dist/PokeV-Recomp-macos-arm64.dmg
JOBS=$(sysctl -n hw.ncpu)

# 1. SDL3, FFmpeg, Opus and the relocatable Python the helpers are frozen with (it runs on older macOS than this one)
KEYSTONE=0 MACOS_MIN=$MIN tools/build_deps_macos.sh
PY=$PWD/build/deps/python/bin/python3.12
if grep -q 'GPL version 3\|--enable-gpl' build/deps/lib/pkgconfig/libavcodec.pc; then
    echo "dist-macos: FFmpeg is not LGPL"; exit 1
fi
# 2. the compiler the start screen builds the game code with
[ -x build/zig/zig ] || tools/fetch_zig.sh
# 3. the generator helper (its own venv: only what gen.py needs; `make gen-helper`'s has the randomizer's too)
GV=build/macos/gen-venv
if [ ! -f "$GV/.ok" ]; then
    rm -rf "$GV" && "$PY" -m venv "$GV"
    "$GV/bin/python" -m pip install -q capstone==5.0.9 unicorn==2.1.4 lz4==4.4.5 pyinstaller==6.22.3
    touch "$GV/.ok"
fi
"$GV/bin/python" -m PyInstaller --noconfirm --clean --log-level WARN --distpath build/helper \
    --workpath build/macos/pyinstaller tools/lasgen.spec
# 4. the button icons + opt-in battle layout preparer (zaprompts + ooz, whose SSE2 calls sse2neon turns into NEON)
SSE=build/deps/include/sse2neon.h
[ -f "$SSE" ] || { curl -fsSL -o "$SSE.part" https://raw.githubusercontent.com/DLTcollab/sse2neon/v1.8.0/sse2neon.h && mv "$SSE.part" "$SSE"; }
echo "07723c9f9457dd4316f1fde3dd4eb6f31dd67d9955f6c21f4e609ac1698be48a  $SSE" | shasum -a 256 -c --quiet
mkdir -p build/ooz
O=third_party/ooz
clang++ -O2 -shared -fPIC -mmacosx-version-min=$MIN -Itools/za/ooz_posix -Ibuild/deps/include \
    -include tools/za/ooz_posix/ooz_posix.h -include sys/stat.h -Dmain=ooz_main \
    $O/kraken.cpp $O/bitknit.cpp $O/lzna.cpp $O/ooz_lib.cpp -o build/ooz/libooz.so  # (.so: tools/zaprompts.spec's name)
PV=build/macos/prompts-venv
if [ ! -f "$PV/.ok" ]; then
    rm -rf "$PV" && "$PY" -m venv "$PV"
    "$PV/bin/python" -m pip install -q pillow==13.0.0 numpy==2.5.4 fonttools==4.67.0 cffsubr==0.4.0 \
        texture2ddecoder==1.0.6 pyinstaller==6.22.3
    touch "$PV/.ok"
fi
"$PV/bin/python" -m PyInstaller --noconfirm --clean --log-level WARN --distpath build/helper \
    --workpath build/macos/pyinstaller-prompts tools/zaprompts.spec
# 5. the game file importer (self-contained single file: no .NET on the player's machine)
dotnet publish tools/zaimport -c Release -r osx-arm64 --self-contained true -p:PublishSingleFile=true \
    -p:EnableCompressionInSingleFile=true -p:DebugType=none -o build/zaimport
# 6. the app (start screen + runtime), the bundle (tools/bundle_macos.sh) and the disk image
# (HAVE_OPENSSL=0: Homebrew's is built for the build machine's macOS and can't ship; ssl.c does without)
make -j"$JOBS" HAVE_OPENSSL=0 B=build/mac15 MACOS_MIN=$MIN DEPS="$PWD/build/deps" build/mac15/PokeV-Recomp
MACOS_MIN=$MIN tools/bundle_macos.sh build/mac15/PokeV-Recomp
R="build/PokeV Recomp.app/Contents/Resources"
# (the packaged copies, after the bundle's signing: a helper it broke stops the release here)
"$R/zaprompts/zaprompts" --xbox-attack-layout-version
"$R/lasgen/lasgen" --help >/dev/null
"$R/zig/zig" version
tools/make_dmg.sh
VERSION=$(sed -n 's/^#define LARECOMP_VERSION "\(.*\)"/\1/p' runtime/ui/launcher.mm)
mv -f "build/dist/PokeV Recomp-$VERSION-macOS.dmg" "$OUT"
ls -la "$OUT"

#!/bin/bash
# android/deps/build_deps.sh: pinned arm64-v8a dependencies for PokeV-Recomp on Android,
# built into android/deps/out (versions match tools/linux/build_deps.sh where shared):
#   - Vulkan-Headers (vulkan-sdk-1.4.350.1) & VMA (v3.3.0)
#   - volk (vulkan-sdk-1.4.350.1; Android's libvulkan.so exports Vulkan 1.1 only before API 33)
#   - SDL3 (release-3.4.22, shared + Java side org.libsdl.app, 8BitDo patch + keyboard D-pad fix)
#   - shaderc (v2026.3, shared with glslang + SPIRV-Tools static inside)
#   - FFmpeg (9.0.2, LGPL-only, shared with unversioned .so names for Android linker)
#   - opus (v1.5.2, static libopus.a for runtime/services/hwopus.c)
#   - libadrenotools + liblinkernsbypass (BSD-2, sources unpacked for optional Turnip driver loading)
#
# All ELF binaries use -Wl,-z,max-page-size=16384 for Android 15+ 16 KB page-size compatibility.
# Adapted from peiikai/LASRecomp (MIT).
set -euo pipefail
cd "$(dirname "$0")"
D=$PWD
REPO=$(cd "$D/../.." && pwd)
S=$D/src
P=$D/out
W=$D/work
mkdir -p "$S" "$P/include" "$P/lib" "$W"

case "$(uname -s)" in
    Darwin) SDK_DEFAULT=$HOME/Library/Android/sdk; EXE=; HOST=darwin-x86_64 ;;
    MINGW*|MSYS*|CYGWIN*) SDK_DEFAULT=${LOCALAPPDATA:-$HOME}/Android/Sdk; EXE=.exe; HOST=windows-x86_64 ;;
    *) SDK_DEFAULT=${ANDROID_HOME:-/opt/android-sdk}; EXE=; HOST=linux-x86_64 ;;
esac
SDK=${ANDROID_HOME:-$SDK_DEFAULT}
SDK=${SDK//\\//}
NDK_VER=${ANDROID_NDK_VERSION:-29.0.14206865}
NDK=${ANDROID_NDK:-$SDK/ndk/$NDK_VER}
CMAKE_VER=${ANDROID_CMAKE_VERSION:-3.30.4}
CMAKE_DIR=$SDK/cmake/$CMAKE_VER/bin
API=${ANDROID_API:-30}
JOBS=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 8)
CMAKE=$CMAKE_DIR/cmake$EXE
NINJA=$CMAKE_DIR/ninja$EXE
if [ ! -x "$CMAKE" ]; then CMAKE=$(command -v cmake); fi
if [ ! -x "$NINJA" ]; then NINJA=$(command -v ninja); fi
ANDROID_CMAKE=(
    -G Ninja
    -DCMAKE_MAKE_PROGRAM="$NINJA"
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake"
    -DANDROID_ABI=arm64-v8a
    -DANDROID_PLATFORM=android-$API
    -DANDROID_STL=c++_static
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,max-page-size=16384"
)

sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
fetch() {  # url sha256 file
    [ -f "$S/$3" ] || { curl -fsSL -o "$S/$3.part" "$1" && mv "$S/$3.part" "$S/$3"; }
    [ "$(sha256 "$S/$3")" = "$2" ] || { echo "checksum mismatch: $3" >&2; exit 1; }
}
unpack() { rm -rf "$W/$2" && mkdir -p "$W/$2" && tar -xf "$S/$1" -C "$W/$2" --strip-components 1; }

fetch https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.4.350.1.tar.gz \
      6d1bb65e49520344cc0a48af3dc02e993781efff14c7ebdcb8ae9fa23ddf7e83 Vulkan-Headers-1.4.350.1.tar.gz
fetch https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v3.3.0.tar.gz \
      c4f6bbe6b5a45c2eb610ca9d231158e313086d5b1a40c9922cb42b597419b14e VulkanMemoryAllocator-3.3.0.tar.gz
fetch https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.4.350.1.tar.gz \
      078a9411298e4e0f60f5f5398c890783427c25a414619294ca8e69587bbd5eae volk-1.4.350.1.tar.gz
fetch https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz \
      60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427 SDL3-3.4.22.tar.gz
fetch https://github.com/google/shaderc/archive/refs/tags/v2026.3.tar.gz \
      ee493ccf1b3038b4ef2fe024664c5eb2dc4bcc1f6b05b33e3909de0e19c81024 shaderc-2026.3.tar.gz
fetch https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz \
      8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e ffmpeg-9.0.2.tar.xz
fetch https://github.com/xiph/opus/releases/download/v1.5.2/opus-1.5.2.tar.gz \
      65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1 opus-1.5.2.tar.gz
fetch https://github.com/bylaws/libadrenotools/archive/8fae8ce254dfc1344527e05301e43f37dea2df80.tar.gz \
      ceffce971676d4cfdf348a082df06fc92a1dca6d95bea892a480d63f200961cb libadrenotools-8fae8ce.tar.gz
fetch https://github.com/bylaws/liblinkernsbypass/archive/aa3975893d83ef1bc84c321ec60c65fbf1287887.tar.gz \
      da1128c8aa771c4d24766b53a47822d0717baa5c536ca8491220402942b80638 liblinkernsbypass-aa39758.tar.gz

if [ ! -f "$P/include/vulkan/vulkan_core.h" ]; then
    unpack Vulkan-Headers-1.4.350.1.tar.gz vkh
    cp -r "$W/vkh/include/vulkan" "$W/vkh/include/vk_video" "$P/include/"
fi
if [ ! -f "$P/include/vma/vk_mem_alloc.h" ]; then
    unpack VulkanMemoryAllocator-3.3.0.tar.gz vma
    mkdir -p "$P/include/vma" && cp "$W/vma/include/vk_mem_alloc.h" "$P/include/vma/"
fi
if [ ! -f "$P/volk/volk.c" ]; then
    unpack volk-1.4.350.1.tar.gz volk
    mkdir -p "$P/volk" && cp "$W/volk/volk.h" "$W/volk/volk.c" "$W/volk/LICENSE.md" "$P/volk/"
fi

# libadrenotools (BSD-2): sources unpacked; built by app CMakeLists.txt
if [ ! -f "$P/adrenotools/CMakeLists.txt" ]; then
    rm -rf "$P/adrenotools" && mkdir -p "$P/adrenotools"
    tar -xf "$S/libadrenotools-8fae8ce.tar.gz" -C "$P/adrenotools" --strip-components 1
    mkdir -p "$P/adrenotools/lib/linkernsbypass"
    tar -xf "$S/liblinkernsbypass-aa39758.tar.gz" -C "$P/adrenotools/lib/linkernsbypass" --strip-components 1
fi

# SDL3 (shared + org.libsdl.app Java sources)
if [ ! -f "$P/lib/libSDL3.so" ] || [ ! -f "$P/.sdl-3.4.22" ]; then
    unpack SDL3-3.4.22.tar.gz sdl
    if [ -f "$REPO/tools/sdl3-8bitdo-2c.patch" ]; then
        (cd "$W/sdl" && GIT_CEILING_DIRECTORIES=$W git apply "$REPO/tools/sdl3-8bitdo-2c.patch")
    fi
    "$CMAKE" -S "$W/sdl" -B "$W/sdl/build" "${ANDROID_CMAKE[@]}" \
        -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_INSTALL_LIBDIR=lib \
        -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
    "$CMAKE" --build "$W/sdl/build" -j"$JOBS"
    "$CMAKE" --install "$W/sdl/build"
    rm -rf "$P/java" && mkdir -p "$P/java/org/libsdl"
    cp -r "$W/sdl/android-project/app/src/main/java/org/libsdl/app" "$P/java/org/libsdl/"
    # Keep alphabetic keyboards classified as keyboards even when reporting SOURCE_DPAD
    SCM="$P/java/org/libsdl/app/SDLControllerManager.java"
    python3 - "$SCM" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
marker = "PokeV-Recomp: alphabetic keyboard"
if marker not in s:
    a = "        int sources = device.getSources();\n"
    if s.count(a) == 1:
        s = s.replace(a, a + """        // PokeV-Recomp: alphabetic keyboard with arrow keys reports D-pad source; keep as keyboard
        if (device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC &&
            (sources & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD &&
            (sources & InputDevice.SOURCE_CLASS_JOYSTICK) == 0) {
            return false;
        }
""")
        open(p, "w").write(s)
PY
    touch "$P/.sdl-3.4.22"
fi

# opus (static libopus.a for runtime/services/hwopus.c)
if [ ! -f "$P/lib/libopus.a" ]; then
    unpack opus-1.5.2.tar.gz opus
    "$CMAKE" -S "$W/opus" -B "$W/opus/build" "${ANDROID_CMAKE[@]}" \
        -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_INSTALL_LIBDIR=lib \
        -DBUILD_SHARED_LIBS=OFF -DOPUS_BUILD_TESTING=OFF -DOPUS_BUILD_PROGRAMS=OFF \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
    "$CMAKE" --build "$W/opus/build" -j"$JOBS"
    "$CMAKE" --install "$W/opus/build"
fi

# shaderc (shared library with glslang + SPIRV-Tools static inside)
if [ ! -f "$P/lib/libshaderc_shared.so" ]; then
    if [ ! -f "$W/shaderc/third_party/glslang/CMakeLists.txt" ]; then
        unpack shaderc-2026.3.tar.gz shaderc
        (cd "$W/shaderc" && python3 - <<'PY'
import ast, os, subprocess, tarfile, urllib.request, io
deps = open("DEPS").read()
vars_ = {}
for line in deps.splitlines():
    s = line.strip()
    if s.startswith("'glslang_revision':") or s.startswith("'spirv_headers_revision':") or s.startswith("'spirv_tools_revision':"):
        k, v = s.rstrip(",").split(":", 1)
        vars_[ast.literal_eval(k)] = ast.literal_eval(v.strip())
for path, url in [
    ("third_party/glslang", f"https://github.com/KhronosGroup/glslang/archive/{vars_['glslang_revision']}.tar.gz"),
    ("third_party/spirv-headers", f"https://github.com/KhronosGroup/SPIRV-Headers/archive/{vars_['spirv_headers_revision']}.tar.gz"),
    ("third_party/spirv-tools", f"https://github.com/KhronosGroup/SPIRV-Tools/archive/{vars_['spirv_tools_revision']}.tar.gz"),
]:
    if not os.path.isfile(os.path.join(path, "CMakeLists.txt")):
        os.makedirs(path, exist_ok=True)
        print(f"Fetching {url} -> {path}", flush=True)
        subprocess.check_call(["bash", "-c", f"curl -fsSL '{url}' | tar -xz -C '{path}' --strip-components 1"])
PY
        )
    fi
    "$CMAKE" -S "$W/shaderc" -B "$W/shaderc/build" "${ANDROID_CMAKE[@]}" \
        -DSHADERC_SKIP_TESTS=ON -DSHADERC_SKIP_EXAMPLES=ON -DSHADERC_SKIP_COPYRIGHT_CHECK=ON \
        -DSPIRV_SKIP_TESTS=ON -DSPIRV_SKIP_EXECUTABLES=ON -DENABLE_GLSLANG_BINARIES=OFF \
        -DSPIRV_TOOLS_BUILD_STATIC=ON -DBUILD_SHARED_LIBS=OFF
    "$CMAKE" --build "$W/shaderc/build" --target shaderc_shared -j"$JOBS"
    mkdir -p "$P/include/shaderc"
    cp "$W/shaderc/libshaderc/include/shaderc/"*.h "$P/include/shaderc/"
    cp "$W/shaderc/build/libshaderc/libshaderc_shared.so" "$P/lib/"
fi

# FFmpeg (LGPL-only, unversioned shared libraries for Android linker)
if [ ! -f "$P/lib/libavcodec.so" ]; then
    unpack ffmpeg-9.0.2.tar.xz ffmpeg
    TC=$NDK/toolchains/llvm/prebuilt/$HOST/bin
    (cd "$W/ffmpeg" && ./configure --prefix="$P" --enable-cross-compile --target-os=android --arch=aarch64 --cpu=armv8-a \
        --cc="$TC/aarch64-linux-android$API-clang" --cxx="$TC/aarch64-linux-android$API-clang++" \
        --nm="$TC/llvm-nm" --ar="$TC/llvm-ar" --ranlib="$TC/llvm-ranlib" --strip="$TC/llvm-strip" \
        --extra-ldflags=-Wl,-z,max-page-size=16384 \
        --enable-shared --disable-static --enable-pic \
        --disable-autodetect --disable-programs --disable-doc --disable-network --disable-avdevice --disable-avfilter \
        --disable-swresample --disable-everything \
        --enable-protocol=file --enable-demuxer=matroska,mov \
        --enable-decoder=vp9,vp8,vorbis,opus,h264,aac --enable-parser=vp9,vp8,vorbis,opus,h264,aac)
    sed -i.orig -e 's/^SLIBNAME_WITH_MAJOR=.*/SLIBNAME_WITH_MAJOR=$(SLIBNAME)/' \
        -e 's/^SLIBNAME_WITH_VERSION=.*/SLIBNAME_WITH_VERSION=$(SLIBNAME)/' \
        -e 's/^SLIB_INSTALL_NAME=.*/SLIB_INSTALL_NAME=$(SLIBNAME)/' \
        -e 's/^SLIB_INSTALL_LINKS=.*/SLIB_INSTALL_LINKS=/' "$W/ffmpeg/ffbuild/config.mak"
    (cd "$W/ffmpeg" && make -j"$JOBS" && make install)
fi
grep -qa 'GPL version 3\|--enable-gpl' "$P/lib/libavcodec.so" && { echo "deps: FFmpeg is not LGPL" >&2; exit 1; }

echo "android deps ready in $P:"
ls -lh "$P/lib"

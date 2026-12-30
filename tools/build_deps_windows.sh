#!/bin/bash
# make deps-windows (MSYS2 UCRT64 shell): what the shipped Windows build links against instead of MSYS2's packages,
# built from pinned sources into build/deps-win. MSYS2's FFmpeg is a GPLv3 build (x264, x265, xvid, ...); the
# release uses an LGPL-only FFmpeg with just what the game's movies need - WebM: VP9 video + Vorbis audio, plus
# VP8 / Opus / H.264 / AAC in WebM or MP4 (the same configuration as tools/build_deps_macos.sh) - and swscale.
# SDL3 also comes from source for Switch 2 USB support. Pass --sdl-only to skip FFmpeg.
# Needs: the packages from tools/setup_windows.ps1. Skipped when its output exists
# (delete build/deps-win to redo).
set -euo pipefail
cd "$(dirname "$0")/.."
P=$PWD/build/deps-win
S=$P/src
mkdir -p "$S"
JOBS=$(nproc)

fetch() {  # url sha256 file [mirror]
    if [ ! -f "$S/$3" ]; then
        for u in "$1" "${4:-}"; do
            [ -n "$u" ] || continue
            if curl -fsSL --retry 5 --retry-all-errors --retry-delay 2 --retry-connrefused --http1.1 -o "$S/$3.part" "$u"; then
                mv "$S/$3.part" "$S/$3"
                break
            elif command -v /c/Windows/System32/curl.exe >/dev/null 2>&1 && /c/Windows/System32/curl.exe -fsSL --retry 5 --retry-all-errors --retry-delay 2 --retry-connrefused --http1.1 -o "$S/$3.part" "$u" 2>/dev/null; then
                mv "$S/$3.part" "$S/$3"
                break
            fi
        done
    fi
    echo "$2  $S/$3" | sha256sum -c --quiet
}
unpack() { rm -rf "$S/$2" && mkdir -p "$S/$2" && tar -xf "$S/$1" -C "$S/$2" --strip-components 1; }

# The Switch 2 driver is compiled out of SDL without libusb. Use the same
# pinned SDL and 8BitDo fix as Linux. Link via the import library so Windows
# loads the adjacent, replaceable libusb DLL.
usb_lib=$(cygpath -u "$(gcc -print-file-name=libusb-1.0.dll.a)")
[ -f "$usb_lib" ] || { echo "Install mingw-w64-ucrt-x86_64-libusb" >&2; exit 1; }
usb=$(cd "$(dirname "$usb_lib")/.." && pwd)
if [ ! -f "$P/bin/SDL3.dll" ] || [ ! -f "$P/.sdl-3.4.22-usb-8bitdo" ]; then
    fetch https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz \
          60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427 SDL3-3.4.22.tar.gz
    unpack SDL3-3.4.22.tar.gz sdl
    patch -d "$S/sdl" -p1 < tools/sdl3-8bitdo-2c.patch
    cmake -S "$S/sdl" -B "$S/sdl/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
        -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF \
        -DSDL_HIDAPI_LIBUSB=ON -DSDL_HIDAPI_LIBUSB_SHARED=OFF \
        -DLibUSB_LIBRARY="$usb/lib/libusb-1.0.dll.a" -DLibUSB_INCLUDE_PATH="$usb/include/libusb-1.0"
    cmake --build "$S/sdl/build" -j"$JOBS"
    cmake --install "$S/sdl/build"
    cp "$S/sdl/LICENSE.txt" "$P/SDL3-LICENSE.txt"
fi
cp "$usb/bin/libusb-1.0.dll" "$P/bin/"
cp "$usb/share/licenses/libusb/COPYING" "$P/libusb-COPYING.txt"
# CMake can silently turn off libusb. Check both the driver and its dependency on cache hits too.
grep -aFq SDL_JOYSTICK_HIDAPI_SWITCH2 "$P/bin/SDL3.dll" &&
    grep -aFq libusb-1.0.dll "$P/bin/SDL3.dll" || { echo "SDL is missing Switch 2 support" >&2; exit 1; }
touch "$P/.sdl-3.4.22-usb-8bitdo"
if [ "${1:-}" = --sdl-only ]; then exit 0; fi

if [ ! -f "$P/lib/libavcodec.dll.a" ]; then
    fetch https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz \
          8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e ffmpeg-9.0.2.tar.xz \
          https://www.ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz
    unpack ffmpeg-9.0.2.tar.xz ffmpeg
    (cd "$S/ffmpeg" && ./configure --prefix="$P" --cc=gcc --cxx=g++ --arch=x86_64 --target-os=mingw32 \
        --enable-shared --disable-static --disable-asm --disable-x86asm --disable-inline-asm \
        --disable-autodetect --disable-programs --disable-doc --disable-network --disable-avdevice --disable-avfilter \
        --disable-swresample --disable-everything \
        --enable-protocol=file --enable-demuxer=matroska,mov \
        --enable-decoder=vp9,vp8,vorbis,opus,h264,aac --enable-parser=vp9,vp8,vorbis,opus,h264,aac \
        && make -j"$JOBS" && make install)
    rm -rf "$S/ffmpeg"
fi
grep -q 'GPL version 3\|--enable-gpl' "$P/lib/pkgconfig/libavcodec.pc" && { echo "deps-win: FFmpeg is not LGPL"; exit 1; }
echo "deps-win: $(ls "$P/bin"/*.dll | xargs -n1 basename | tr '\n' ' ')"

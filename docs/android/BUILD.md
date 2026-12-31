# PokeV-Recomp — Android ARM64 Build Guide

No Android Studio GUI is required. All builds run from the command line on Linux (tested on Bazzite Linux via Podman).

## 1. Build Environment (Isolated Container)

```bash
podman build -t pokev-android-build -f tools/android/Containerfile tools/android
```

Pinned toolchain inside `pokev-android-build`:
- Ubuntu `24.04`
- OpenJDK `17` (`java-17-openjdk-headless`)
- Android Platform `android-36`
- Build-Tools `36.0.0`
- CMake `3.30.4`
- Android NDK `29.0.14206865`
- ABI: `arm64-v8a`, `minSdk 30`, `targetSdk 36`, 16 KB ELF page alignment (`-Wl,-z,max-page-size=16384`).

## 2. Build Pinned ARM64 Dependencies

```bash
podman run --rm -v "$PWD:/src:Z" -w /src pokev-android-build \
  bash android/deps/build_deps.sh
```

Pinned versions (matching `tools/linux/build_deps.sh` where shared):
- `Vulkan-Headers` `vulkan-sdk-1.4.350.1`
- `VulkanMemoryAllocator` `v3.3.0`
- `volk` `vulkan-sdk-1.4.350.1`
- `SDL3` `release-3.4.22` (+ `tools/sdl3-8bitdo-2c.patch` + Java keyboard D-pad classification fix)
- `shaderc` `v2026.3` (shared, with glslang + SPIRV-Tools static inside)
- `FFmpeg` `9.0.2` (LGPL-only, unversioned `.so` names)
- `opus` `v1.5.2` (static `libopus.a`)
- `libadrenotools` (`8fae8ce`, BSD-2) + `liblinkernsbypass` (`aa39758`, BSD-2)

## 3. Build Debug APK

```bash
podman run --rm -v "$PWD:/src:Z" -w /src pokev-android-build \
  bash -c 'cd android && gradle assembleDebug'
```

*(Gradle wrapper will be generated/included in `android/` so `./gradlew assembleDebug` works both locally and in CI.)*

Output APK:
`android/app/build/outputs/apk/debug/app-debug.apk`

## 4. Install & Run via ADB

```bash
adb install -r android/app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.pokevrecomp.android/com.pokevrecomp.PokeVActivity
adb logcat -s PokeVRecomp SDL SDL/APP
```

Debug launch switches (ignored in non-debuggable release builds):
```bash
adb shell am start -n com.pokevrecomp.android/com.pokevrecomp.PokeVActivity \
  --es LARECOMP_ANDROID_DIAG 1
```

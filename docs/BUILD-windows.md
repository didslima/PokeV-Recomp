# Building PokeV-Recomp on Windows (x86-64)

Status: part of main. Builds and runs the game on Vulkan (with your own game files); `make dist` packages the
release zip.

## One-time setup
Run in PowerShell from the repo root:

    powershell -ExecutionPolicy Bypass -File tools\setup_windows.ps1

This installs MSYS2 (UCRT64: clang, lld, make, CMake, Ninja, patch, libusb, SDL3, FFmpeg, Vulkan loader + headers, shaderc, Vulkan Memory
Allocator, validation layers), Python 3.12 for the tools (`tools\venv`: unicorn, capstone, lz4) and the randomizer
(`third_party\LAS-Randomizer\venv`) and switches the clone to LF line endings.

## Build
From an MSYS2 UCRT64 shell, or Git Bash with MSYS2 first on PATH:

    export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH"
    make gen        # once: recompile the game from extracted/exefs (your own game files; see the start screen)
    make -j         # -> build/PokeV-Recomp.exe and the game code library build/lasgame.dll

Without `generated/` only the app is built: the start screen builds the game code itself when you set up the game
files (as for players), given the generator and the compiler (`make gen-helper`, `tools/fetch_zig.sh`).
`make runtime-objs` compiles the runtime only (quick check).

Run from a shell that has `C:\msys64\ucrt64\bin` on PATH (SDL3, FFmpeg, Vulkan, shaderc DLLs).

## Switch 2 Pro Controller

The Windows packages build SDL3 with libusb. The stock MSYS2 SDL3 may lack the Switch 2 HIDAPI driver.
For a development build, install the dependencies with the setup script above, then use a UCRT64 shell.

    bash tools/build_deps_windows.sh --sdl-only
    export PATH="$PWD/build/deps-win/bin:$PATH"
    make -j10 B=build/usb DEPS="$PWD/build/deps-win"

Keep the built `SDL3.dll` and `libusb-1.0.dll` together. A stale SDL beside the executable takes precedence over PATH.

Connect the Pro Controller over USB or use Switch 2 Connect in **USBIP → Switch2** mode. The game log
should show `product 057e:2069` when the gamepad opens. The name may omit the 2. This path expects a USB
device, including virtual USB, and does not add direct Bluetooth support.

If Switch 2 Connect is still exporting a controller after Windows loses its USBIP connection, an
interactive launch checks once in the background. It uses the installed USBip client under Program Files
to reattach a local Switch 2 Pro (057e:2069) in the current Windows session. It skips busy endpoints,
never detaches a device and does not install a driver or request elevation. Set `LARECOMP_SWITCH2_USBIP=0`
to disable this check. Hidden and scripted runs skip it.

For the printed Nintendo letters, select **F1 → Controls → A / B / X / Y layout → Nintendo (A on the right)**.
Button icons are a separate option. Existing bindings are preserved.

## Package
    make rando-helper   # the seed generator without Python (build/helper/rando-gen)
    make gen-helper     # the game code generator without Python (build/helper/lasgen)
    tools/fetch_zig.sh  # the compiler the start screen builds the game code with (build/zig)
    make dist           # -> build/dist/PokeV-Recomp-<version>-windows.zip (no game code inside)

The zip's `PokeV-Recomp/` folder holds `PokeV-Recomp.exe` (icon from `docs/icon/icon.ico`, via windres),
`rando-gen/` and the MSYS2 DLLs. No installer: game files, saves, seeds and settings are kept next to the exe, so
the folder must be writable (the app says so and quits if it isn't, e.g. under Program Files). A source checkout
with `extracted/` in the starting folder keeps using that folder instead.

## Differences from macOS
- Guest window 0x70_0000_0000..0x73_2000_0000 is reserved with VirtualAlloc and committed per region
  (kernel regions, modules, HLE heap); stray first touches are committed by a vectored exception handler.
- AArch64 FP/SIMD instructions are lowered to C (`gen.py --simd=c`, the default on non-arm64 hosts) instead of
  inline-asm passthrough.
- Renderer: Vulkan (runtime/nvn/vulkan) instead of Metal; shaders are translated to GLSL and compiled with
  shaderc. macOS keeps Metal.
- Seed switches and "Title screen" reboot the game in place on both (runtime/main.c); the only re-exec left is
  the startup retry when the guest window is taken, which on Windows starts a new process and exits.

## Tests
- `tools/test_translate.sh`: shader translator fuzz (MSL output unchanged, GLSL compiles and validates).
- `tools/test_vk_pipelines.sh`: fuzzed shaders through the backend's compile/reflection into real pipelines.
- `LARECOMP_VK_VALIDATION=1` with `VK_ADD_LAYER_PATH` pointing at `C:\msys64\ucrt64\bin`: Khronos validation layer.
- Run test windows directly, not under MSYS `timeout` (it stalls the window).

### Optional planar water test

Enable water reflections in F1, choose **Mirrored scene**, then enable
**Planar reflections only**. Existing configurations keep the original
fallback. The corresponding settings in larecomp.ini are

    water_reflections = 1
    water_reflection_method = 2
    planar_only = 1

The mirror still draws the scene from below the water. Outside its valid
coverage the pass keeps the original water and any enabled depth or
caustic effects. It skips the screen-space ray search and sky-fill pass.
The second camera still costs GPU time. Test a shoreline and a distant
horizon while panning. Check for foreground silhouettes appearing in the
water. Set `LARECOMP_PLANAR_ONLY=0` or `1` for a process override.

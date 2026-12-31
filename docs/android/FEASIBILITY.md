# PokeV-Recomp — Android ARM64 Feasibility Audit (Phase A)

> Status: **Preliminary + host diagnostic complete; Pixel 8 Pro device diagnostic pending NDK build.**
> Branch: `feat/android-port` (base commit `2f29f132`).

## 1. Executive Summary

A native Android ARM64 port of **PokeV-Recomp** (Pokémon Scarlet & Violet 4.0.0) is **architecturally feasible** using the existing static-recompilation architecture. Our direct MIT-licensed upstream, [`peiikai/LASRecomp`](https://github.com/peiikai/LASRecomp), already ships a working Android ARM64 port (MIT).

The major engineering challenges specific to **Pokémon Scarlet & Violet** (versus Link's Awakening) are:

1. **64 GiB Guest Virtual Address Space** (`GUEST_LO = 0x7000000000`, `GUEST_HI = 0x8000000000`, `ALIAS_SIZE = 48 GiB`, `HEAP_MAX = 4088 MiB`).
   - On **48-bit VA Android kernels** (verified live on Pixel 8 Pro / Android 17: linker at `0xdb1223c00000`, stack at `0xf3cdb85c7000`), the canonical `[0x7000000000, 0x8000000000)` region sits in the lower 512 GiB and is clear of Zygote/Bionic mappings.
   - On **39-bit VA Android kernels** (`0x0000000000..0x7FFFFFFFFF`), the canonical range collides with linker/vdso/stack. Supporting a relocatable window (`LARECOMP_DYN_BASE`, as LASRecomp does) will be required for broad device compatibility.
2. **Memory pressure & unified mobile RAM**: SV uses ~3.25–4.0 GiB guest heap/alias memory plus GPU textures/pipelines. On 8–12 GB phones (Pixel 8 Pro has 11.45 GB total, ~4.6 GB available at idle), guest-heap zero-copy import (`VK_EXT_external_memory_host` / `VK_EXT_map_memory_placed`) may be unavailable or unsafe; copy-based guest buffer mirroring with conservative cache budgets is required.
3. **Mobile GPU texture compression & Vulkan features**: Desktop GPUs have BC1–BC7 (`textureCompressionBC`). Mobile GPUs (Mali-G715 on Tensor G3, Adreno) often lack BC1–BC7 hardware support; SV uses **BC6H** skyboxes (`exec.c:12033`) and BC textures in addition to ASTC. CPU fallback decoding (matching `runtime/nvn/astc.c`) is required when `textureCompressionBC == VK_FALSE`.
4. **Extra dependencies & modules vs LASRecomp**:
   - `subsdk0` (3 guest modules: `main`, `sdk`, `subsdk0`).
   - `libopus` (required by `runtime/services/hwopus.c`).
   - `third_party/pokopia-coop` (portable C11 Link Play module).
   - PokeV's modular launcher UI (`runtime/ui/design/*.cpp`, `runtime/ui/launcher/*/*.cpp`, `runtime/ui/launcher/infra/*.mm`).
   - `romfs.bin` single-file image support (`runtime/services/fs.c`), which avoids copying tens of thousands of small files through Android SAF.
5. **Recompilation game library delivery**: Players cannot run desktop `.so`/`.dll` game libraries on Android Bionic. Initial Phase C targets externally cross-compiled Android ARM64 `lasgame.so` (NDK, `c++_static`/no-glibc). Long-term options (on-device Python+zig vs desktop-assisted companion vs embedded compiler) are evaluated in Section 6.

## 2. Prior-Art Review & License Audit

All four priority repositories from `LOCAL_IMPLEMENTATION_GUIDELINES.md` plus the additional repositories requested for this port were reviewed:

| Repository | License | Android Support | Relevance & Reuse Decision |
|---|---|---|---|
| [`peiikai/LASRecomp`](https://github.com/peiikai/LASRecomp) | MIT | Yes (`android/`, `runtime/platform/android_storage.c`, `docs/android.md`, `gen.py --dyn-base`) | **Primary reference (direct upstream).** Adapt Gradle/CMake structure, `volk` dynamic loading, `libadrenotools` (BSD-2) optional Turnip loader, logcat pipe, `_Unwind_Backtrace`, SAF picker, 16 KB page alignment (`-Wl,-z,max-page-size=16384`), `VK_SC_MAX 16`, SDL3 keyboard-classification patch, pre-rotated swapchain concepts. |
| [`Zexyen/Witch-Time`](https://github.com/Zexyen/Witch-Time) | GPL-3.0 | Yes (`android/`, `SetupActivity.java`, `TouchControls.java`) | **Architectural reference only — NO code copied (GPL-3.0 vs MIT).** Uses direct ARM64 execution (`nxnative`-style) rather than static recompilation. Useful ideas: touch controls exposed as virtual SDL gamepad via bridge, Turnip auto-fallback to system driver if first frames fail, avoiding LITTLE cores for frame threads. |
| [`Revivedx/SavageWindRecomp`](https://github.com/Revivedx/SavageWindRecomp) | Custom / NOASSERTION | No (`docs/` only) | Checked — not applicable to Android port. |
| [`Simon3Sarkis/super-odyssey-pc-recomp`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp) | Custom / NOASSERTION | No (`docs/` only) | Checked — not applicable to Android port. |
| [`IamWilmar/xenoblade-recomp`](https://github.com/iamwilmar/xenoblade-recomp) | GPL-3.0 | Yes (Adreno 650 / Snapdragon 865) | **Architectural reference only — NO code copied (GPL-3.0 vs MIT).** Useful mobile tuning lessons: locked 30 FPS (33 ms budget), bounded GPU cache sizes under tight RAM, big/LITTLE thread affinity, Android IME keyboard bridge. |
| [`elripalda/RecompLauncher`](https://github.com/elripalda/RecompLauncher) | GPL-3.0 | Docs (`docs/ANDROID.md`) | **Contract reference.** Standalone signed `arm64-v8a` APK named `PokeV-Recomp-vX.Y.Z-android-arm64.apk`, monotonically rising `versionCode`, fixed `applicationId`, `MAIN`+`LAUNCHER` (+ optional `LEANBACK_LAUNCHER`), `RECOMPLAUNCHER=1` extra. In-process execution API is **not finalized** yet. |
| [`Hexveil404/PokeZ-ARecomp`](https://github.com/Hexveil404/PokeZ-ARecomp) | MIT ancestor | No | Checked — no Android directory. |
| [`libsdl-org/SDL`](https://github.com/libsdl-org/SDL) | zlib | Yes (official `SDLActivity`) | **Direct dependency** (pinned `release-3.4.22`, matching `tools/linux/build_deps.sh` + `tools/sdl3-8bitdo-2c.patch`). |

## 3. Codebase Incompatibility Matrix

| Area / File | Issue on Android (Bionic / arm64-v8a) | Severity | Mitigation |
|---|---|---|---|
| `runtime/platform/linux_compat.h` | Uses `__GLIBC_PREREQ(...)`, which fails to compile under Bionic. | Blocker | Guard with `#if defined(__GLIBC__) && !defined(__ANDROID__)`. Bionic natively provides `strlcpy`, `strlcat`, `arc4random`, `arc4random_uniform`. |
| `runtime/platform/linux.c` | Includes `<execinfo.h>` / calls `backtrace()` (missing before API 33); `plat_exec` cannot `execv` `app_process64`; `userfaultfd` + `PAGEMAP_SCAN` blocked by SELinux; `log_to_file_without_terminal` lacks logcat; `plat_exe_path` returns `/system/bin/app_process64`; `plat_system_info` expects `/etc/os-release`. | Blocker | Move Android-specific implementations cleanly into `runtime/platform/android.c` (sharing POSIX code in `linux.c` + `posix_log.h` without duplication). Use `_Unwind_Backtrace`, `__android_log_write`, `SDL_GetAndroidInternalStoragePath()`, `__system_property_get`, and Java `restartApp()`. Skip `userfaultfd` on Android (returns `-1`, renderer falls back to normal tracking). |
| `runtime/rt.h`, `runtime/main.c` | Fixed `GUEST_LO=0x7000000000..0x8000000000` (64 GiB). Fails on 39-bit VA kernels; succeeds on 48-bit VA kernels (verified below for Pixel 8 Pro). Also `plat_exec` cannot re-exec on collision. | High | Phase A/B: verify canonical 64 GiB on Pixel 8 Pro. Long-term: opt-in `LARECOMP_DYN_BASE` (does **not** change desktop `GAMELIB_ID`). |
| `runtime/paths.c` | Default data root uses `$XDG_DATA_HOME`/`~/.local/share/pokev-recomp`, which doesn't exist / isn't writable on Android. | Blocker | Use `SDL_GetAndroidExternalStoragePath()` (app-scoped external dir: `Android/data/com.pokevrecomp.android/files`, writable without broad permissions). |
| `runtime/nvn/vulkan/vk.h` | Directly includes `<vulkan/vulkan.h>` (Android's `libvulkan.so` exports only Vulkan 1.1 before API 33). | Blocker | Use `volk` (`#include <volk.h>`) with `VK_NO_PROTOTYPES`, `IMGUI_IMPL_VULKAN_USE_VOLK`, `VMA_STATIC_VULKAN_FUNCTIONS=0`, `VMA_DYNAMIC_VULKAN_FUNCTIONS=1`. |
| `runtime/nvn/vulkan/device.c` | Desktop assumptions: `VK_SC_MAX=8` (Mali can return >8), optional extensions (`VK_EXT_external_memory_host`, `VK_EXT_map_memory_placed`, `VK_EXT_robustness2`, `VK_EXT_vertex_input_dynamic_state`, `VK_KHR_maintenance7`), no `vk_android_load()`, HDR/DLAA enabled probes. | High | Raise `VK_SC_MAX` to 16 on Android; call `vk_android_load()`; keep all optional extensions strictly capability-gated; disable DLAA/XeSS/FrameGen/HDR on Android. |
| `runtime/nvn/vulkan/textures.c` | No CPU fallback decoder for BC1–BC7 (incl. BC6H skyboxes) when `textureCompressionBC == VK_FALSE`. | High (Phase D) | Gate BC formats on `g_vk.bc_tex`; add CPU fallback decoders for Phase D mobile GPU compatibility. |
| `runtime/nvn/vulkan/dlaa.c` | Already stubbed for non-`x86_64` Linux. | OK | Disabled automatically on `arm64-v8a`. |
| `runtime/nvn/vulkan/xess.cpp` | Uses `dlopen("libxess.so")`, gracefully returns unavailable. | OK | Exclude or keep stubbed on Android. |
| `runtime/nvn/vulkan/framegen.cpp`, `fsr2.cpp` | FidelityFX desktop compute pipelines (expensive/unsupported on mobile GPUs, `wchar_t` assumptions). | Medium | Exclude on Android with clean no-op C stubs (saves APK size and avoids build issues). |
| `runtime/services/ssl.c` | OpenSSL guarded by `#ifdef HAVE_OPENSSL`. | Low | Build without `HAVE_OPENSSL` initially (offline-first). |
| `runtime/services/hwopus.c` | Requires `libopus`. | Blocker (Build) | Build pinned `opus v1.5.2` static (`libopus.a`) for `arm64-v8a`. |
| `runtime/services/fs.c` | Supports both `romfs/` and `romfs.bin`. | OK (advantage!) | Prefer `romfs.bin` on Android (single file import is dramatically faster over SAF). |
| `runtime/gamelib.c` | Shared storage (`Android/data/...`) is mounted `noexec` on Android; `dlopen` fails there. | Blocker (Phase C) | Copy user-provided `lasgame.so` into app internal storage (`getFilesDir()`) before `dlopen`, or bundle in local private dev APK only. |
| `runtime/gamebuild.c` | Spawns desktop `lasgen` / `zig cc` with `-target aarch64-linux-gnu`. | High (Phase C) | Android executes programs only from `nativeLibraryDir` (`lib*.so`). Phase C starts with external NDK-built `lasgame.so`. |
| `runtime/ui/updater.cpp`, `win_zip.cpp` | Desktop self-updater / AppImage / zip replacement. | Low | Stub/disable on Android (updates go via APK / RecompLauncher). |
| `runtime/cpu.h`, `simd.h`, `simd_fp.h` | Pure C with AArch64 `mrs/msr fpcr/fpsr` and `yield` support. Note: 128-bit CAS (`ldxp64`/`stxp64`) must compile without missing `__sync_*_16` libatomic symbols on Android NDK. | Medium | Verified in Phase A/B diagnostic (`atomic_128_cas`). |
| 16 KB page sizes (Android 15+) | Every `.so` in the APK must align `PT_LOAD` segments to 16 KB. | Blocker | Pass `-Wl,-z,max-page-size=16384` to every native build (SDL3, shaderc, FFmpeg, opus, `libmain.so`, `lasgame.so`). |
| `Makefile` `GAMELIB_ID` | Touching `tools/gen.py`, `lifter.py`, `cpu.h`, `simd*.h`, `gamelib.h`, `hle_symbols.txt` invalidates desktop game libraries. | Constraint | Keep all desktop `GAMELIB_ID` inputs **unchanged**! Android-only flags live in `android/` CMake. |

## 4. Target Test Device vs Host Baseline

### Physical Device (Connected via USB ADB: `<adb-serial>`)
- **Model**: Google Pixel 8 Pro (`husky`)
- **SoC / GPU**: Google Tensor G3 (`zuma`) / ARM Mali-G715 (`ro.hardware.vulkan=mali`)
- **OS**: Android 17 (SDK 37), kernel `6.1.194-android14-11-g514632557abd aarch64`
- **ABI / Page Size**: `arm64-v8a`, `4096` bytes
- **RAM**: 11,452,920 kB (~11.45 GB total, ~4.58 GB available at idle)
- **Storage**: 110 GB `/data`, 66 GB free
- **Vulkan**: `4210688` (Vulkan 1.3.0), level 1, compute supported
- **Observed `/proc/self/maps` (shell)**: `linker64` at `0xdb1223c00000`, `[stack]` at `0xf3cdb85c7000` → **48-bit VA space** confirmed!

### Host Linux Baseline (`build/android-diag/diag_guest_mem_host`)
- OS: Bazzite 45 / Linux `7.3.9-ogc1.1.fc45.x86_64` (x86_64), 16 threads, 30 GiB RAM
- `canonical_64g_clear_in_maps`: **YES**
- `mmap canon_64g_noreplace (0x7000000000 + 64.0 GiB)`: **OK** (`exact=YES rw=YES`)
- `mmap heap_max_4088m_hint (0x7240000000 + 4.0 GiB)`: **OK** (`exact=YES rw=YES`)
- `mprotect_in_guest_window`: `ro=0 rw=0`
- `reset_guest_map_fixed`: **OK**
- `touch_64m_in_heap`: 19.50 ms
- `userfaultfd(USER_MODE_ONLY)`: OK (expected FAIL on Android due to SELinux)
- `process_vm_readv_self`: OK (`match=YES`)
- `clock_nanosleep_1ms`: 1053 µs
- `thread_local_tls`: OK
- `atomic_128_cas`: OK (with `-march=x86-64-v3`)

> *Physical Pixel 8 Pro empirical results (`tools/android/run_diag.sh <adb-serial>`, CLI binary; app-sandbox differences noted below):*

### Pixel 8 Pro Physical Results (`diag_guest_mem_arm64`)
- **OS / Kernel**: `Linux 6.1.194-android14-11-g514632557abd (aarch64)`, Android 17 (API 37), `page_size = 4096`, 9 online CPUs, 11,184.5 MiB RAM (`rlimit_nofile = 32768 / 524288`)
- **Virtual Address Space**: `max_mapped_addr = 0xe5fda5395000` (**~48-bit VA**), `canonical_64g_clear_in_maps = YES`
- **Guest Memory Reservations**:
  - `mmap canon_64g_noreplace (0x7000000000 + 64.0 GiB)`: **OK** (`exact=YES rw=YES`)
  - `mmap dyn_64g_0x1000000000 / 0x2000000000`: **OK** (`exact=YES rw=YES`)
  - `mmap heap_max_4088m_hint (0x7240000000 + 4.0 GiB)`: **OK** (`exact=YES rw=YES`)
  - `mprotect_in_guest_window`: `ro=0 rw=0`
  - `reset_guest_map_fixed`: **OK**
  - `touch_64m_in_heap`: 79.49 ms
- **OS Primitives**: `userfaultfd(USER_MODE_ONLY)` OK in shell domain (re-verify in `untrusted_app` domain), `process_vm_readv_self` OK, `clock_nanosleep_1ms` = 1157 µs, `thread_local_tls` OK, `atomic_128_cas` OK.
- **Vulkan**: Loader `1.4.0`, **`Mali-G715`** (`vendor=0x13b5 device=0xb8a20000`, `api=1.4.343`, driver `v1.r54p3-00eac0.3b2383583c05a191e2a44038212e020d`), `heap[0]=10769.5 MiB`, `maxStorageBufferRange=2147483648` (**2 GiB < HEAP_MAX 4088 MiB!**), `maxBoundDescriptorSets=7`.
  - **Supported key extensions**: `VK_EXT_external_memory_host`, `VK_KHR_map_memory2`, `VK_KHR_external_memory_fd`, `VK_EXT_external_memory_dma_buf`, `VK_EXT_vertex_input_dynamic_state`, `VK_EXT_robustness2`, `VK_EXT_custom_border_color`, `VK_KHR_dynamic_rendering`, `VK_KHR_synchronization2`, `VK_KHR_maintenance7`, `VK_EXT_extended_dynamic_state{,2,3}`, `VK_EXT_graphics_pipeline_library`, `VK_KHR_present_id`, `VK_EXT_device_fault`.
  - **Missing extensions**: `VK_EXT_map_memory_placed`, `VK_EXT_vertex_attribute_divisor`, `VK_EXT_memory_budget`, `VK_KHR_present_wait`.
  - **Supported key features**: `geometryShader=1`, `samplerAnisotropy=1`, `robustBufferAccess=1`, `textureCompressionASTC_LDR=1`, `textureCompressionETC2=1`, `storageBuffer16BitAccess=1`, `timelineSemaphore=1`, `bufferDeviceAddress=1`, `shaderInt8=1`, `scalarBlockLayout=1`, `uniformAndStorageBuffer8BitAccess=1`, `storageBuffer8BitAccess=1`, `samplerMirrorClampToEdge=1`, `samplerFilterMinmax=1`, `shaderOutputLayer=1`, `shaderOutputViewportIndex=1`, `dynamicRendering=1`, `synchronization2=1`, `subgroupSizeControl=1`, `shaderDemoteToHelperInvocation=1`, `shaderTerminateInvocation=1`, `maintenance4=1`.
  - **CRITICAL MISSING FEATURE**: **`textureCompressionBC=0`** (no hardware BC1–BC7 / BC6H). CPU fallback decoding is required in Phase D.

## 5. Guest Address Space Analysis (`0x7000000000..0x8000000000`)

- **Canonical layout**:
  - `MAIN_BASE`: `0x7000000000`
  - `SDK_BASE`: `0x7008000000` (+128 MiB)
  - `SUBSDK_BASE`: `0x700A000000` (`subsdk0`)
  - `HLE_BASE`: `0x7080000000` (+1 MiB)
  - `TLS_BASE`: `0x7090000000` (+4 MiB)
  - `HLE_HEAP`: `0x7092000000` (+224 MiB)
  - `HEAP_BASE`: `0x7240000000` (`HEAP_MAX = 0x00FF800000`, ~4088 MiB)
  - `ALIAS_BASE`: `0x7400000000` (`ALIAS_SIZE = 0x0C00000000`, 48 GiB)
- **48-bit VA Android devices** (e.g., Pixel 8 Pro / Android 14+ GKI): `0x7000000000..0x8000000000` sits at 448–512 GiB while ART/linker/stack live above ~`0xd00000000000`. The **exact canonical 64 GiB layout** works without changing a single generated instruction or invalidating `GAMELIB_ID`!
- **39-bit VA Android devices** (some older OEM kernels): `0x7000000000..0x8000000000` collides with Zygote/linker/stack. Future support requires `LARECOMP_DYN_BASE` (following LASRecomp's `--dyn-base` design) with a shrunk alias region or dynamic placement.

## 6. End-User Game Code Preparation Options (Preview for Phase C)

| Approach | Storage | RAM | Build Time | Security / Restrictions | Usability | Licensing |
|---|---|---|---|---|---|---|
| **1. Desktop-assisted preparation** | Low on phone (compiled `lasgame.so` ~100–250 MB) | Low | Fast (PC multi-core) | App copies `lasgame.so` to `getFilesDir()` for `dlopen` | Requires PC once | Clean (MIT) |
| **2. On-device Python + zig (LASRecomp model)** | High (~400 MB toolchain + several GB temp `.c`/`.o`) | Very high (SV has much larger `main` than LA!) | Very slow (15–45+ min, thermal throttling) | `lib*.so` launchers in `nativeLibraryDir` (`useLegacyPackaging = true`) | No PC needed | Check zig/capstone/unicorn licenses |
| **3. Embedded libclang/TCC library** | Medium | High | Slow / poor codegen (TCC) | No exec restriction | Complex | TCC is LGPL, LLVM large |
| **4. Direct native ARM64 execution (`nxnative` style)** | Low | Low | Instant (patch table) | Needs writable+exec or patched pages (`mprotect(RX)`) | Best UX | Requires replacing static-recomp architecture (**out of scope** per mission rules) |

**Recommended path**: Start with **(1) Desktop-assisted external NDK-compiled `lasgame.so`** for Phase C correctness validation, then evaluate **(2) On-device Python + zig** with strict RAM/thermal budgeting if SV's generated chunks fit comfortably on 8–12 GB phones.

## 7. Next Step

Proceed directly to **Phase B** — finish building the `pokev-android-build` Podman image, cross-compile and run `diag_guest_mem_arm64` on Pixel 8 Pro, build Android ARM64 dependencies, implement `runtime/platform/android.c` + `android/` Gradle/CMake project + `PokeVActivity.java`, and package/install/test the debug APK on Pixel 8 Pro.

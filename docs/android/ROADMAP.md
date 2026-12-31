# PokeV-Recomp — Android ARM64 Port Roadmap

| Phase | Scope | Status |
|---|---|---|
| **A — Feasibility audit** | Codebase audit, prior-art/license review, host + Pixel 8 Pro guest memory & Vulkan diagnostic, `FEASIBILITY.md` | **Complete** (`2637d233`) |
| **B — Build infrastructure** | Podman SDK/NDK/JDK image, pinned arm64 deps (SDL3, shaderc, volk, VMA, Vulkan-Headers, FFmpeg LGPL, opus, libadrenotools), `runtime/platform/android.c`, `android/` Gradle+CMake, `PokeVActivity.java`, `libmain.so`, 16 KB alignment, debug APK running on Pixel 8 Pro | **Complete** (verified on Pixel 8 Pro!) |
| **C — Recompiled game execution** | External NDK-compiled arm64 `lasgame.so`, ABI/symbol/TLS/SIMD/HLE/thread/init verification, Scarlet & Violet build ID checks, end-user workflow evaluation | Pending |
| **D — Mobile Vulkan renderer** | Adreno & Mali compatibility, capability gating, CPU BC1–BC7 fallback (incl. BC6H), conservative mobile profile (handheld, 30 FPS, reduced res, bounded caches), first frame → gameplay milestones | Pending |
| **E — Android usability** | Gamepad (BT/USB), configurable touch overlay, mobile launcher UI, F1 replacement, SAF import (game/DLC/saves), pause/resume/surface/audio lifecycle, memory pressure, accessible crash logs | Pending |
| **F — Performance & stability** | FPS/frame-time/CPU/GPU/RAM/VRAM/shader/load/thermal/battery measurements, residency/eviction/scheduling/TBDR tuning, locked 30 FPS target | Pending |
| **G — CI & RecompLauncher** | Isolated Android GH Actions workflow, reproducible APK, automated Android tests, unsigned/env-configured release signing, monotonic `versionCode`, RecompLauncher naming & save-sync evaluation | Pending |

## Target Game Milestones (Phase D)

1. First rendered frame
2. Intro cutscene
3. Main menu
4. Save loading
5. Open-world gameplay
6. Pokémon encounters
7. Battles
8. Area transitions
9. Cutscenes
10. Saving and reloading

# PokeV-Recomp — Android Known Issues

| ID | Area | Description | Severity | Status |
|---|---|---|---|---|
| AND-001 | Guest VA (39-bit kernels) | Fixed `0x7000000000..0x8000000000` (64 GiB) works on 48-bit VA kernels (Pixel 8 Pro verified clear) but will collide with Zygote/linker/stack on 39-bit VA kernels. Requires opt-in `LARECOMP_DYN_BASE`. | High (broad compat) | Open |
| AND-002 | Mobile BC textures | `runtime/nvn/vulkan/textures.c` lacked CPU fallback decoders for BC1–BC7 (including BC6H skyboxes) when `textureCompressionBC == VK_FALSE` (verified `0` on Pixel 8 Pro Mali-G715). Fixed by vendoring MIT `runtime/nvn/bc.{h,c}` from `peiikai/LASRecomp` and wiring CPU fallback in `textures.c`. | High (Phase D) | Fixed (untested in-game) |
| AND-003 | Write tracking | `userfaultfd` + `PAGEMAP_SCAN` are blocked by Android SELinux; runtime must fall back cleanly to untracked/copy-based paths. | Medium | Mitigated in Phase B |
| AND-004 | No `exec` on shared storage | `Android/data/.../files` is mounted `noexec`; `lasgame.so` must be copied to internal storage (`getFilesDir()`) before `dlopen`. | High (Phase C) | Open |
| AND-005 | On-device compilation | Building Scarlet/Violet's large `main` NSO on-device with Python+zig faces high RAM/storage/thermal costs. Initial Phase C targets externally cross-compiled `lasgame.so`. | Medium (Phase C) | Open |
| AND-006 | `GAMELIB_ID` stability | Any edits to `tools/gen.py`, `lifter.py`, `cpu.h`, `simd*.h`, `gamelib.h`, or `hle_symbols.txt` invalidate desktop players' compiled game libraries. Must remain untouched unless strictly necessary and gated. | Constraint | Guarded |
| AND-007 | Desktop-only GPU features | DLAA/DLSS, Intel XeSS, FSR 3 frame generation, FSR 2, HDR, HD textures disabled on Android initially. | Low (intentional) | Planned |
| AND-008 | OpenSSL / Online | `HAVE_OPENSSL` disabled initially on Android (offline-first). | Low | Planned |
| AND-009 | Pre-rotated swapchain | Phone displays are natively portrait underneath; without `VK_SURFACE_TRANSFORM_ROTATE_*` handling, SurfaceFlinger falls back to GPU client rotation every frame. | Medium (Phase D/F) | Open |
| AND-010 | Host `diag_guest_mem.c` x86-64 CAS | Compiling `diag_guest_mem.c` on x86-64 requires `-march=x86-64-v3` (or `-mcx16`) for `__sync_val_compare_and_swap` on `__uint128_t`. | Trivial | Noted |

# PokeV-Recomp — Android Testing Log

## Environment
- Host: Bazzite 45 (Linux `7.3.9-ogc1.1.fc45.x86_64`, x86_64, 16 threads, 30 GiB RAM)
- Physical Android device: Google Pixel 8 Pro (`husky`, Tensor G3, ARM Mali-G715, Android 17 / SDK 37, `arm64-v8a`, 4096-byte page size, 11.45 GiB RAM, 66 GiB free, Vulkan 1.3.0)
- ADB serial: `<adb-serial>`

## Test Runs

### Host Baseline (`diag_guest_mem_host`)
Command:
```bash
gcc -O2 -march=x86-64-v3 -Wall tools/android/diag_guest_mem.c -ldl -lpthread -o build/android-diag/diag_guest_mem_host && ./build/android-diag/diag_guest_mem_host
```
Result: **PASS** (canonical 64 GiB window `[0x7000000000, 0x8000000000)` reserved exactly, `HEAP_MAX` 4088 MiB OK, `mprotect` OK, `reset_guest_map_fixed` OK, `touch_64m_in_heap` 19.50 ms, `userfaultfd` OK, `process_vm_readv` OK, `clock_nanosleep` 1053 µs, TLS OK, 128-bit CAS OK).

### Pixel 8 Pro (`diag_guest_mem_arm64`)
Command:
```bash
./tools/android/run_diag.sh <adb-serial>
```
Result: **PASS** (`Linux 6.1.194`, 9 CPUs, 11,184.5 MiB RAM, 4096-byte page size, ~48-bit VA space `max_mapped_addr=0xe5fda5395000`, `canonical_64g_clear_in_maps=YES`, `mmap canon_64g_noreplace` **OK** `exact=YES rw=YES`, `heap_max_4088m_hint` **OK**, `mprotect` OK, `reset_guest_map_fixed` OK, `touch_64m_in_heap` 79.49 ms, `atomic_128_cas` OK, `thread_local_tls` OK, Vulkan `1.4.343` on `Mali-G715`, `textureCompressionBC=0`, `textureCompressionASTC_LDR=1`, `maxStorageBufferRange=2147483648`).

*(Note: shell diagnostic ran in ADB shell domain; app-sandbox `/proc/self/maps` and `mmap` results will also be logged inside `PokeVActivity`.)*

### Debug APK Build & Device Launch (Pixel 8 Pro)
Command:
```bash
podman run --rm -v "$PWD:/src:z" -v "$GRADLE_HOME:/root/.gradle:z" -v "$DOT_ANDROID:/root/.android:z" \
  -w /src/android localhost/pokev-android-build:latest bash -c './gradlew assembleDebug --no-daemon'
adb -s <adb-serial> install -r android/app/build/outputs/apk/debug/app-debug.apk
adb -s <adb-serial> shell am start -S -n com.pokevrecomp.android/com.pokevrecomp.PokeVActivity
```
Result: **PASS**
- APK: `android/app/build/outputs/apk/debug/app-debug.apk` (18 MB)
- SHA-256: `abe8c0a426222beb4817d970240b6b0c21da7165c149900004d880048a9ef3ac`
- All 11 bundled `.so` files verified 16 KB page-aligned (`2**14` via `llvm-objdump -p`).
- App launched inside `untrusted_app` sandbox on Pixel 8 Pro (Android 17 / API 37):
  - `[android-diag] page_size=4096 max_mapped=0xed6a91778000 guest_64g_reserved=YES [0x7000000000-0x8000000000)`
  - SDL3 initialized `2992x1344` landscape surface cleanly.
  - Vulkan 1.3 initialized on `Mali-G715` (`1.4.343`, dynamic rendering yes, synchronization2 yes, extended dynamic state yes/yes, dynamic vertex input yes, swapchain `2992x1344`, 6 images, fifo, recorder thread off for Mali).
  - Recommended profile auto-applied: `Light (Mali-G715, 11 GB video memory, 9 threads, 11 GB RAM): resolution 50%, 30 fps`.
  - Real-device bugs caught and fixed:
    1. `preTransform = caps.currentTransform` rotated/stretched UI on portrait panel → switched to `VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR` on Android (verified upright via `pixel8pro_launch_v2.png`).
    2. `present_fifo_made != g_settings.present_fifo` & `VK_SUBOPTIMAL_KHR` triggered swapchain recreate loop / log spam → fixed in `device.c`, `settings.c`, `record.c`. Zero errors or recreates in logcat.

### Desktop Regression Suite
Command (in `localhost/pokev-recomp-build:amd64`):
```bash
python3 tools/test_game_identity.py && python3 tools/test_save.py && python3 tools/test_diag.py && python3 tools/test_enhancements.py && clang -c -O2 -Wall -Iruntime runtime/nvn/bc.c -o /tmp/bc.o
```
Result: **PASS** (all unit tests pass; `runtime/nvn/bc.c` compiles cleanly on desktop).

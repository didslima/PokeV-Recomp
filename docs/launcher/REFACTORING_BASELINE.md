# PokeV-Recomp Launcher — Refactoring Baseline (Milestone 0)

> **Status:** Milestone 0 Reconnaissance Complete (Verified against source code, not documentation assumptions)  
> **Base Branch:** `main` (`origin/main` @ `1ce1a490`, release `v0.25.0` + PR #174)  
> **Working Branch:** `feat/launcher-redesign` (branched from `1ce1a490`)

---

## 1. Repository & Git Reconnaissance

| Item | Verified State |
|---|---|
| Remote `origin` | `https://github.com/didslima/PokeV-Recomp.git` |
| Upstream remotes | `lasrecomp` (`peiikai/LASRecomp`), `pokeza` (`Hexveil404/PokeZ-ARecomp`), `atterax` (`Atterax/PokeV-Recomp`) |
| Pre-analysis local `main` HEAD | `a675f325` (`v0.8.0` + 2 commits — **355 commits behind `origin/main`**) |
| Updated local `main` HEAD | `1ce1a490` (`Merge pull request #174 from didslima/feat/macos-dmg-release`, includes `v0.25.0`) |
| Feature branch created | `feat/launcher-redesign` @ `1ce1a490` (clean working tree) |
| Pre-existing local modifications | Safely preserved without data loss in **`stash@{0}`** (`On main: pre-launcher-refactor-backup-from-a675f325`) |

### Recorded Pre-Existing Local Modifications (Saved in `stash@{0}`)
Before fast-forwarding `main` from `a675f325` to `1ce1a490`, the working tree held early December 2026 work (Nextendo/BCAT/HD-pack prototypes, 23 modified tracked files + 35 untracked files; note that Nextendo Online was subsequently discontinued and removed in `origin/main` PR #150):
- **Modified tracked (23):** `.github/workflows/build-all.yml`, `Makefile`, `runtime/hle/fiber.c`, `runtime/ipc.c`, `runtime/ipc.h`, `runtime/kernel.c`, `runtime/main.c`, `runtime/nvn/vulkan/device.c`, `runtime/nvn/vulkan/textures.c`, `runtime/services/acc.c`, `runtime/services/am.c`, `runtime/services/fs.c`, `runtime/services/misc.c`, `runtime/settings.c`, `runtime/settings.h`, `runtime/ui/launcher.mm`, `runtime/ui/menu.mm`, `tools/linux/Containerfile`, `tools/linux/build_deps.sh`, `tools/za/dist.sh`, `tools/za/hd_native.c`, `tools/za/hd_pack.py`, `tools/za/trinity.py`.
- **Untracked (35):** `docs/BCAT_LOCAL_CACHE.md`, `docs/NEXTENDO_ONLINE_MULTIPLAYER_MILESTONE.md`, `docs/investigations/{CUTSCENE-TRANSITION-DISTORTION,NEXTENDO_BAAS_AUTH_BLOCKER,NEXTENDO_IMPLEMENTATION_PLAN,NEXTENDO_POST_V0100_HANDOFF,NEXTENDO_SESSION_FINDINGS}.md`, `runtime/services/{bcat,net_common,nextendo_auth,nextendo_experiment,nextendo_grpc_roots,nextendo_id_token,tls_peek}.{c,h}`, `runtime/services/{bsd,ldn,nifm,nsd,ntc,sfdnsres,ssl}.c`, `tools/{test_bcat.c,test_bcat.py,test_fiber.c,test_hd_pack.py,test_net_services.c,test_net_services.py,zahd.spec}`.

---

## 2. Current Technology Stack & File Inventory

### 2.1 UI Framework & Rendering Stack
- **Immediate-Mode UI:** Dear ImGui **v1.91.9** (`third_party/imgui/imgui.h:1`).
- **Windowing, Input, File Dialogs, PNG Loading:** **SDL3** (`3.4.16` Linux / `3.4.18` macOS / UCRT64 Windows), including `SDL_ShowOpenFolderDialog`, `SDL_ShowOpenFileDialog`, `SDL_ShowSaveFileDialog`, `SDL_EVENT_DROP_FILE`, `SDL_OpenURL`, `SDL_LoadPNG`, and SDL3 Gamepad API.
- **Graphics Backends:**
  - **Windows & Linux:** Vulkan 1.3 via `imgui_impl_vulkan.cpp` + `runtime/nvn/vulkan/imgui_glue.cpp` (`DescriptorPoolSize = 2048`, dynamic rendering with render-pass fallback) + `runtime/nvn/vulkan/device.c:2426-2461` (`ui_window_init`). Software-paced to display refresh rate in launcher (`launcher.mm:3174-3182`) because the swapchain uses Mailbox mode.
  - **macOS (Apple Silicon, experimental):** Metal via `imgui_impl_metal.mm` + `runtime/nvn/metal.m:1570-1600`.
- **Build Convention (`Makefile:55-59, 73, 95, 114, 247-253`):**
  - `UI_SRC := $(wildcard runtime/ui/*.mm) $(wildcard runtime/ui/*.cpp)` — flat glob, no subdirectories.
  - `.mm` files compile as **plain C++17** (`-x c++`) on Linux and Windows, and as Objective-C++ (`-fobjc-arc`) on macOS.
  - **`GAMELIB_ID` invariance (`Makefile:124-127`):** `GAMELIB_SRCS` hashes only generator scripts, `cpu.h`, `simd*.h`, `gamelib.h`, `hle_symbols.txt`, and `GENFLAGS`. **Nothing under `runtime/ui/`, `runtime/settings.*`, `runtime/paths.*`, or `runtime/main.c` affects `GAMELIB_ID`.**

### 2.2 Launcher-Related Source Files
| File | Lines | Role |
|---|---:|---|
| `runtime/ui/launcher.mm` | 5,380 | Monolithic launcher UI, event/render loop, setup/import/compile orchestration, saves, mods, cheats, HD textures, fonts, party PK9 parser, legacy dead updater, `--prepare` CLI |
| `runtime/ui/pokemon_tab.h` | 781 | Header-included directly into `launcher.mm:2874`; Pokémon tab UI & `zaimport --pokemon` worker |
| `runtime/ui/pokemon_data.h` | 342 | Pure C++17 JSON parser, data models, nature/EV/search helpers for Pokémon tab |
| `runtime/ui/menu.mm` / `menu.h` | 2,546 / 32 | In-game F1 overlay menu; **shared directly** into Launcher `TAB_SETTINGS` via `menu_tabs_draw()` (`menu.mm:2079`) |
| `runtime/ui/option_rows.mm` / `.h` | 404 / 87 | Reusable 2-pane settings row widgets + `ui_invisible_button` zero-size guard |
| `runtime/ui/controls_ui.mm` | 424 | Shared Controls tab + 2-pane `Configure inputs` subpage |
| `runtime/ui/updater.cpp` / `.h` | 2,201 / 151 | Decoupled async GitHub update checker, SHA-256 verifier, Markdown parser, Linux AppImage & Windows ZIP staging/recovery |
| `runtime/ui/win_zip.cpp` / `.h` | 854 / 35 | Hardened ZIP32/ZIP64 + DEFLATE extractor with traversal/bomb/user-data protections |
| `runtime/ui/cjk_font.mm` / `.h` | 101 / 22 | Dynamic `NotoSansSC-Medium.otf` glyph-range merger (`cjk_want` / `cjk_changed`) |
| `runtime/ui/pad_nav.mm` / `.h` | 48 / 20 | SDL3 gamepad-to-ImGui button mapping honoring `menu_confirm` & controller family labels |
| `runtime/ui/osk.mm` / `.h` | 191 / 27 | Controller on-screen keyboard modal (`ui_input_text`, `osk_draw`) |
| `runtime/ui_text.c` | 1,242 | FNV-1a lookup table mapping English `TR()`/`UI_TR()` strings to Simplified Chinese (`zh`) and Spanish (`es`); Portuguese is inline |
| `runtime/main.c` | 541 | Process entry point, CLI flags, guest VA reservation, launcher -> game boot -> in-place reboot loop |
| `runtime/settings.c` / `.h` | 679 / 243 | `Settings g_settings`, `larecomp.ini` load/save, GPU defaults & recommended profiles |
| `runtime/paths.c` / `.h`, `path_overlap.h` | 896 / 85 / 110 | Data root resolution, safe game-file deletion allowlist, crash-recoverable `rt_data_move()` |
| `runtime/gamebuild.c` / `.h`, `build_cache.cpp` / `.h` | 758 / 37 / 600+ / 39 | Pipelined `lasgen` + `zig cc`/`clang` builder with shared content-addressed `.o` cache |
| `runtime/game_identity.h`, `gamelib.c` / `.h`, `save_lock.c` / `.h` | 130 / 260 / 85 / 95 | Violet/Scarlet Build ID detection, slot/save isolation, `lasgame` loader, OS-level `.lock` guard |
| `runtime/diag.c` / `.h`, `crash_explain.c` | 288 / 100 / 160 | Crash diagnostics formatting & plain-language crash message box |
| `runtime/services/linkplay.c` / `.h`, `linkplay_settings.h` | 550 / 36 / 54 | Local/Internet Link Play (`linkplay.ini`, invites, UPnP status) |
| `runtime/hle/sv_battle_tower.c` / `.h`, `sv_nuzlocke.c` / `.h`, `fast_forward.c`, `framepace.c` | ~2,100 | Runtime backends for Battle Tower, Nuzlocke, Fast Forward, and 60 FPS pacing |
| `tools/zaimport/*.cs` | ~1,850 | .NET 10 CLI tool (`LibHac 0.19.0`, `PKHeX.Core 26.12.2`, `ZstdSharp.Port 0.9.0`) for XCI/NSP/NUP import, `--cheat`, and `--pokemon` |
| `tools/win_updater_helper.cpp` | 672 | Standalone Win32 process (zero DLL deps) for atomic Windows update apply & `--recover` |
| Legacy Link's Awakening UI (`runtime/ui/`) | ~4,950 | 14 files (`tracker_overlay.mm`, `rando_tab.mm`, `inventory_overlay.mm`, `save_editor.mm`, `warp_tab.mm`, `chaos_overlay.mm`, `race_overlay.mm`, `pickup_flyin.mm`, `triforce_icons.mm`, `difficulty.mm`, `spoiler_view.mm`, `cheats.mm`, `shader_tour.mm`, `pets_ui.mm`) — compiled & linked, gated off for SV (`g_game_is_la == 0`), though 6 overlays are still polled per frame in `menu_render`. |

---

## 3. Application Entry Points & Lifecycle

1. **Constructor (`runtime/main.c:136-154`):** `reserve_guest_space()` claims `[GUEST_LO, GUEST_HI]` before `main()`; re-execs up to 20 times on collision.
2. **CLI Parsing (`runtime/main.c:385-471`):**
   - `--play` (skip launcher), `--prepare` (headless RecompLauncher import+build via `launcher_prepare()`), `--game <path>`, `--update <path>`, `--dlc <path>` (up to 32), `--keys <path>`, `--title-keys <path>`, `--game-slot <violet|scarlet>`, `--data <dir>` (sets `LARECOMP_DATA_ROOT`), `<positional game root>`.
   - Env overrides: `LARECOMP_DATA_ROOT`, `RECOMPLAUNCHER_DATA`, `LARECOMP_NO_LAUNCHER`, `LARECOMP_FORCE_LAUNCHER`, `LARECOMP_GAME`, `LARECOMP_SAVE_DIR`, `LARECOMP_SETTINGS`, `RECOMPLAUNCHER_MODE=bigpicture`, `LARECOMP_UPDATE_PRERELEASE=1`, `LARECOMP_LAUNCHER_SHOT/CLICK/PAD/FONT`.
3. **Data Root & Working Directory (`runtime/paths.c:352-411`):**
   - Precedence: (1) `LARECOMP_DATA_ROOT` / `RECOMPLAUNCHER_DATA`, (2) dev mode if CWD has `extracted/`, (3) `<default_home>/data_root.txt`, (4) platform default: Linux `$XDG_DATA_HOME/pokev-recomp` (`~/.local/share/pokev-recomp`), Windows `<exe_dir>` (portable), macOS `~/Library/Application Support/io.github.didslima.pokev-recomp`.
   - Calls `chdir(data_root)` so all runtime modules use relative paths (`extracted/`, `games/violet/`, `games/scarlet/`, `save/`, `save/scarlet/`, `mods/`, `cache/`, `logs/`, `fonts/`, `textures/`, `screenshots/`).
4. **Main Loop (`runtime/main.c:525-540`):**
   - `launcher_run(active_root, sizeof active_root)` -> `boot(active_root)` -> `ui_run()` -> `teardown()`.
   - Returning to Start Screen (`RT_REBOOT_TITLE`) re-enters `launcher_run()` inside the same process without exiting.
5. **RecompLauncher Integration (`recomplauncher.json`):**
   - Invokes `PokeV-Recomp.exe` / `AppRun` with `--prepare` and `LARECOMP_DATA_ROOT={data}`, checks `{data}/extracted/exefs/main`, starts with `--play`, exposes 17 `larecomp.ini` settings. Note: `updater_is_suppressed_by_launcher()` automatically suppresses the built-in update checker under RecompLauncher.

---

## 4. Existing Navigation & Screen Map

### Persistent Shell (`launcher.mm:3232-3332, 4578-5016`)
- **Top Bar (`64u`):** Stale procedural `'A'` emblem (leftover from Legends: Arceus!) + `"POKEV-RECOMP v0.25.0"`, **8 flat tabs** (`Play`, `Mods`, `Saves`, `Pokémon`, `Cheats`, `Settings`, `Files`, `About`), and right-aligned language pill (`PT | EN | ES | 中文`).
- **Bottom Status Bar (`48u`):** Colored status dot + transient message on left; active `updater.cpp` status link + `"Updated to version X"` / `"Update interrupted"` notice on right; plus dead legacy Windows updater progress bar (`4607-4640`).
- **14 Modals / Popups / Overlays:** `##videorec`, `##aspect`, `##units`, `##menutip` (first-play onboarding chain), `##rmmod`, `##restore_q`, `##list` (Pokémon searchable dropdown), `##delfiles_tab`, `##hdmake_q`, `##hddel_q`, `##updnotes` (Markdown release notes + download/install), `##updconfirm_install`, `##osk` (controller keyboard), and font debug overlay.

---

## 5. Complete Feature Inventory & Feature-to-Component Mapping

Every existing feature verified in source code is cataloged below. **No feature may be silently dropped during redesign.**

### 5.1 Game Management
| Feature | Current Implementation | Frontend Components | Backend Interfaces | Config / Persistence | Existing Tests | Runtime Dependencies |
|---|---|---|---|---|---|---|
| **Scarlet / Violet Selection** | `g_settings.active_game` + `game_identity_active_slot()` | 5 copy-pasted segmented switchers (`Play`, `Saves`, `Pokémon`, `Cheats`, `Files`) | `game_identity.h`, `paths.h` | `larecomp.ini` (`active_game`), `--game-slot`, `LARECOMP_GAME` | `test_scarlet_support.py`, `test_multi_game_shared_build.py`, `test_global_settings_shared_mods.py` | `main.c` passes active root to `boot()`; `fs_set_game_slot()` |
| **Installation & Version Detection** | Reads NSO build ID at `exefs/main` offset `0x40`; rejects foreign recomps (LA/PLA/ZA) by name | `Play` status chips & setup prompt; `Files` game card | `game_identity_supported()`, `rt_game_files_foreign()`, `gamelib_present()` | `<game_dir>/exefs/main`, `romfs.bin` or `romfs/`, `recomp_state.ini`, `lasgame.*.id` | `test_game_identity.py`, `test_scarlet_support.py` | `game_version_select()` in `boot()` |
| **Game Setup / Import** | `.nup` (keyless), `.xci`/`.nsp` + auto-discovered `prod.keys`/`title.keys` (via `zaimport`), or extracted `exefs`+`romfs` copy (`romfs_copy_tree`); drag-and-drop & folder picker; headless `--prepare` | `Play` setup sub-view (`3432-3499`), error alert banner | `extract_thread`, `zaimport`, `romfs_build.c`, `path_overlap.h`, `launcher_prepare()` | Writes `<game_dir>/{exefs,romfs.bin,aoc}`, `.dlc_stamp` | `test_zaimport_nup.py`, `test_recomplauncher.py` | Required for `boot()` |
| **Recompilation & Shared Cache** | `lasgen` -> `zig cc`/`clang` -> `lasgame.{dll,so,dylib}`; ~99.9% `.o` reuse in `cache/objects/` | `Play` busy progress view (3-step checklist), `Play` "Recompile game" *(currently broken!)*, `Files` "Clear build cache" | `gamebuild_run()`, `build_cache_*()`, `gamebuild_set_shared_cache()` | `<game_dir>/.gamebuild/`, `cache/objects/<env_hash>/`, `recomp_state.ini` | `test_gamebuild_resume.py`, `test_multi_game_shared_build.py` | `gamelib_load()` loads `lasgame.*` matching `GAMELIB_ID` |
| **DLC Detection** | Checks `<game_dir>/aoc/` existence on `Play`; counts `*.bin` files on `Files`; `--aoc-only` updates in `--prepare` | `Play` `"Version 4.0.0 + DLC"` chip; `Files` DLC count row | `zaimport`, `launcher_prepare()` | `<game_dir>/aoc/<titleid>.bin` (and fallback `aoc/`) | `test_recomplauncher.py` | `runtime/services/fs.c` mounts AOC images |
| **Game Launching & Onboarding** | Chains `##videorec`, `##aspect`, `##units`, `##menutip`; blocks on `updater_is_recovery_blocked()`; runs `xbox_layout_before_play()` & pauses `zahd` | `Play` primary CTA + 4 onboarding modals | `launcher_run()` returns -> `main.c` `boot()`; `updater_is_recovery_blocked()` | `larecomp.ini` (`video_rec`, `aspect_asked`, `units_asked`, `menu_tip_seen`) | `test_updater.py`, `test_xbox_attack_launcher.py` | Hands SDL window + GPU device to `ui_run()` |
| **Game Files / Fonts / Data Dir** | Per-game size/delete (`rt_remove_game_files`), Nintendo Switch font import/revert, `rt_data_move()` backend (not exposed in UI yet) | `Files` tab (left: game files; right top: Shared Game Font) | `paths.c` (`rt_remove_game_files`, `rt_game_files_size`, `rt_data_move`) | `<game_dir>/`, `fonts/`, `data_root.txt` | `test_data_dir.py`, `test_delete_guard.py`, `test_data_move.py` | `fs.c` & font engine read `fonts/` |

### 5.2 Pokémon & Save Management
| Feature | Current Implementation | Frontend Components | Backend Interfaces | Config / Persistence | Existing Tests | Runtime Dependencies |
|---|---|---|---|---|---|---|
| **Play Party Display ("Your Team")** | Pure C++ Gen 9 SCBlock/PK9 reader + `zaprompts --party-icons` sprite extraction + `species_map.txt` + Poké Ball fallback | `Play` right-side team panel (`party_panel()`, 6 cards) | Direct `save_0/main` read + `zaprompts` + Metal/Vulkan texture upload | Read-only `<save_root>/save_0/main`, `cache/party_icons/` | `test_team_isolation.py` | None (pure read-only) |
| **PC Boxes & Pokémon Editor (PKHeX)** | Detached `pk_thread` calling `zaimport --pokemon` (`--catalog`, `--list`, debounced 350 ms `--check`, transactional `--apply`); multi-mon dirty map, search + Shiny/Illegal filters, legality issues, Egg/Locked guards | `Pokémon` tab (`pokemon_tab.h` + `pokemon_data.h`), `##list` picker popup | `zaimport --pokemon` (`PokemonEditEngine.cs`, `PKHeX.Core 26.12.2`), `SaveEditGuard`, `cheat_backup_save` | `<save_root>/save_0/main`, `<save_root>/backup-*`, `.pokemon-edits.json` | `test_pokemon_tab.py`, `test_pokemon_editor.py`, `test_edit_lock.py` | Exclusive `save_lock_edit()` refuses edit while game runs |
| **Saves Management & Backups** | Independent Violet (`save/`) vs Scarlet (`save/scarlet/`) slot selector; inspect, import (folder/zip/drag-drop), export (`.zip` via `tar`), restore backup with automatic pre-backup of current save | `Saves` tab (`3774-3909`), `##restore_q` confirm modal | `SaveEditGuard`, `system_tar()`, `copy_save_tree()`, `reveal_folder()` | `save/save_0`, `save/scarlet/save_0`, `backup-YYYYMMDD-HHMMSS/` (carries `nuzlocke.txt`) | `test_edit_lock.py`, `test_save.py`, `test_scarlet_support.py` | `fs_set_save_root()` & `save_lock_game()` in `boot()` |

### 5.3 Gameplay Configuration
| Feature | Current Implementation | Frontend Components | Backend Interfaces | Config / Persistence | Existing Tests | Runtime Dependencies |
|---|---|---|---|---|---|---|
| **Graphics & Video Settings** | Aspect, Fullscreen, Resolution, Upscaler (FSR1/XeSS/MetalFX), SMAA, TAA (FSR2/DLAA), Sharpening, Shadows, GTAO, SSGI, Water (SSR/SSPR/Planar/Depth/Caustics/Vivid), World/NPC/Pokémon detail, Distance blur, Bloom, HDR, Aniso16, HD Textures toggle, 8 GPU Compatibility flags | Embedded in `Settings > Video` via `menu_tabs_draw()` (`menu.mm:472-1067`) | `settings.h`/`settings.c`, `option_rows.mm` | `larecomp.ini` (global) | `test_settings.py`, `test_global_settings_shared_mods.py` | Read live by Vulkan/Metal renderers & `npc_detail.c` |
| **Performance, Frame Pacing & Fast Forward** | 30/60 FPS, Drop-to-30 lock, FIFO/Mailbox pacing, Game DRS *(currently hidden pre-launch by bug!)*, Operation Mode *(hidden pre-launch by bug!)*, Show FPS, Fast Forward 2x/3x + Hold/Toggle per device, Recommended GPU profile | `Settings > Video`, `Settings > Game`, `##videorec` onboarding modal; F10 perf overlay in-game | `settings.c`, `framepace.c`, `fast_forward.c`, `perfmon.c` | `larecomp.ini` (global) | `test_settings.py`, `test_fast_forward.py`, `test_pace.py` | Read by `framepace.c`, `fast_forward.c`, `device.c` |
| **Audio Settings** | Master Volume (0–200%), Room Reverb, Movie Audio | `Settings > Audio` (`menu.mm:1128-1142`) | `settings.h`/`settings.c` | `larecomp.ini` (global) | `test_settings.py` | Audio service (`audren`/`movie`) |
| **Controls & Input Configuration** | Device selector, 5 binding categories (Buttons/Triggers/Sticks/D-pad/Fast forward), background input, rumble+intensity, button icons, battle moves by position, Xbox attack layout, menu confirm convention, stick deadzone/axis snap, mouse camera + 5 mouse buttons | `Settings > Controls` (`controls_ui.mm`) + `pad_nav.mm` + `osk.mm` | `input_bind.h`, `bindings.c`, `input.c`, `zaprompts` | `larecomp.ini` (`bind_*`, input keys), `textures/prompts/`, `mods/_XboxAttackLayout/` | `test_xbox_attack_launcher.py`, `test_settings.py` | `input.c`, `texpatch.c`, `fs.c` |
| **Game Language & Pokédex Units** | Game text language (Auto + 11 languages), Pokédex Imperial/Metric override (pre-launch only; triggers `zaprompts --zukan-units`) | `Settings > Game` (`menu.mm:1338-1365`), `##units` modal | `settings.c`, `zukan_units_kick()` | `larecomp.ini` (`language`, `units`, `units_asked`), `cache/zukan_units/` | `test_settings.py`, `test_sv_zukan_units.py` | `am.c`/`hid_set.c`, `fs.c` |

### 5.4 Additional Features
| Feature | Current Implementation | Frontend Components | Backend Interfaces | Config / Persistence | Existing Tests | Runtime Dependencies |
|---|---|---|---|---|---|---|
| **Cheats (Offline PKHeX + Runtime + In-Game)** | 11 quantity item cheats + Shiny Charm save toggle (Pokédex-locked) via `zaimport --cheat`; 2 persistent runtime toggles (`Higher Shiny Rate`, `Tera Raid Shiny` -> `raid_tables_kick()`); 1 volatile in-game toggle (`Trade Evo -> Level Evo` in F1 only) | `Cheats` tab (`3917-4197`); F1 `Cheats` tab (`menu.mm:1405-1417`) | `SaveCheatEngine.cs`, `SaveEditGuard`, `cheat_backup_save`, `zaprompts --raid-tables`, `sv_shiny_rate.c`, `sv_tera_raid_shiny.c` | `<save_root>/save_0/main`, `backup-*`, `larecomp.ini` (`sv_higher_shiny_rate`, `sv_tera_raid_shiny`) | `test_cheats.py`, `test_sv_shiny_rate.c`, `test_sv_tera_raid_shiny.c`, `test_sv_trade_evo.py` | Exclusive lock on save edit; runtime hooks read `g_settings` |
| **Battle Tower** | Academy Ace Tournament endgame overhaul (400 sets, UU/OU/Ubers/AG); toggle, difficulty, W/L record, streak, last loss, reset stats; background `zaprompts --battle-tower` | `Settings > Battle Tower` (`menu.mm:1731-1823`); hidden kick on `Play` (`3566`) | `sv_battle_tower.{h,c}`, `battle_tower_kick()` | `larecomp.ini` (`battle_tower*`), `battle_tower.ini`, `battle_tower_teams.txt`, `cache/battle_tower/<slot>/` | `test_sv_battle_tower.py`, `test_sv_battle_tower_c.py` | Patches trainer tables on boot; exempts Nuzlocke faints |
| **Nuzlocke Mode** | Opt-in in-game on new adventure; tracks deaths, areas, dupes families, level cap, watermark toggle | **In-game F1 only** (`menu.mm:1826-1896`, `prologue_draw`, `nuzlocke_draw`, watermark) — absent from launcher | `sv_nuzlocke.{h,c}`, `sv_nuzlocke_mark.c` | `<save_root>/save_0/nuzlocke.txt` (copied in save backups), `larecomp.ini` (`nuzlocke_watermark`) | `test_sv_nuzlocke.py`, `test_sv_nuzlocke_mark.py`, `test_sv_prologue.py` | Hooks HP/EXP stores, disables LDN & revives |
| **Mods Management** | Shared `mods/<name>/romfs` library; priority ordering, global + per-game Violet/Scarlet toggles, archive/folder/drag-drop install (rejects `exefs` code mods), delete confirm, PKG Traduções PT-BR card | `Mods` tab (`3609-3771`), `##rmmod` confirm | `mods_reload/store`, `mod_install_thread`, `system_tar()` | `larecomp.ini` (`mods_order`, `mods_off`, `mods_violet_off`, `mods_scarlet_off`) | `test_global_settings_shared_mods.py` | `runtime/services/fs.c` layers enabled mods on boot |
| **HD Textures (`zahd`)** | Windows-packaged Real-ESRGAN + `texconv` + `ooz` pack generator (source-checkout compatible on Linux); hash/space checks, progress/ETA, pause/resume/delete | `Files` right-bottom panel (`4361-4539`), `##hdmake_q`, `##hddel_q` | `zahd` subprocess, `hd_pack_check()` (`hd_read.h`) | `textures/hd/`, `textures/hd.{progress,status,wanted,log}`, `larecomp.ini` (`tex_hd`) | `test_hd_pack.py`, `test_hd_read.py`, `test_tex_hash.py` | `vulkan/textures.c` swaps hashed `.dds` when `tex_hd` on |
| **Link Play (Beta)** | Peer-to-peer Union Circle / Trade / Battle over `nn::ldn` + `pokopia-coop`; toggle, host invite (`PKV-...`), UPnP router status, regenerate invite, join invite paste, LAN address | `Settings > Link Play` (`menu.mm:1218-1335`) | `linkplay_settings.h`, `linkplay.c`, `upnp.c` | `linkplay.ini`, `linkplay-uid.txt` | `test_net_services.py`, `test_link_battle_exp.py` | Initialized once per process via `linkplay_node()` |
| **Update Management** | Async GitHub release check (stable / `LARECOMP_UPDATE_PRERELEASE=1`), Markdown release notes, download+cancel, SHA-256 verification, atomic Linux AppImage & Windows ZIP apply+relaunch, interrupted Windows recovery | Bottom status bar + `##updnotes` + `##updconfirm_install` + `Play` recovery blocker banner | `updater.{h,cpp}`, `win_zip.{h,cpp}`, `tools/win_updater_helper.cpp` | `cache/_updated.txt`, `.PokeV-Recomp.update*` markers | `test_updater.py` (1,357 lines, full E2E on Linux & Windows) | Blocks `Play` when `recovery_blocked`; suppressed under RecompLauncher |
| **Diagnostics, Logs & Crash Reporting** | Rotating `lasrecomp.log` (5 backups) + Windows `logs/play.log` (20 session archives); `diag.c` guest/host trace; `crash_explain.c` plain-language modal; 2 hang watches | `About` `"Open the logs folder"` button (`4571`); inline error banners | `diag.{h,c}`, `crash_explain.c`, `reveal_folder("logs")` | `lasrecomp.log`, `logs/play.log`, `logs/sessions/` | `test_diag.py`, `test_lua_abort_message.py`, `test_hang_watch.py` | Crash handlers & hang watchdogs active in runtime |
| **Localization (i18n)** | 4 UI languages (`EN`, `PT`, `ES`, `ZH`) + `Auto`; live switching + automatic CJK font atlas rebuild + PKHeX catalog language reload | Top-right `PT \| EN \| ES \| 中文` switch (`3287-3311`) | `ui_tr()` (`runtime/ui_text.c`), `cjk_font.mm`, `settings_ui_language()` | `larecomp.ini` (`launcher_language`) | `test_ui_text.py` (strict 100% parity & glyph check) | Shared with F1 menu (`menu.mm` rebuilds atlas on change) |

---

## 6. External Dependencies

- **Linked into `PokeV-Recomp`:** SDL3 (shared), FFmpeg 9.0.2 LGPL (`avformat`/`avcodec`/`avutil`/`swscale`, shared), `libopus.a` (static), system Vulkan loader / macOS Metal+AppKit frameworks, `shaderc_shared` (Linux/Win), VMA headers (Linux/Win), OpenSSL (Linux/Win when detected; `HAVE_OPENSSL=0` on macOS DMG), `third_party/imgui` (v1.91.9), `third_party/pokopia-coop`, `third_party/smaa`, `third_party/fsr2`.
- **Dynamically Loaded:** `libxess.dll` / `libxell.dll` (Intel XeSS SDK 3.0.2, Windows).
- **Bundled Child Processes:** `zaimport` (.NET 10 self-contained + LibHac + PKHeX.Core + ZstdSharp), `lasgen` (PyInstaller + capstone/unicorn/lz4), `zaprompts` (PyInstaller + Pillow/numpy/fonttools/cffsubr/texture2ddecoder + `ooz` GPLv3), `zahd` (Windows only: PyInstaller + `ooz` + `hd_native` + Real-ESRGAN + `texconv`), `zig 0.17.0` (`zig-slim` on Windows), `PokeV-Recomp-updater.exe` (Windows only, static Win32), system `curl` and `tar`/`bsdtar`.
- **Bundled UI Fonts (`third_party/fonts/`):** `Baloo2-SemiBold.ttf` (OFL), `DejaVuSans.ttf` & `DejaVuSans-Bold.ttf` (DejaVu), `BIZUDPGothic-Regular.ttf` (OFL), `NotoSansSC-Medium.otf` (OFL).

---

## 7. Technical Limitations, Verified Bugs & Architectural Debt

### 7.1 Architectural & Maintainability Debt
1. **5,380-line God File (`runtime/ui/launcher.mm`)**: Mixes SDL/Vulkan/Metal render loops, 60+ global variables, direct `std::filesystem`/`fopen`/`plat_spawn` backend logic, Gen 9 binary save decryption, 12 procedural icons, custom `ImDrawList` widgets, 8 tabs, 14 modals, and headless `--prepare` CLI in a single translation unit.
2. **Mid-file Header Coupling (`launcher.mm:2874`)**: `#include "pokemon_tab.h"` relies directly on `launcher.mm`'s `static` globals and draw helpers, making independent compilation and testing impossible.
3. **Dead / Legacy Code**:
   - Legacy Windows `curl.exe`/`tar.exe` updater (`launcher.mm:120-266, 4584-4643`) is unreachable alongside `updater.cpp`.
   - 14 Link's Awakening UI files (~4,950 lines) are still compiled, linked, and (for 6 overlays) polled every frame in `menu_render`.
   - Stale branding: procedural `'A'` logo (`launcher.mm:2015`, `menu.mm:2477`), `"PokeV-Recomp v0.0.28"` in `menu.mm:2146`, `"PokeL-ARecomp"` in `menu.mm:1153`, `"needs version 1.1.1"` in `crash_explain.c:98`.
4. **Copy-Pasted UI & Infrastructure**:
   - Violet/Scarlet switcher duplicated **5 times** with divergent keyboard/gamepad accessibility.
   - Confirmation modal boilerplate duplicated **6 times**.
   - `zaprompts` background asset kickers duplicated **4 times**.
   - `zaimport` subprocess + log-tail parsing duplicated **4 times**.
   - Dual styling systems (`launcher.mm` 720p `ImDrawList` vs `menu.mm` 1080p `style_init()` + `option_rows.mm` hardcoded `kGold`), causing jarring visual discontinuity when entering `Settings`.

### 7.2 Confirmed Bugs & Concurrency / Performance Hazards
| Severity | Issue | Exact Evidence |
|---|---|---|
| **High (Functional Bug)** | **Permanent Cheats tab lockout after setup**: `cheat_refresh_shiny()` & `cheats_apply()` check `!g_job.empty()` instead of `g_busy`; `extract_thread` leaves `g_job = "Game files ready."` permanently. | `launcher.mm:1025, 1801-1806, 1831-1834` |
| **High (Functional Bug)** | **Broken "Recompile game" button**: omits `g_busy = true` and sets `g_src = g_root`, bypassing the rebuild fast path and failing with `FAIL_NOT_FOUND` while racing on `g_root`. | `launcher.mm:942, 995, 3550-3562` |
| **High (Functional Bug)** | **Build cancellation unreachable**: `g_cancel_build` is plumbed into `gamebuild_run()`, but no Cancel button exists in the busy UI and nothing ever sets it `true`. | `launcher.mm:861, 3387-3431` |
| **High (Platform Bug)** | **Windows font import broken**: `src.find_last_of('/')` ignores Windows `\` separators, rejecting every selected font file. | `launcher.mm:1241` |
| **High (UI Freeze)** | **Synchronous blocking I/O & child processes on UI thread**: `cheats_apply()`, `cheat_refresh_shiny()`, `import_save()`, `save_restore()`, `save_export()`, `plat_remove_tree("textures/hd")` (~18k files / 30 GB!), `rt_remove_game_files()`, `build_cache_clear()`, `xbox_layout_before_play()`. | `launcher.mm:3724, 3775-3776, 3891, 4020, 4086, 4122, 4296, 4315, 4525, 5068` |
| **High (Perf)** | **Per-frame recursive disk walks at 60–240 Hz**: `TAB_FILES` calls `rt_game_files_size()` (full recursive walk of multi-GB game dir) + 10+ `stat`/file reads every frame; `TAB_PLAY` and `TAB_CHEATS` call `tree_stat()` & `check_game_files()` every frame. | `launcher.mm:3347, 3512-3515, 3955-3958, 4263-4380` |
| **High (Memory/GPU Leak)** | **GPU texture & Vulkan descriptor leak**: `g_party_icons.clear()` drops handles without destroying `MTLTexture` (`__bridge_retained`) or Vulkan `VkImage`/descriptor sets (pool capped at 2048). | `launcher.mm:2765, 2832`; `pokemon_tab.h:679`; `imgui_glue.cpp:26, 65-96` |
| **High (Data Race)** | **Unsynchronized cross-thread state**: `g_fail`/`g_fail_detail` (`std::string`), `g_copy_skipped`, `g_import_mode` written by `extract_thread` and read on UI thread without `g_lock` or atomics. | `launcher.mm:353-354, 395, 580, 863, 3490-3497` |
| **Medium (Accessibility)** | **Keyboard/gamepad unreachable controls**: 4 of 5 Violet/Scarlet switchers, Cheat category pills, and Release Notes links omit `ImGuiButtonFlags_EnableNav`; Cheats search & inline qty inputs bypass `ui_input_text()` (no OSK); `##updconfirm_install` ignores gamepad Back. | `launcher.mm:3360, 3799, 3937, 3979, 3996, 4150, 4247, 4834, 4985` |
| **Medium (Settings Quirk)** | **`Dynamic resolution` & `Game mode` hidden pre-launch**: gated on `if (g_za_frame_hook)` instead of `if (!in_game \|\| g_za_frame_hook)` even though `Game mode` applies on next start. | `menu.mm:582-609` |
| **Medium (UTF-8 Bug)** | **Multi-byte UTF-8 truncation**: `m.name.substr(0, 2)` splits non-ASCII mod names in the 2-char badge. | `launcher.mm:3674` |
| **Medium (macOS)** | `metal.m:1588` applies `g_settings.fullscreen` immediately during launcher startup (unlike Vulkan `device.c:2452`). | `runtime/nvn/metal.m:1588` |

### 7.3 Runtime-Side Gaps Discovered (Out of Scope for Pure Launcher Refactor — Tracked Separately)
To honor the rule *"Do not change game runtime behavior as part of launcher refactoring unless absolutely necessary and explicitly justified"*, the following backend/runtime defects uncovered during reconnaissance are documented here for separate, targeted runtime PRs (and guarded around cleanly in the launcher where needed):
1. **In-place reboot game-switching hazards**: `g_romfs_dir` (`main.c:265`), `gamelib_load()` (`gamelib.c:197`), `settings_load()` (`settings.c:278`), `linkplay.c` (`g_built`, hardcoded `extracted/` LCID), `sv_battle_tower.c` (`state`/pointers, global `battle_tower.ini`), and `framepace.c` are one-shot or lack `RT_ON_RESET`. *(Launcher mitigation: when switching Scarlet <-> Violet after returning to Title Screen from a running game, either restart the process cleanly via `rt_paths_restart()` or warn/handle safely until runtime reboot fixes land.)*
2. **Non-atomic `settings_save()` (`settings.c:474`)**: writes directly with `fopen(..., "w")` without temp-file + rename (low-risk, high-value fix that can be evaluated carefully with existing `test_settings.py`).
3. **Incomplete `DATA_ENTRIES[]` in `rt_data_move()` (`paths.c:159`)**: omits `mods/`, `screenshots/`, `aoc/`, `textures/`, `linkplay.ini`, `battle_tower.ini`. *(Do NOT expose `rt_data_move` in UI until `paths.c` covers all user data!)*
4. **Windows narrow ANSI calls** in `paths.c`, `gamelib.c` (`LoadLibraryA`), `gamebuild.c`, and `updater.cpp`.
5. **Protected user-data list gaps** in Windows updater (`games/`, `logs/`, `linkplay.ini`, `battle_tower.ini`) — note `LOCAL_IMPLEMENTATION_GUIDELINES.md` explicitly excludes retroactively reopening PR #63 unless requested.
6. **Latent ungated LA call** in `menu.mm:116` (`save_editor_on_open()` without `g_game_is_la` guard).

---

## 8. Migration Risks & Guardrails

### 8.1 CRITICAL RISK: Direct Source-Text Parsing by 15+ Tests & Build Scripts
Moving or refactoring code out of `runtime/ui/launcher.mm` and `runtime/ui/pokemon_tab.h` will **immediately break CI and release builds** unless updated in lockstep:

1. **Release Version Extraction (5 scripts):** `Makefile:292`, `tools/za/dist-linux.sh:20`, `tools/za/dist-macos.sh:68`, `tools/bundle_macos.sh:18`, `tools/linux/package.sh:18` run `sed` on `#define LARECOMP_VERSION "..."` in `runtime/ui/launcher.mm`. **Mitigation:** Keep `#define LARECOMP_VERSION` in `runtime/ui/launcher.mm` (thin entry facade) OR update all 5 scripts atomically in one commit. Keeping it in `launcher.mm` during Milestones 1–3 guarantees zero packaging breakage.
2. **CI Source-Slicing & Grepping Tests (10 CI tests + 3 local tests):**
   - `tools/test_ui_text.py` (CI all): scans all files in `runtime/ui/` for `TR()`/`UI_TR()`, enforces **zero orphaned entries** in `runtime/ui_text.c` and **100% NotoSansSC glyph coverage**, AND specifically regexes `static const char *const en[] = {...};` and `CHEAT_CAT_*` in `launcher.mm`.
   - `tools/test_cheats.py` (CI Linux): greps ~40 literal strings in `launcher.mm` AND **extracts & compiles** `cheat_parse_clamp_qty`, `CheatToggleState`, `cheat_parse_state` directly from `launcher.mm`.
   - `tools/test_pokemon_tab.py` (CI all): slices `pk_thread`..`pk_start` and `pk_editor`..`pokemon_page` in `pokemon_tab.h` (for lock/backup/apply ordering & duplicate ImGui ID checks) and greps `launcher.mm`.
   - `tools/test_edit_lock.py` (CI all): slices `import_save`, `save_restore`, `cheats_apply` in `launcher.mm` to assert `SaveEditGuard` ordering.
   - `tools/test_game_identity.py` (CI all), `tools/test_recomplauncher.py` (CI all), `tools/test_hd_pack.py` (CI all), `tools/test_scarlet_support.py` (CI Linux): assert exact symbol/function/array strings in `launcher.mm`.
   - `tools/test_sv_nuzlocke_mark.py` & `tools/test_sv_trade_evo.py` (CI Linux): grep `menu.mm`.
   - `tools/test_team_isolation.py`, `tools/test_global_settings_shared_mods.py`, `tools/test_xbox_attack_launcher.py` (local): slice C++ functions (`PartyMon`..`party_icon`, `PROMPTS_VERSION`..) directly out of `launcher.mm`.
   - **Mitigation Strategy:** As each domain module is extracted (e.g., `domain/cheats.h`, `domain/party_reader.h`, `domain/prompts.h`, `app/save_workflow.cpp`), **upgrade the corresponding test in the same milestone** from fragile source-slicing to compiling against the real header/unit directly (while preserving 100% of its behavioral assertions) and update `test_ui_text.py` to scan `runtime/ui/launcher/**/*` recursively.

### 8.2 Other High-Impact Migration Risks
- **Save & User Data Protection:** Every save-mutating workflow (Import, Restore, Cheats Apply, Pokémon Editor Apply) MUST preserve the strict invariant: `SaveEditGuard` (exclusive OS lock) -> verify save unchanged -> create timestamped `backup-YYYYMMDD-HHMMSS` -> mutate/atomic write -> verify exit 0 -> release lock -> show success. Never show success before backend returns verified `ok`.
- **Scarlet / Violet Isolation:** Never mix `save/` (`save/save_0`) and `save/scarlet/` (`save/scarlet/save_0`), or `extracted/`/`games/violet/` and `games/scarlet/`. Every save-targeting action must display an unmistakable game-slot badge.
- **`GAMELIB_ID` Stability:** Never modify any file listed in `GAMELIB_SRCS` (`Makefile:124-126`). Verify `GAMELIB_ID` hash is byte-for-byte identical before and after every milestone.
- **Cross-Platform Compilation & Packaging:** `Makefile` uses `-x c++` on Linux/Windows and `-fobjc-arc` on macOS. Keep all new launcher modules pure portable C++17 (`.cpp`/`.h`), isolating macOS Objective-C++/Metal calls exclusively to a single thin platform host adapter (`runtime/ui/launcher/infra/render_host.mm`). Verify Linux AppImage (`glibc 2.35+`), Windows UCRT64 portable ZIP, and macOS Apple Silicon compilation in CI.
- **Localization Regression:** Any reworded or newly added UI copy must be synchronized across EN, PT, ES, and ZH in `runtime/ui_text.c` (with verified `NotoSansSC` glyphs and matching `%s`/`%d` specifiers) and pass `python3 tools/test_ui_text.py`.

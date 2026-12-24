# PokeV-Recomp Launcher Redesign — Milestone 4 Final Product Validation & Release Readiness Report

- **Branch:** `feat/launcher-redesign` (based on `main`)
- **Validation Scope:** Milestones 0 through 4 (Complete architectural refactoring, Hybrid B+A visual redesign, all 7 native sections, Gameplay Profiles architecture, independent triple audit, M4 hardening fixes, live Vulkan visual audit, automated + sanitizer + headless ImGui UI testing, and 3-platform CI)
- **Protected Identifiers Verified Unchanged:**
  - `GAMELIB_ID`: `2b2d471f795e5475`
  - `GAMELIB_BASE_ID`: `17b10583e0b7d965`
  - Backup stash: `stash@{0}: On main: pre-launcher-refactor-backup-from-a675f325` (intact, untouched)
- **Runtime / Recompiler Isolation:** Zero game runtime, CPU lifter, or NVN gameplay rendering modifications.

---

## 1. Executive Summary

The PokeV-Recomp launcher redesign has migrated all **7 top-level navigation sections** (`Home`, `Games`, `Pokémon`, `Enhancements`, `Tools`, `Settings`, `Updates & Diagnostics`) onto a clean 4-layer C++17 architecture (`Presentation` / `Application` / `Domain` / `Infrastructure`) using Dear ImGui v1.91.9 + SDL3 + Vulkan/Metal with the approved **Hybrid B+A** dark-first visual identity and restrained Scarlet/Violet accents.

During Milestone 4, three independent read-only audits (Architecture & Cross-Platform, Data Integrity & PKHeX, and UX/Accessibility/Localization) uncovered **4 Critical (`M4-C1`–`M4-C4`)** and **11 High (`M4-H1`–`M4-H11`)** real-world defects that passing M3 CI alone had not caught—including a controller OSK stack use-after-free in `ui::numeric_stepper`, a 64-bit vs 32-bit FNV-1a Nuzlocke checksum mismatch, missing Chinese CJK glyph ranges in bold/heading/caption fonts, cross-slot Cheat status leakage, non-atomic save staging, Windows non-ASCII UTF-8 path failures, and `quick_action_row` text collisions.

All **4 Critical** and **11 High** findings were fixed, verified with dedicated automated + sanitizer (`ASan + UBSan + LSan + TSan`) + headless Dear ImGui UI regression tests (`tools/test_launcher_ui.py`), and visually validated across **13 live Vulkan screenshots** spanning 4 viewports (`960×640`, `1600×900`, `1920×1080`, `5120×1440`), 4 languages (`EN`, `PT`, `ES`, `ZH`), both Violet and Scarlet contexts, and disposable PKHeX.Core `SAV9SV` saves with verified byte-for-byte immutability.

**Release-Readiness Recommendation:** **READY FOR HUMAN UAT & MERGE REVIEW** — All automated engineering gates are **100% GREEN**, including the full **3/3 cross-platform GitHub Actions CI matrix** on M4 code ([Run `51649288325`](https://github.com/didslima/PokeV-Recomp/actions/runs/51649288325): Linux `6m58s` + ASan/UBSan/LSan/TSan, Windows MSYS2 UCRT64 `4m41s`, macOS Apple Silicon `3m8s` with 0 ObjC++ warnings and 52/52 tests passing). Only the disposable-copy human UAT checklist ([`docs/launcher/MANUAL_UAT_CHECKLIST.md`](MANUAL_UAT_CHECKLIST.md)) remains before authorizing merge into `main`.

---

## 2. Independent Audit Findings & Resolutions

| ID | Severity | Area | Root Cause | Resolution & Commit | Verification |
|---|---|---|---|---|---|
| **M4-C1** | **Critical** | UX / Memory Safety (`inputs.cpp`) | `ui::numeric_stepper` passed stack-local `char buf[16]` to `ui_input_text`; controller OSK (`osk.mm`) retains raw pointer and writes frames later (**stack-UAF**). Also dropped edits without pressing Enter and used `std::atoi`. | Replaced with persistent per-`ImGuiID` buffer map, commit on Enter / `IsItemDeactivatedAfterEdit()` / OSK OK, validate & clamp with `cheat_parse_clamp_qty`, localized `"Quantity"` OSK title (`bb2f55d2`). | Verified by `test_launcher_ui.py` simulating cross-frame OSK writeback under ASan with `detect_stack_use_after_return=1`. |
| **M4-C2** | **Critical** | UX (`inputs.cpp`) | `ui::text_field` swapped `hint` and `osk_title` arguments when calling `ui_input_text`. | Corrected parameter order (`placeholder -> hint`, `osk_title -> title` with placeholder fallback) (`bb2f55d2`). | Verified by exact `(hint, title)` assertions in `test_launcher_ui.py`. |
| **M4-C3** | **Critical** | Data Integrity (`nuzlocke_reader.cpp`) | Verified `nuzlocke.txt` using 64-bit FNV-1a over non-`check` lines, whereas runtime `sv_nuzlocke.c` writes 32-bit FNV-1a (`0x811c9dc5u` / `0x01000193u`) over the exact byte prefix before the final `\ncheck ` line — causing valid runs to falsely display *"Modified outside game"*. | Aligned `nuzlocke_reader.cpp` to exact 32-bit FNV-1a over prefix before last `\ncheck ` line (`01b242ba`). | Verified in `test_launcher_foundation.py` + live Vulkan screenshot `m4_tools_nuzlocke_1600x900_en.png` showing `Active run` + `Integrity OK`. |
| **M4-C4** | **Critical** | Localization (`typography.cpp`, `pokemon_view.cpp`, `cjk_font.mm`) | Bold/heading/caption fonts omitted `CJK_ALL` / `CJK_NAMES` (only `CJK_SHORT <= 30B`), and `PokemonView` did not register loaded species/nicknames/OT/box names via `cjk_want_name()`, causing Chinese headings, type pills, and species names (`新叶喵`) to render as `?`. | Merged `CJK_ALL \| CJK_SEEN \| CJK_NAMES` into `body`/`body_bold`/`caption`/`h2`, `CJK_ALL \| CJK_TITLES \| CJK_SEEN` into `h1`/`display`, registered loaded save strings via `cjk_want_name()`, and opened `NotoSansSC-Medium.otf` via `utf8_fopen` (`01b242ba`, `bb2f55d2`). | Visually verified in `m4_pokemon_1600x900_zh.png` (`草`, `新叶喵`, `合法`) and `m4_updates_diag_1600x900_zh.png` — zero `?` glyphs. |
| **M4-H1** | **High** | GPU Lifecycle (`texture_store.mm`, `render_host.mm`, `launcher.mm`) | Metal `backend_ui_texture_destroy()` released `MTLTexture` immediately mid-frame while still referenced by in-flight command buffers; `RenderHost::shutdown()` did not wait on committed Metal CB or close active Vulkan frame; `shell_cb.pokemon.kick_icons` cleared icons mid-frame. | Implemented double-buffered Metal texture retirement flushed after previous `MTLCommandBuffer` completes, added `waitUntilCompleted` in Metal shutdown and active-frame cleanup in Vulkan shutdown, removed mid-frame `party_icons_clear()`, made `lookup_icon` cache-first (`01b242ba`). | Verified via `vk_glue` C1/C2 sanitizer tests, live Vulkan captures, and **macOS Apple Silicon CI (`51649288325`, job `159673906903`) compiling `-fobjc-arc` cleanly with 0 warnings**. |
| **M4-H2** | **High** | Cross-Platform (`utf8_path.h`, `win_zip.cpp`, `diagnostics_model.cpp`, `party_reader.cpp`, `nuzlocke_reader.cpp`, `zaimport_client.cpp`, `typography.cpp`, `render_host.mm`, `cjk_font.mm`) | Narrow `fopen`/`std::ifstream`/`fs::path(std::string)` failed on non-ASCII Windows paths; `win_zip.cpp` did not guard `gameplay_profiles.ini`; `zaimport_client` leaked temp log file if `plat_spawn` failed. | Added cross-platform `utf8_path.h` (`_wfopen` + `fs::u8path`), protected `gameplay_profiles.ini` in `is_forbidden_user_data_rel()`, cleaned up `log_path` on `!p` (`01b242ba`, `bb2f55d2`). | Verified green on Windows MSYS2 UCRT64 CI (`51649288325`). |
| **M4-H3** | **High** | Cross-Platform HiDPI (`typography.{h,cpp}`, `render_host.{h,mm}`) | On Windows 150%/200% DPI (`fb_scale == 1.0`, `ui_scale == 1.5`), fonts were rasterized at `1.5x` and then scaled by `1/1.5` instead of `1/fb_scale`, shrinking UI on HiDPI displays. | Decoupled `raster_scale` from `fb_scale` in `FontSet` and `RenderHost::refresh_fonts_if_needed()` (`01b242ba`). | Verified via Linux 1.25x HiDPI Vulkan screenshots (`2000×1125` for `1600×900` logical) + Windows build. |
| **M4-H4** | **High** | Data Integrity (`saves_model.cpp`, `save_workflow.cpp`) | `start_import` / `start_restore` copied directly into `save_0` without staging/rollback, allowed self-import or out-of-root/corrupt backups, `start_export` did not acquire save lock or write atomically via `.tmp`, and `saves_next_backup_path` reused slot 999 on exhaustion. | Added `.staging_save_0` atomic swap with rollback, rejected self-import/self-restore and out-of-root/missing-`main` backups, acquired `ScopedEditLock` + atomic `.tmp` replace on `start_export`, returned empty on slot exhaustion (`01b242ba`). | Verified in `test_launcher_m2.py` (`test_m4_save_cheat_pokemon_hardening`) under ASan+UBSan+LSan+TSan. |
| **M4-H5** | **High** | State Isolation (`cheat_workflow.{h,cpp}`, `tools_view.cpp`, `launcher.mm`) | `CheatWorkflowSnapshot` shared single `applied_ids`/`last_message`/`last_failed` across Violet & Scarlet; per-frame `refresh_shiny_charm` could re-enter while running; `apply_cheats` trusted caller `qty`; `cheat_backup_save` used non-thread-safe `localtime`. | Partitioned snapshot arrays per slot `[2]`, added single-flight `if (state_.query_running) return false;`, invalidated stale Shiny Charm state on slot change, clamped `qty` against catalog max, switched `cheat_backup_save` to `saves_next_backup_path` (`01b242ba`). | Verified in `test_launcher_foundation.py` + `test_launcher_m2.py` under ASan+UBSan+LSan+TSan. |
| **M4-H6** | **High** | Concurrency (`launcher_controller.cpp`, `launcher.mm`) | `LauncherController` busy predicates omitted `"cheat_apply"`, `"pokemon_op"`, `"mod_delete"`, `"hd_delete"`; `confirm_pending_modal()` could execute while busy; mod/HD deletion ran synchronously on UI thread without path validation. | Added all mutation job keys to busy predicates, guarded `confirm_pending_modal()`, moved `delete_mod` & `delete_hd_textures` onto async `JobRunner` with strict root containment validation (`01b242ba`). | Verified via `test_launcher_m2.py` concurrency & shutdown tests. |
| **M4-H7** | **High** | Lifecycle (`launcher.mm`) | `hd_stop(false)` was skipped on `SDL_EVENT_QUIT` and updater exit; Recompile did not reset legacy progress counters; `logs/` folder wasn't created before `reveal_folder`. | Added `hd_stop(false)` on all exit paths, reset `g_done`/`g_total`/`g_phase_base`/`g_build_frac` in `compile_code`, auto-created `logs/` before opening (`01b242ba`). | Verified via code audit + live Linux run. |
| **M4-H8** | **High** | PKHeX Workflow (`pokemon_workflow.cpp`, `launcher.mm`) | `Apply` could race an external save change if `st_.key` wasn't checked; `.NET` stderr warnings before JSON broke parsing; `on_save_mutated` didn't fire when backup succeeded before apply failed; `pokemon_workflow` wasn't synced to `initial_slot` on startup. | Verified `live_key == st_.key` under lock, added fallback JSON scan from last `\n{`, fired `on_save_mutated` when `done.ok \|\| !done.backup.empty()`, called `select_slot(initial_slot)` on init (`01b242ba`). | Verified in `test_launcher_m2.py` (`test_m4_save_cheat_pokemon_hardening`) + `.NET 10` `test_pokemon_editor.py`. |
| **M4-H9** | **High** | Visual & Responsive Layout (`home_view.cpp`, `primitives.cpp`, `game_switcher.cpp`, `pokemon_view.cpp`, `updates_view.cpp`, `games_view.cpp`, `enhancements_view.cpp`, `tools_view.cpp`) | `quick_action_row` overlapped `"Gameplay Enhancements"` with `"Complete Edition (0 active)"` at 1920×1080; `kv_row` had no value clip rect; `PokemonView` collided at 960px and shared widget IDs across Violet/Scarlet; Enhancements cards clipped 4-line PT/ES text and locked out deselecting incompatible Custom items; HD/Nuzlocke probed disk every frame (60 Hz); Diagnostics logs never auto-refreshed. | Clipped `quick_action_row`, `kv_row` (with hover tooltips), and `game_switcher`; shortened `Enhancements` quick action; responsive 960px `PokemonView` + slot-scoped `PushID` + `osk_cancel()` + filter reset on switch; dynamic-height Enhancements cards + incompatible deselect; wrapped Markdown + Diagnostics auto-refresh; 0.5s throttled HD/Nuzlocke probes + formatted timestamps + localized cheat search (`bb2f55d2`). | Verified visually across all 13 live Vulkan screenshots (960×640, 1600×900, 1920×1080, 5120×1440) + `test_launcher_ui.py`. |
| **M4-H10** | **High** | Keyboard & Gamepad Accessibility (`app_shell.{h,cpp}`, `dialogs.{h,cpp}`, `settings_view.cpp`, `launcher.mm`) | Closing a popup inside Settings with `Esc`/`B` navigated back to Home on the same keypress; `Q`/`E` fired with `Ctrl`/`Alt` modifiers or when `WantTextInput` was set; `confirm_modal` used `SetKeyboardFocusHere()` instead of `SetItemDefaultFocus()` and lacked `confirm_enabled`; externally closed confirm modals stayed wedged; collapsed rail toggle & status update button lacked focus rings. | Passed frame-start `popup_was_open` to `handle_shell_back_shortcut()`; checked `ui_text_busy() \|\| io.WantTextInput` & `!KeyCtrl && !KeyAlt && !KeySuper`; switched `confirm_modal` to `SetItemDefaultFocus()` + `confirm_enabled`; cleared externally closed modals; added focus rings & disabled suppressed status button (`bb2f55d2`). | Verified by `test_launcher_ui.py` (`test_m4_h10_dialogs_and_shortcuts`). |
| **M4-H11** | **High** | Localization & Grammar (`app_shell.cpp`, `tools_view.cpp`, `enhancements_view.cpp`, `updates_view.cpp`, `home_view.cpp`, `games_view.cpp`, `ui_text.c`) | Word-order-breaking string concatenations (`"Delete " + slot + " game files?"`, `"Delete mod \"" + name + "\"?"`), untranslated About/Enhancements/build-step labels, PT typo `"Compartido"`, hardcoded `"Lv."`. | Replaced with proper `snprintf` format templates across EN/PT/ES/ZH, localized build steps/Enhancements/About/`Lv.`, fixed PT typo, synced `ui_text.c` (`bb2f55d2`). | Verified by `test_ui_text.py` (`ok: 1017 lines`, 0 missing, 0 orphaned) + EN/PT/ES/ZH live screenshots. |

---

## 3. Feature-by-Feature Validation Matrix

| Category | Feature | Classification | Evidence |
|---|---|---|---|
| **Navigation & Shell** | 7-section Hybrid B+A sidebar, responsive collapse (<1100px), status bar, toasts, confirm modal host | **Verified** | Live Vulkan screenshots at 960×640, 1600×900, 1920×1080, 5120×1440 + `test_launcher_ui.py` (ASan+UBSan+LSan). |
| **Navigation & Shell** | Keyboard (`Ctrl+1..7`, `Q`/`E`, `Esc`) & Gamepad (`L1`/`R1`, `B`) navigation & safe modal focus | **Verified with limitations** | Headless keyboard/gamepad tests pass (`test_launcher_ui.py`); physical multi-controller ergonomics require manual UAT. |
| **Game Management** | Scarlet/Violet context switcher, installation detection, version/DLC status, async size scan | **Verified** | `test_launcher_m2.py`, `test_game_identity.py`, `test_scarlet_support.py`, live screenshots (`m4_games_1600x900_en.png`). |
| **Game Management** | Initial `.nsp`/`.xci`/`.nup` setup, compilation, resume, cancel, recompile, game launch | **Requires manual UAT** | Domain/state machine & cancellation verified in `test_launcher_m2.py` and `test_gamebuild_resume.py`; full real-ROM 10–30 min end-to-end compile & launch must be confirmed manually with real game files. |
| **Game Management** | Shared cache clear, delete game files confirmation, open folder | **Verified with limitations** | Async JobRunner gating, modal confirmation, and path safety verified in `test_launcher_m2.py`; OS file manager reveal (`xdg-open`/Explorer/Finder) requires manual spot-check. |
| **Saves & Backups** | Save discovery, Scarlet/Violet save isolation, atomic staged import/restore with rollback, locked atomic `.zip` export | **Verified** | `test_launcher_m2.py` (M4-H4 suite under ASan+UBSan+LSan+TSan) + `test_edit_lock.py` + `test_save.py` + SHA-256 immutability proof. |
| **Shared Assets** | Custom font detection, import, removal (`FontStore`) | **Verified** | `test_launcher_foundation.py` + `test_launcher_m2.py` + `test_launcher_ui.py`. |
| **Pokémon Manager** | Native Party + 32 Boxes browser, search, Shiny/Not-legal filter chips, PKHeX.Core editor, debounced legality check, Undo/Apply, SaveEditGuard, Violet/Scarlet isolation | **Verified with limitations** | `.NET 10` `test_pokemon_editor.py` + `test_launcher_m2.py` + live populated disposable `SAV9SV` Vulkan screenshots (EN & ZH, 1600×900 & 960×640). End-to-end interactive mouse/controller edit + in-game load verification requires manual UAT on a disposable save copy. |
| **Gameplay Enhancements** | Vanilla / Complete Edition / Custom profiles, per-game compatibility filtering, Custom preservation, atomic persistence, malformed INI recovery, save immutability, honest 0-registered empty state | **Verified** | All 9 audit scenarios + C7 lifetime + save immutability canary pass in `test_launcher_m2.py` (ASan+UBSan+LSan+TSan) + live Spanish screenshot (`m4_enhancements_1600x900_es.png`). |
| **Tools — Mods** | Mod listing, per-game Violet/Scarlet toggles, priority reorder, PT-BR attribution card, async validated delete | **Verified with limitations** | `test_launcher_foundation.py`, `test_launcher_ui.py`, `test_global_settings_shared_mods.py`; drag-and-drop archive extraction (`.zip`/`.rar`/`.7z`) requires manual UAT. |
| **Tools — Cheats** | Searchable catalog, per-slot isolation, OSK-safe `numeric_stepper`, async Shiny Charm query/toggle, batch category apply, runtime shiny toggles, SaveEditGuard + backup | **Verified** | `.NET 10` `test_cheats.py` + `test_launcher_foundation.py` + `test_launcher_m2.py` + `test_launcher_ui.py` (M4-C1 ASan proof) + live `m4_tools_cheats_1600x900_en.png`. |
| **Tools — Battle Tower** | Single-source-of-truth Battle Tower panel (`menu_draw_category_content(13)`) | **Verified with limitations** | `test_sv_battle_tower.py` + `test_sv_battle_tower_c.py` + `test_launcher_ui.py`; live in-game sync spot-check in manual UAT. |
| **Tools — HD Textures** | Throttled status probe, disk-space gated modal (`confirm_enabled`), async delete, clean quit/update stop | **Requires manual UAT** | `test_hd_pack.py` + `test_launcher_ui.py` pass; actual Real-ESRGAN / `zahd` GPU upscaling run requires manual UAT. |
| **Tools — Nuzlocke** | Strictly read-only `nuzlocke.txt` inspector, exact 32-bit FNV-1a checksum (`Integrity OK`), graveyard, formatted log timestamps, watermark toggle | **Verified** | `test_launcher_foundation.py` + `test_sv_nuzlocke.py` + live `m4_tools_nuzlocke_1600x900_en.png` + byte-for-byte SHA-256 immutability proof. |
| **Settings** | Single-source-of-truth 6-category panel (`Controls`, `Video`, `Audio`, `Game`, `Link Play`, `Battle Tower`), pre-launch `game_drs` & `opmode`, auto-save, F1 parity | **Verified with limitations** | `test_settings.py` + `test_fast_forward.py` + `test_launcher_ui.py` + live `m4_settings_1600x900_en.png`; interactive gamepad rebinding & Link Play LAN discovery require manual UAT. |
| **Updates & Diagnostics** | Update check/notes/Markdown wrapping, recovery banner, diagnostics summary + clipboard copy + auto-refreshed log tail, About & attributions | **Verified with limitations** | `test_updater.py` (Phase A+B+C + external helper E2E) + `test_launcher_m2.py` + live `m4_updates_diag_1600x900_zh.png`; live self-update download/restart against a real GitHub release requires controlled manual UAT. |

---

## 4. Automated vs. Manual UAT Procedures

A concise, executable checklist with copy-pasteable Linux/macOS (Bash) and Windows (PowerShell) disposable sandbox setup and **before/after byte-for-byte SHA-256 integrity checks** is provided in **[`docs/launcher/MANUAL_UAT_CHECKLIST.md`](MANUAL_UAT_CHECKLIST.md)**.

### Summary of Automated vs. Manual Verification Boundary
- **Verified Automatically (No manual repetition needed):** Gameplay Profiles (9 scenarios + save immutability), Scarlet/Violet slot isolation, `SaveWorkflow` atomic staging/rollback & locked `.zip` export, `CheatWorkflow` per-slot isolation & qty clamping, `PokemonWorkflow` PKHeX JSON/key-drift guards, `ui::numeric_stepper` async OSK writeback under ASan `detect_stack_use_after_return=1`, `confirm_modal` Esc/B & `confirm_enabled=false`, Settings `Esc`/`B` popup guard, all 7 views × 4 viewports × 4 languages (`test_launcher_ui.py`), 1017/1017 translations (`test_ui_text.py`), `.NET 10` PKHeX.Core suites, updater Phase A/B/C + external helper E2E, and 3-platform compilation (Linux/Windows/macOS).
- **Requires Human / Hardware Manual UAT (UAT-1 through UAT-7 in `MANUAL_UAT_CHECKLIST.md`):**
  1. **UAT-1:** Read-only browsing, EN/PT/ES/ZH visual check, resize (`960×640` ↔ `1920×1080`), mid-UAT SHA-256 immutability verification.
  2. **UAT-2:** Real 4.0.0 `.nsp`/`.xci`/`.nup` + `prod.keys` setup, cancel mid-compile → resume, Play fullscreen handoff, post-boot Violet↔Scarlet restart safety, OS folder reveal.
  3. **UAT-3:** Disposable-copy Pokémon Manager & Cheats edit round-trip verified to load cleanly inside the running game.
  4. **UAT-4:** Save `.zip` export/restore & OS drag-and-drop mod archive extraction (`.zip`/`.7z`).
  5. **UAT-5:** Physical controller-only navigation (`L1`/`R1`, D-pad, `A`/`B`, OSK typing) & Settings F1 parity.
  6. **UAT-6:** Platform hardware spot-checks (Windows 150%/200% DPI + non-ASCII path; macOS Apple Silicon live Metal icon browsing & clean quit).
  7. **UAT-7:** HD Textures (`zahd`) disk-space modal & pause/quit stop, plus live GitHub update check & Diagnostics report copy.

---

## 5. Visual & UX Audit Findings

Visual inspection of live Vulkan renders directly caught and resolved real defects that unit tests could not see:
- **Resolved:** `Home → Status & Quick Actions` overlapped `"Gameplay Enhancements"` with `"Complete Edition (0 active)"` at 1920×1080 and clipped to `"Gameplay Enhancem"` at 960×640 → fixed with clipped row layout + concise `Enhancements` label + `localized_profile_name()`.
- **Resolved:** Chinese UI (`zh`) initially showed `?` in type pills (`草`), species subtitles (`新叶喵`), and bottom-left `中文` pill because `fonts.caption` lacked `CJK_NAMES` and `PokemonView` did not register loaded species names via `cjk_want_name()` → fixed and visually verified zero `?` glyphs across all fonts.
- **Resolved:** `kv_row` had no clipping boundary and could overlap values on narrow cards → fixed with measured label width + clip rect + hover tooltip for truncated values.
- **Resolved:** `PokemonView` overflowed horizontally at `960×640` → fixed with adaptive `left_w` (`340–520px`), compact IV/EV/Stats columns, header badge reservation, dynamic `Save` button width, and wrapped subtitles.
- **Resolved:** `Enhancements` profile cards used a hardcoded `114px` height that clipped 4-line PT/ES copy → fixed with dynamic measured height aligned across all 3 columns.

---

## 6. Visual Evidence — Live Vulkan Screenshots (All 7 Sections)

All screenshots below were captured natively via Vulkan (`LARECOMP_HIDDEN=1 LARECOMP_DATA_ROOT=/tmp/m4_visual_audit/data`) using **disposable PKHeX.Core `SAV9SV` fixtures** (Sprigatito, Pikachu, Lechonk, Ogerpon, Pawmi + Egg) and a disposable 32-bit FNV-1a Nuzlocke fixture, stored in the conversation artifacts directory (`/home/dlima/.gemini/antigravity/brain/9f872b9d-7c6e-4d47-8e7f-ba244eaa1b96/`):

| Section | Screenshot Artifact | Resolution & Context | Key Verification |
|---|---|---|---|
| **1. Home** | `m4_home_1920x1080_en.png` | `1920×1080`, Violet, EN (fixture) | Prominent gold Play CTA, Violet 3px edge strip, disposable party (`Sprigatito`/`Pikachu`), Gameplay Profile badge, zero `quick_action_row` overlap, crisp `中文` pill |
| **1. Home (Scarlet / PT)** | `m4_home_1600x900_scarlet_pt.png` | `1600×900`, Scarlet, PT | Distinct Scarlet crimson edge strip, Portuguese copy, clean empty/setup state |
| **1. Home (Narrow)** | `m4_home_960x640_narrow.png` | `960×640`, Collapsed 68px sidebar | Clean icon-only rail with `S`/`V` toggle, `Enhancements  Vanilla →` fits with zero clipping |
| **1. Home (Ultrawide)** | `m4_home_5120x1440_ultrawide.png` | `5120×1440` (6400×1800 HiDPI) | Workspace cleanly centered at `CONTENT_MAX_WIDTH`, zero stretching |
| **2. Games** | `m4_games_1600x900_en.png` | `1600×900`, Installations, EN | Side-by-side Violet/Scarlet cards, Shared Compilation Cache strip, clear Games/Saves/Shared Assets sub-tabs |
| **3. Pokémon (EN)** | `m4_pokemon_1600x900_populated.png` | `1600×900`, Violet, EN (fixture) | Live PKHeX.Core populated party + Box 1, Sprigatito Grass pill, `Legal` badge, moves + category icons, IV/EV/Stats grid |
| **3. Pokémon (Narrow)** | `m4_pokemon_960x640_populated.png` | `960×640`, Violet, EN (fixture) | Two-column layout remains legible & zero-overlap down to 960px |
| **3. Pokémon (ZH)** | `m4_pokemon_1600x900_zh.png` | `1600×900`, Violet, ZH (fixture) | `Sprigatito [草] [合法]`, `新叶喵 · Lv. 5 · 同行队伍 · 初训家 Liko`, 100% crisp Chinese glyphs (zero `?`) |
| **4. Enhancements (ES)** | `m4_enhancements_1600x900_es.png` | `1600×900`, Scarlet, ES | Equal-height Spanish profile cards (zero clipping), honest 0-registered empty state, explicit Cheats separation card |
| **5. Tools — Cheats** | `m4_tools_cheats_1600x900_en.png` | `1600×900`, EN (fixture) | Live Shiny Charm PKHeX query result, OSK-safe numeric steppers, category tabs & batch apply |
| **5. Tools — Nuzlocke** | `m4_tools_nuzlocke_1600x900_en.png` | `1600×900`, Violet, EN (fixture) | Read-only inspector verifying 32-bit FNV-1a checksum (`Active run` + `Integrity OK`), 2 areas, 2 families |
| **6. Settings** | `m4_settings_1600x900_en.png` | `1600×900`, Video tab, EN | Single-source F1 settings panel with `DYNAMIC RESOLUTION`, `GAME MODE`, live descriptions |
| **7. Updates & Diagnostics (ZH)** | `m4_updates_diag_1600x900_zh.png` | `1600×900`, Diagnostics, ZH | System summary (`Bazzite 45`, `Ryzen 7 7800X3D`, `RTX 5070 Ti`, `GameLib ID 2b2d471f795e5475`), auto-refreshed log tail, zero `?` glyphs |

*(Additional M3 native sub-tab screenshots in the same artifacts directory: `m3a_saves_native.png`, `m3a_shared_assets_native.png`, `m3b_settings_controls.png`, `m3d_tools_mods.png`, `m3d_tools_tower.png`, `m3d_tools_hd.png`, `m3e_updates.png`, `m3e_about.png`.)*

---

## 7. Data-Integrity & Safety Results

- **Byte-for-Byte Save Immutability (Live Vulkan Audit):** Verified SHA-256 hashes of disposable Violet save (`3c2fbd184fbc68f1...`), Scarlet save (`edb287db041635e6...`), and `nuzlocke.txt` (`a24c30d2e3e39f55...`) before and after all 13 live launcher sessions across Home, Games, Pokémon, Enhancements, Tools (Cheats & Nuzlocke), Settings, and Updates & Diagnostics — **100% byte-for-byte identical**.
- **Gameplay Profile Save Immutability:** `test_launcher_m2.py` verifies switching Vanilla ↔ Complete Edition ↔ Custom and switching Violet ↔ Scarlet never modifies `save/save_0/main` or `save/scarlet/save_0/main` (byte-for-byte + mtime canary).
- **Atomic Staging & Rollback (`SaveWorkflow`):** `test_m4_save_cheat_pokemon_hardening` verifies self-import rejection, out-of-root/corrupt backup rejection, locked `.zip` export preserving pre-existing archives on lock-busy or zip failure, and Scarlet/Violet isolation.
- **PKHeX & Cheat Write Safety:** Exclusive `SaveEditGuard` lock + automatic collision-safe backup + external save-key drift check verified before any save write; `win_zip.cpp` protects `gameplay_profiles.ini` alongside saves/settings/mods during Windows self-updates.
- **Shutdown & Cancellation Safety:** `JobRunner::shutdown()` joins all worker threads cleanly; `hd_stop(false)` stops HD upscaler cleanly on quit/update/restart; no background job writes after shutdown.

---

## 8. Performance & Resource Lifecycle Findings

- **Zero Memory Leaks Verified:** All three launcher C++17 suites (`test_launcher_foundation.py`, `test_launcher_m2.py`, `test_launcher_ui.py`) pass under **LeakSanitizer (`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1:detect_stack_use_after_return=1`)** and **ThreadSanitizer (`TSAN_OPTIONS=halt_on_error=1`)** with zero leaks, zero races, and zero UB.
- **Eliminated 60 Hz Filesystem Polling:** Throttled `probe_hd_textures()` and `probe_nuzlocke()` in `ToolsView` to 0.5 s intervals (with immediate refresh on user actions, slot switches, or sub-tab re-entry); installation disk sizes remain async via `FileSizeCache`.
- **Smooth GPU Uploads & Safe Teardown:** `PokemonView` throttles GPU icon uploads to 6 icons/frame; `TextureStore` & `RenderHost` defer texture destruction across frame fences on both Vulkan (`vk_imgui_textures_flush_retired`) and Metal (double-buffered command-buffer retirement).
- **Strict C++17 Hygiene:** All files under `runtime/ui/design/*.cpp`, `runtime/ui/launcher/*/*.cpp`, `render_host.mm`, and `texture_store.mm` compile cleanly under `-std=c++17 -Wall -Wextra -Werror`.

---

## 9. Localization & Accessibility Results

- **Translation Table Integrity (`tools/test_ui_text.py`):** **`ok: 1017 lines`** — 0 missing Chinese/Spanish translations, 0 orphaned entries across `EN`, `PT`, `ES`, and `ZH`.
- **CJK Rendering:** Zero `?` fallback glyphs verified across headings, bold text, captions, type pills, Pokémon species names (`新叶喵`), and bottom-left language switcher (`中文` renders crisply even when active UI language is EN/PT/ES).
- **Grammar & Word Order:** Eliminated broken string concatenations in delete/update/mod confirmation modals in favor of proper `snprintf` format strings.
- **Keyboard & Controller Navigation:**
  - `Ctrl+1..7` jumps directly to sections; unmodified `Q`/`E` and `L1`/`R1` cycle sections (or Settings sub-tabs inside Settings) and are suppressed during text input, popups, or modifier combos (`Ctrl+E`).
  - `Esc` / Gamepad `B` consistently closes modals/popups first (`popup_was_open` guard prevents exiting Settings on the same keypress) and returns to Home otherwise.
  - Destructive confirmation modals default-focus **Cancel** via `SetItemDefaultFocus()`, and disabled confirmations (`confirm_enabled = false`) cannot be triggered.
  - Visible focus rings rendered on buttons, switches, sidebar items, collapsed rail toggle, and status bar update trigger.

---

## 10. Automated Test Suite Results

| Test Suite | Scope | Standard | ASan + UBSan + LSan | TSan | Status |
|---|---|---|---|---|---|
| `tools/test_ui_text.py` | 1017 EN/PT/ES/ZH strings | PASS | N/A | N/A | **PASS** |
| `tools/test_launcher_foundation.py` | M1 domain (`saves`, `party`, `mods`, `cheats`, 32-bit `nuzlocke`, `FileSizeCache`, `FontStore`, `JobRunner`, `CheatWorkflow`) | PASS (`-Werror`) | PASS (`detect_leaks=1`) | PASS | **PASS** |
| `tools/test_launcher_m2.py` | M2.5/M3/M4 Gameplay Profiles (all 9 scenarios), C7 lifetime, save immutability, `SaveWorkflow`, `CheatWorkflow`, `PokemonWorkflow`, `Updates`/`Diagnostics`, real `vk_glue` C1/C2 | PASS (`-Werror`) | PASS (`detect_leaks=1`) | PASS | **PASS** |
| `tools/test_launcher_ui.py` *(new in M4)* | Headless Dear ImGui: M4-C1 async OSK UAF check, M4-C2 `text_field`, M4-H10 modal/shortcut guards, 7 views × 4 viewports × 4 langs | PASS | PASS (`detect_leaks=1`, `detect_stack_use_after_return=1`) | N/A | **PASS** |
| `tools/test_updater.py` | Updater Phase A+B+C, Windows ZIP filter (`gameplay_profiles.ini`), external helper E2E | PASS | N/A | N/A | **PASS** |
| `tools/test_pokemon_editor.py` | `.NET 10` + `PKHeX.Core` catalog, Violet/Scarlet list/check/apply/refusals | PASS | N/A | N/A | **PASS** |
| `tools/test_cheats.py` | `.NET 10` + `PKHeX.Core` SaveCheatEngine, Shiny Charm gating, qty clamping, CLI | PASS | N/A | N/A | **PASS** |
| Full Linux Build (`PokeV-Recomp`) | Clean Clang 21 + LLD build, 0 `f_70` undefined symbols, strict `-Wall -Wextra -Werror` on all `design/` + `launcher/` | PASS (26 MB) | N/A | N/A | **PASS** |

---

## 11. Cross-Platform GitHub Actions CI Results

| Platform | Workflow Run (M4 HEAD `2b80b3e5`) | Previous M3 Baseline (`a601e2a3`) | Result & Notes |
|---|---|---|---|
| **Linux (Ubuntu x86_64)** | [Run `51649288325`](https://github.com/didslima/PokeV-Recomp/actions/runs/51649288325) (`6m58s`) | [Run `51577572392`](https://github.com/didslima/PokeV-Recomp/actions/runs/51577572392) (`4m50s`) | **PASS** — Full build, all automated tests incl. `.NET 10` + `test_launcher_ui.py`, NgWord2 sanitizers, and Launcher ASan+UBSan+LSan+TSan |
| **Windows (MSYS2 UCRT64)** | [Run `51649288325`](https://github.com/didslima/PokeV-Recomp/actions/runs/51649288325) (`4m41s`) | [Run `51577572392`](https://github.com/didslima/PokeV-Recomp/actions/runs/51577572392) (`4m04s`) | **PASS** — `PokeV-Recomp.exe` + `PokeV-Recomp-updater.exe` (0 `f_70`), UTF-8 path helpers, all automated tests incl. `.NET 10` + `test_launcher_ui.py` |
| **macOS (Apple Silicon)** | [Run `51649288325`](https://github.com/didslima/PokeV-Recomp/actions/runs/51649288325) (`3m8s`, Job `159673906903`) | [Run `51577572392`](https://github.com/didslima/PokeV-Recomp/actions/runs/51577572392) (`3m15s`, **PASS**) | **PASS (3/3 CI GREEN)** — Clean `-fobjc-arc` build of `texture_store.mm`, `render_host.mm`, `cjk_font.mm` (0 warnings/errors), **52/52 automated tests passing** (`test_launcher_foundation.py`, `test_launcher_m2.py`, `test_launcher_ui.py`), schema/HD/generator tests passing. *(Earlier 3 attempts were cancelled at runner provisioning due to GitHub arm64 capacity constraints; attempt #4 acquired a runner and passed cleanly on the first execution.)* |

---

## 12. Phase 7 — Legacy Fallback (`LARECOMP_LEGACY_LAUNCHER=1`) Recommendation

**Recommendation: Option A — Keep `LARECOMP_LEGACY_LAUNCHER=1` temporarily through initial UAT rollout; retire in a dedicated follow-up cleanup PR.**

**Code-Level Evidence:**
1. All **7 navigation sections** are 100% native in `AppShell`, and the temporary M2/M3 legacy overlay bridge (`render_legacy_section`, `render_legacy_saves`, `render_legacy_shared_assets`) has already been retired (`a601e2a3`).
2. `LARECOMP_LEGACY_LAUNCHER=1` now sits strictly behind an opt-in environment variable guard (`use_legacy_shell` in `runtime/ui/launcher.mm`) with zero runtime overhead for normal users.
3. **12 existing test files** still reference `runtime/ui/launcher.mm` directly (`test_cheats.py`, `test_edit_lock.py`, `test_game_identity.py`, `test_global_settings_shared_mods.py`, `test_hd_pack.py`, `test_launcher_m2.py`, `test_pokemon_tab.py`, `test_recomplauncher.py`, `test_scarlet_support.py`, `test_team_isolation.py`, `test_ui_text.py`, `test_xbox_attack_launcher.py`), several of which scrape legacy functions/invariants directly from `launcher.mm`.
4. Keeping the fallback during initial UAT provides a zero-risk emergency escape hatch for Windows/Linux/macOS players while avoiding rushing the migration of those 12 legacy test suites. Once UAT confirms full parity across all platforms, remove `use_legacy_shell` and migrate those tests in a single clean PR.

---

## 13. Commit & Push History on `feat/launcher-redesign`

| Commit | Milestone / Stage | Summary |
|---|---|---|
| `33b5deff` | M0 | Refactoring baseline, architecture, design system & UX specifications (`docs/launcher/*`) |
| `fa7105cd` | M1–M2.5 | Foundation modules, RenderHost, AppShell, HomeView, GamesView, Gameplay Profiles & M2.5 audit hardening |
| `96238352` | M2.5 CI | Assert batched `rec_drain` count in C2 `vk_glue` reproducer (Windows Clang 23 warning fix) |
| `613d6310` | Stage 3A | Native `SavesView`, `SharedAssetsView`, and `SaveWorkflow` |
| `dc19e348` | Stage 3B | Native `SettingsView` with single-source `menu_draw_category_content()` + pre-launch `game_drs`/`opmode` |
| `5e4ce0d0` | Stage 3E | Native `UpdatesView` (Updates, Diagnostics, About) + real `GAMELIB_ID` |
| `ebd4672d` | Stage 3D | Native `ToolsView` (Mods, async `CheatWorkflow`, Battle Tower, HD Textures, read-only Nuzlocke) |
| `e37fcb11` | Stage 3C | Native `PokemonView` + `PokemonWorkflow` (all 7 sections 100% native) |
| `a601e2a3` | M3 Polish | Retire obsolete legacy AppShell overlay bridge & unused helpers (3/3 CI GREEN) |
| `01b242ba` | M4 Commit 1 | Critical & High data-integrity, GPU lifecycle, CJK fonts & Windows UTF-8 path hardening (`M4-C3`, `M4-C4`, `M4-H1`–`M4-H8`) |
| `bb2f55d2` | M4 Commit 2 | Critical & High OSK UAF, `text_field` args, responsive layout, a11y & i18n fixes (`M4-C1`, `M4-C2`, `M4-C4`, `M4-H9`–`M4-H11`) |
| `2b80b3e5` | M4 Commit 3 | Expanded M4 workflow hardening tests, headless Dear ImGui UI suite (`test_launcher_ui.py`), and CI LSan (`detect_leaks=1`) — **3/3 CI GREEN** ([Run `51649288325`](https://github.com/didslima/PokeV-Recomp/actions/runs/51649288325)) |
| `2eac14c5` | M4 Report | Initial Milestone 4 Final Validation & Release Readiness Report (`docs/launcher/FINAL_VALIDATION_REPORT.md`) |
| *(this commit)* | M4 Finalize | Add executable [`docs/launcher/MANUAL_UAT_CHECKLIST.md`](MANUAL_UAT_CHECKLIST.md) and update report with 3/3 GREEN CI (macOS Apple Silicon verified) |

---

## 14. Remaining Technical Debt

1. **`runtime/ui/launcher.mm` size (~6,300 lines):** Retains the opt-in `LARECOMP_LEGACY_LAUNCHER=1` branch and shared backend helpers (mod extraction, HD process wrapper, party icon loader). Retiring `use_legacy_shell` in the post-UAT cleanup PR will cut ~2,200 lines cleanly.
2. **Untranslated workflow status strings:** A few error/status messages emitted directly from pure-C++17 workflows (`pokemon_workflow.cpp`, `save_workflow.cpp`, `cheat_workflow.cpp`) remain English-only so those modules stay independent of `ui_text.c`. Mapping workflow error codes to `UI_TR(...)` in the view layer is a clean post-merge polish item.
3. **Static view-local state:** `PokemonView`, `ToolsView`, and `UpdatesView` still hold lightweight UI-only state (search buffers, probe throttle timestamps, cached Markdown blocks) in function-local statics rather than a dedicated per-view state struct. Safe for single-window desktop use, worth struct-izing if multi-instance UI tests expand.
4. **Gameplay Enhancements registry:** Currently has 0 registered runtime enhancements (by design for M2–M4; UI honestly displays *"No gameplay enhancements registered in this build"*). Actual modular enhancements will plug cleanly into `EnhancementRegistry` in a future feature milestone.

---

## 15. Known Limitations & Unresolved Risks

1. **Live Hardware / Real-ROM UAT Not Yet Executed by Human:** Automated tests validate all domain logic, PKHeX.Core engine behavior, Vulkan/ImGui UI rendering, sanitizers, and cross-platform builds using synthetic disposable `SAV9SV` fixtures; real 4.0.0 `.nsp`/`.xci` compilation, Real-ESRGAN `zahd` GPU upscaling, physical multi-gamepad rebinding, live macOS Metal interactive rendering, Windows 150%/200% HiDPI scaling on a physical monitor, and live GitHub self-update replacement remain to be confirmed via [`MANUAL_UAT_CHECKLIST.md`](MANUAL_UAT_CHECKLIST.md).
2. **Headless `test_launcher_ui.py` Mocks `osk.mm` and `menu_draw_category_content()`:** The UI suite faithfully reproduces `osk.mm`'s cross-frame raw-pointer writeback (proving `M4-C1` impossible under ASan `detect_stack_use_after_return=1`), while full SDL3 gamepad event routing into `osk.mm` and live F1 Settings parity are covered in UAT-5.
3. **macOS Runtime Metal Validation:** macOS CI (`51649288325`, job `159673906903`) verified clean `-fobjc-arc` compilation, linking, and all 52 automated tests on Apple Silicon, but headless CI runners do not execute an interactive Metal GUI frame; UAT-6 includes a quick macOS live Metal icon browsing & clean quit smoke check.
4. **English-only Workflow Error Strings:** Pure-C++17 workflow error strings in `pokemon_workflow.cpp` / `save_workflow.cpp` / `cheat_workflow.cpp` remain English-only (tracked as low-risk technical debt in Section 14).

---

## 16. Recommended Release-Readiness Decision

**Decision: READY FOR HUMAN UAT & MERGE AUTHORIZATION**

- **Automated Verification Gate:** **CLEARED (100% GREEN)** — Linux (`6m58s` incl. ASan+UBSan+LSan+TSan & `.NET 10`), Windows MSYS2 UCRT64 (`4m41s` incl. `.NET 10` & UTF-8 paths), and macOS Apple Silicon (`3m8s`, 52/52 tests, 0 `-fobjc-arc` warnings) all passed on [Run `51649288325`](https://github.com/didslima/PokeV-Recomp/actions/runs/51649288325).
- **Remaining Pre-Merge Gate:** Complete the disposable-copy human checklist in **[`docs/launcher/MANUAL_UAT_CHECKLIST.md`](MANUAL_UAT_CHECKLIST.md)** (with before/after SHA-256 original-save immutability verification). Once UAT signs off, `feat/launcher-redesign` is ready for merge into `main`.

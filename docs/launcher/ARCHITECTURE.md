# PokeV-Recomp Launcher — Target Architecture & Prior-Art Review (Milestone 0)

> **Status:** Approved Architectural Specification (Updated for Milestone 2 — Gameplay Enhancements Architecture)  
> **Scope:** Launcher & Shared UI Architecture (`runtime/ui/`), preserving the game runtime, `GAMELIB_ID`, and existing working backends (`gamebuild`, `build_cache`, `paths`, `settings`, `updater`, `zaimport`).

---

## 1. Prior-Art Review (Mandatory Reference Repositories)

In accordance with project guidelines, all four reference repositories were inspected at the source, architecture, license, and commit level prior to designing the target architecture.

| Repository | License | UI Framework & Architecture | Verified Evidence | Applicability to PokeV-Recomp |
|---|---|---|---|---|
| **[Zexyen/Witch-Time](https://github.com/Zexyen/Witch-Time)** | **GPL-3.0** *(incompatible with MIT — zero code reuse allowed)* | Separate standalone launcher binary (`launcher/`) built with **C++17 + SDL3 + RmlUi 6.3** (HTML/CSS-like `.rml`/`.rcss` on SDL GPU API), split cleanly into `app`, `build_runner`, `config`, `game_host`, `platform`, `ui_render`, `update`. | [`launcher/README.md`](https://github.com/Zexyen/Witch-Time/blob/main/launcher/README.md), [`launcher/src/app.h`](https://github.com/Zexyen/Witch-Time/blob/main/launcher/src/app.h), [`launcher/src/build_runner.h`](https://github.com/Zexyen/Witch-Time/blob/main/launcher/src/build_runner.h), [`launcher/src/ui_render.h`](https://github.com/Zexyen/Witch-Time/blob/main/launcher/src/ui_render.h) (`app.cpp` is still 88 KB). | **Conceptual separation only (never copy code — GPL-3.0).** Switching to RmlUi + FreeType + SDL_GPU + a separate CMake build would add heavy dependencies, break direct sharing with the F1 Dear ImGui menu (`menu.mm`), and complicate Linux AppImage / Windows ZIP / macOS DMG packaging. Its clean `BuildRunner` non-blocking poll contract is a useful architectural pattern to implement cleanly from scratch under MIT. |
| **[Revivedx/SavageWindRecomp](https://github.com/Revivedx/SavageWindRecomp)** | **MIT** | Retains **Dear ImGui + SDL3 + Vulkan/Metal**, progressively modularizing `runtime/ui/` into focused units: `mods_tab.{h,mm}`, `saves_tab.mm`, `file_size_cache.{h,mm}`, `i18n.{h,mm}` + `i18n/*.inc`, `achievements_ui.{h,mm}`, `benchmark_ui.{h,mm}`, `launch_flags_ui.{h,mm}`, plus pure C UI layout & worker tests. | [`LICENSE`](https://github.com/Revivedx/SavageWindRecomp/blob/main/LICENSE), [`docs/LAUNCHER-SIZE.md`](https://github.com/Revivedx/SavageWindRecomp/blob/main/docs/LAUNCHER-SIZE.md), [`runtime/ui/file_size_cache.h`](https://github.com/Revivedx/SavageWindRecomp/blob/main/runtime/ui/file_size_cache.h), [`runtime/ui/mods_tab.h`](https://github.com/Revivedx/SavageWindRecomp/blob/main/runtime/ui/mods_tab.h), [`runtime/ui/i18n.h`](https://github.com/Revivedx/SavageWindRecomp/blob/main/runtime/ui/i18n.h), `tests/test_ui_layout.c`. | **Highly applicable.** Proves that staying on Dear ImGui + SDL3 avoids dependency bloat while enabling clean modularization. Its **`FileSizeCache`** pattern (single lazy background worker with atomic `generation_` counter, suspension during setup, explicit cancellation on game start, and synthetic unit tests) directly solves PokeV-Recomp's per-frame `rt_game_files_size()` bottleneck. Note: `SavageWindRecomp` still retains a 239 KB `launcher.mm` — PokeV-Recomp should go further by decomposing `launcher.mm` completely into layered modules. |
| **[Simon3Sarkis/super-odyssey-pc-recomp](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp)** | **MIT** | Retains **Dear ImGui + SDL3 + Vulkan/Metal** with a unified semantic design-token header (`theme.h`), shared across start/setup page, F1 menu, `option_rows.mm`, `controls_ui.mm`, and `osk.mm`; separates `setup.{h,mm}`, `prep_window.mm`, `option_notes.h`, `ui_anim.h`, and safe printf translation `tr_fmt()` in `i18n.h`. | [`LICENSE`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/LICENSE), [`runtime/ui/theme.h`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/runtime/ui/theme.h), [`runtime/ui/setup.h`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/runtime/ui/setup.h), [`runtime/ui/i18n.h`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/runtime/ui/i18n.h), [`runtime/ui/option_notes.h`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/runtime/ui/option_notes.h). | **Highly applicable.** Its `struct Theme` semantic token palette (surface tiers, borders, accent states, muted/disabled text, semantic status) shared across launcher and F1 menu is the cleanest MIT-compatible pattern for eliminating the visual split between `launcher.mm`, `menu.mm`, and `option_rows.mm`. |
| **[peiikai/LASRecomp](https://github.com/peiikai/LASRecomp)** | **MIT** | Upstream ancestor of PokeV-Recomp; retains **Dear ImGui + SDL3 + Vulkan/Metal**. Adds `i18n.{h,mm}` (`i18n_fonts_stale`) and `plastic.{h,mm}` (custom Vulkan/Metal shader draw callbacks for Zelda's molded-plastic/paper aesthetic). | [`runtime/ui/i18n.h`](https://github.com/peiikai/LASRecomp/blob/main/runtime/ui/i18n.h), [`runtime/ui/plastic.h`](https://github.com/peiikai/LASRecomp/blob/main/runtime/ui/plastic.h). | **Partially applicable.** Keep the zero-overhead dynamic glyph/stale-atlas model (which PokeV-Recomp already implements via `cjk_font.mm`). **Do NOT adopt `plastic.mm` / `plastic_vk.c` custom shaders**: they are tailored to Zelda's toy-plastic look, add Vulkan/Metal shader maintenance burden, and conflict with PokeV-Recomp's crisp, restrained modern desktop aesthetic (achievable cleanly via standard `ImDrawList` + design tokens). |

### Key Framework Decision: Keep Dear ImGui v1.91.9 + SDL3 + Vulkan/Metal
- **Why NOT migrate to Electron / WebView / Qt / RmlUi / GTK:**
  1. **Zero new dependencies:** Keeps the Windows portable ZIP, Linux AppImage (`glibc 2.35+`), and macOS DMG lean and self-contained without shipping Chromium/Qt/FreeType/RmlUi or duplicating the graphics pipeline.
  2. **Single-window seamless handoff:** Launcher and game share the exact same SDL3 window and Vulkan/Metal device (including in-place `Quit to Start Screen` reboots).
  3. **Direct F1 Settings sharing:** `option_rows.mm`, `controls_ui.mm`, `pad_nav.mm`, `osk.mm`, `cjk_font.mm`, and `ui_text.c` work seamlessly in both launcher and in-game F1 overlay once unified under shared design tokens.
  4. **Zero `GAMELIB_ID` impact:** No player has to recompile their game code.
- **What we change instead:** Replace the 5,380-line monolithic `launcher.mm` with a clean **4-layer C++17 architecture** inside `runtime/ui/launcher/` + shared design tokens in `runtime/ui/design/`, eliminating every blocking UI call, per-frame disk walk, race condition, texture leak, and duplicated widget.

### Test Cases & Failure Modes Adopted from Prior Art
From `SavageWindRecomp` (`docs/LAUNCHER-SIZE.md`) and `super-odyssey-pc-recomp`:
- Synthetic async filesystem worker tests: cancellation mid-walk, stale generation rejection, symlink skipping, suspension during setup, >4 GiB totals, Unicode paths, thread-creation failure fallback.
- Safe format-string translation validation (`test_ui_text.py` already checks `%s`/`%d` parity; extend recursively to all `runtime/ui/launcher/` files).
- Pure C++ layout/state/navigation unit tests runnable headless in CI without a GPU or game dump.

### Prior-Art Review — Gameplay Profiles & Modular Enhancements (Milestone 2 Addition)
Before defining the Gameplay Profiles & Enhancements domain boundary, all four reference repositories were re-inspected specifically for gameplay profile, assist, preset, and code-patch patterns:

| Repository | License | Relevant Precedent | Verified Evidence | Architectural Lesson for PokeV-Recomp |
|---|---|---|---|---|
| **[Revivedx/SavageWindRecomp](https://github.com/Revivedx/SavageWindRecomp)** | **MIT** | Explicitly separates **Accessibility / Assists** (in-game options that never alter game files), **Gameplay tuning** (weather/day-night), **Cheats** (gated behind `-dev` in-game tab), and **Save Profiles** (`save-profiles/<name>/save/` + `save_profile.txt`, with default profile untouched). | [`docs/cheats-and-assists.md`](https://github.com/Revivedx/SavageWindRecomp/blob/main/docs/cheats-and-assists.md), [`docs/save-profiles.md`](https://github.com/Revivedx/SavageWindRecomp/blob/main/docs/save-profiles.md) | Strongly validates our **three-way separation** (Gameplay Enhancements vs Cheats vs Debug Tools) and non-destructive profile switching that never mutates existing saves or game dumps. |
| **[Simon3Sarkis/super-odyssey-pc-recomp](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp)** | **MIT** | Separates runtime settings from build-time **Code Patches** (`exefs/` IPS/IPS32/pchtxt patches folded into `code_patches_id()` at the end of `gamelib_id`) and runtime **Code Mods** (`runtime/codemod.c`). | [`runtime/code_patches.h`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/runtime/code_patches.h), [`runtime/codemod.h`](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp/blob/main/runtime/codemod.h) | Critical warning for PokeV-Recomp: any future gameplay enhancement that operates at runtime (HLE/RomFS overlay) must **never** alter `GAMELIB_ID` unnecessarily, and compatibility per game title/version must be explicit rather than assumed. |
| **[peiikai/LASRecomp](https://github.com/peiikai/LASRecomp)** | **MIT** | Individual QoL HLE hooks (`qol.c`, `quick_pickup.c`, `silent_pickups.c`) and randomizer toggles (`enemy_random.c`), all individually toggled in settings without a higher-level curated profile concept. | [`runtime/hle/qol.c`](https://github.com/peiikai/LASRecomp/blob/main/runtime/hle/qol.c), [`runtime/hle/enemy_random.c`](https://github.com/peiikai/LASRecomp/blob/main/runtime/hle/enemy_random.c) | Useful for runtime hook granularity, but lacks a first-class **Vanilla / Complete Edition / Custom** profile layer to clearly communicate unmodified vs enhanced gameplay. |
| **[Zexyen/Witch-Time](https://github.com/Zexyen/Witch-Time)** | **GPL-3.0** *(incompatible — zero reuse)* | Standalone launcher config (`launcher/src/config.h`) focused on paths and build settings; no gameplay enhancement profile model. | [`launcher/src/config.h`](https://github.com/Zexyen/Witch-Time/blob/main/launcher/src/config.h) | Not applicable (different scope and incompatible license). |

**Chosen PokeV-Recomp Approach:** Define a pure C++17 `GameplayProfile` + `EnhancementRegistry` domain model (`runtime/ui/launcher/domain/gameplay_profile.{h,cpp}`) with dedicated persistence (`gameplay_profiles.ini` in `rt_data_root()`), strict separation from Cheats and Debug Tools, explicit per-game (`Violet` / `Scarlet`) compatibility metadata, and zero runtime or `GAMELIB_ID` impact in Milestone 2.

---

## 2.5 Gameplay Enhancements Architecture (Milestone 2 Design Contract)

The launcher enforces a strict three-way conceptual and architectural separation:

| Concept | Purpose & Ownership | Persistence & Scope | UI Location |
|---|---|---|---|
| **Gameplay Enhancements** | Curated, profile-driven gameplay modifications (e.g., future unified Scarlet/Violet encounters, dual-version Paradox Pokémon access, trade evolution alternatives, encounter/QoL improvements). | `gameplay_profiles.ini` in `rt_data_root()`. **Never mutates user save files.** Independent of Scarlet/Violet installation state; compatibility resolved explicitly per game slot. | Top-level **`Enhancements`** nav section + compact Active Profile status on **`Home`**. |
| **Cheats** | Individual cheat codes, PKHeX offline save-item injections (with automatic backup + `SaveEditGuard`), and ad-hoc runtime cheat overrides (`sv_higher_shiny_rate`, `sv_tera_raid_shiny`, F1 session Trade Evo). | Offline cheats modify the targeted slot's save (`save/` or `save/scarlet/`) via `zaimport --cheat`; runtime cheat toggles live in `larecomp.ini`. Preserved intact. | **`Tools -> Cheats`** (strictly decoupled from Gameplay Profiles). |
| **Debug Tools** | Diagnostics, log viewer, system summary, GPU compatibility flags (`gpu_compat[0..7]`), performance/troubleshooting tools. | Read-only diagnostics + `larecomp.ini` advanced overrides. | **`Updates & Diagnostics`** + **`Settings -> Advanced`**. |

### Gameplay Profile Model (`runtime/ui/launcher/domain/gameplay_profile.{h,cpp}`)
1. **Profiles (`GameplayProfileKind`):**
   - **`Vanilla`**: Original unmodified gameplay experience. Every enhancement resolves to **OFF** regardless of saved custom toggles.
   - **`CompleteEdition`**: Curated collection of enhancements marked `included_in_complete_edition = true` that are compatible with the active game slot.
   - **`Custom`**: User-configurable combination of individual registered enhancements (each evaluated against the active game slot's compatibility).
2. **Enhancement Descriptor (`EnhancementDescriptor`):**
   - `id` (stable kebab-case key, e.g. `"unified-encounters"` when implemented in future milestones)
   - `name`, `description`, `category` (`Encounters`, `Evolution`, `QualityOfLife`, `World`, `Battle`)
   - `GameCompatibility` bitmask (`None`, `Violet = 1 << 0`, `Scarlet = 1 << 1`, `Both = Violet | Scarlet`)
   - `included_in_complete_edition` (`bool`)
   - `requires_restart` (`bool`)
   - **Milestone 2 honesty rule:** In M2, the runtime registry contains **zero** fake or placeholder enhancements. The model, resolution rules, persistence, compatibility filtering, and UI boundary are real and fully unit-tested; concrete enhancements register cleanly in future milestones without rewriting the profile layer.
3. **Profile-to-Enhancement Resolution & Safe Switching:**
   - **Non-destructive Custom storage:** `GameplayProfileConfig` stores `active_profile` AND `custom_enabled_ids` independently. Switching `Custom -> Vanilla -> Custom` restores the user's custom selections without data loss.
   - **Preset protection:** Attempting to toggle an individual enhancement while on `Vanilla` or `CompleteEdition` explicitly transitions the active profile to `Custom` (seeded from the previous profile's effective set) rather than mutating the built-in preset definitions.
   - **Explicit Compatibility Resolution (`resolve_for_slot(GameSlot)`):**
     - Returns a `ResolvedGameplayProfile` snapshot for the requested `GameSlot` (`Violet` or `Scarlet`):
       - `effective_enabled_ids`: enhancements active for this slot.
       - `incompatible_selected_ids`: enhancements selected by the profile/custom map that do **not** support this slot (surfaced explicitly in the UI, never silently treated as active).
       - `is_modified`: `true` iff `active_profile != Vanilla` (and clearly distinguishes `"Vanilla"` vs `"Complete Edition"` / `"Custom"` even when 0 enhancements are registered yet, alongside `effective_active_count`).
   - **Independence from Game Installation State:**
     - `GameInstallation` (installed, version, DLC, build cache, compile state) lives in `LauncherAppState::games[2]`.
     - `GameplayProfileConfig` lives in `LauncherAppState::gameplay_profile` (`gameplay_profiles.ini`), completely decoupled from installation/recompilation state and save folders.
   - **Persistence Format (`gameplay_profiles.ini`):**
     - Simple, human-readable, atomic temp-file-then-rename INI (`version = 1`, `profile = vanilla|complete_edition|custom`, `custom_enabled = id1,id2,...`). Corrupted or missing files fall back safely to `Vanilla` without erroring out launcher startup.

---

## 2. Target 4-Layer Architecture

```mermaid
flowchart TB
    subgraph Presentation["Presentation Layer (runtime/ui/design/ & runtime/ui/launcher/views/, components/)"]
        Shell["AppShell (Sidebar Rail, Header, Status/Task Bar, Toast Stack, Modal Host)"]
        Views["Views: Home · Games · Pokemon · Enhancements · Tools · Settings · Updates & Diagnostics"]
        Comps["Reusable Components: GameSwitcher, Buttons, Inputs, Badges, Cards, Dialogs, Progress"]
        Design["Design System: tokens.h, theme.cpp, icons.cpp, typography.cpp"]
    end

    subgraph Application["Application Layer (runtime/ui/launcher/app/)"]
        State["LauncherState (Immutable UI Snapshots + Selection State)"]
        Ctrl["Workflow Controllers: GameWorkflow, SaveWorkflow, ModWorkflow, CheatWorkflow, PokemonWorkflow, HdTexWorkflow, SettingsWorkflow, UpdateWorkflow"]
        Jobs["Async JobRunner & Cancellation Token Registry + Toast Queue"]
    end

    subgraph Domain["Domain Layer (runtime/ui/launcher/domain/) — Pure C++17, Zero UI/SDL Deps"]
        Entities["GameSlot, GameInstallation, SaveSummary, BackupEntry, ModEntry, CheatSpec/State, PartyMon, PokemonSession (pokemon_data.h), NuzlockeSummary, DiagnosticsSummary"]
        Rules["Validation, PK9 Decryption, Nature/EV/Legality Helpers, Mod Ordering Rules, Prompt Stamp Hash, Cheat State Parsing"]
    end

    subgraph Infrastructure["Infrastructure Layer (runtime/ui/launcher/infra/ & runtime/*.c)"]
        Adapters["ZaImportClient · AssetRunner (zaprompts/zahd) · FileSizeCache · ArchiveTool · SaveLockAdapter · DiagnosticsReader · RenderHost (SDL3 + Vulkan/Metal)"]
        Existing["Existing C/C++ Backends: paths.c · settings.c · gamebuild.c · build_cache.cpp · gamelib.c · save_lock.c · updater.cpp · win_zip.cpp · linkplay.c · sv_battle_tower.c"]
    end

    Presentation -->|"Dispatches Actions / Commands"| Application
    Application -->|"Publishes Immutable Snapshots"| Presentation
    Application -->|"Pure Rules & Models"| Domain
    Application -->|"Async I/O & Subprocesses"| Infrastructure
    Infrastructure -->|"Wraps"| Existing
```

### Strict Dependency Rules (Enforced by Code Review & Compilation Boundaries)
1. **Presentation (`design/`, `components/`, `views/`)** may depend ONLY on Dear ImGui, `design/`, `components/`, `domain/` (read-only types), `app/` (snapshots + action dispatch), and shared UI helpers (`osk.h`, `pad_nav.h`, `cjk_font.h`, `option_rows.h`, `settings.h` `UI_TR`).
   - **FORBIDDEN in Presentation:** `<filesystem>`, `fopen`, `stat`, `opendir`, `plat_spawn`, `pthread_create`, `zaimport` CLI strings, `SaveEditGuard`, or direct mutation of disk files.
2. **Application (`app/`)** orchestrates user workflows, validates preconditions, manages background workers, updates `LauncherState` snapshots under explicit mutexes, and emits notifications/toasts. Never calls ImGui draw functions.
3. **Domain (`domain/`)** is **100% pure C++17** (no ImGui, no SDL3, no `plat_*`, no Vulkan/Metal). Every business rule (PK9 party parsing, cheat quantity clamping/state parsing, Pokémon JSON/edit diffing, mod priority ordering, build job sizing, prompt stamp hashing, Nuzlocke record read-only parsing, diagnostics formatting) lives here so it compiles directly into fast headless unit tests.
4. **Infrastructure (`infra/`)** wraps OS/filesystem/subprocess/graphics concerns behind small, mockable interfaces (`IZaImportClient`, `IGameBuilder`, `ISaveStore`, `IFileSizeScanner`, `IRenderHost`). All macOS Objective-C++/Metal code is isolated to **one** thin file (`infra/render_host.mm`).

---

## 3. Proposed Directory & Module Layout

```text
runtime/ui/
├── launcher.mm                     # Thin C entry facade (~150 lines): LARECOMP_VERSION, rt_version(),
│                                   # larecomp_version(), launcher_run(), launcher_prepare(),
│                                   # launcher_prompts_kick(), launcher_prompts_refresh(), launcher_play_seed()
├── design/
│   ├── tokens.h                    # Semantic color, spacing, radius, typography tokens (dark-first + S/V identity)
│   ├── theme.h / theme.cpp         # Applies tokens to ImGuiStyle + shared color helpers for launcher & F1 menu
│   ├── typography.h / typography.cpp # Unified font stack (DejaVu Sans Regular/Bold + NotoSansSC CJK) & DPI scaling
│   └── icons.h / icons.cpp         # Consistent 16/20px vector icons + authentic Scarlet/Violet split-V emblem
├── launcher/
│   ├── domain/
│   │   ├── game_slot.h             # GameSlot enum (Violet/Scarlet), GameInstallation, ReadinessState, SetupError
│   │   ├── gameplay_profile.h/.cpp # GameplayProfileKind (Vanilla/Complete Edition/Custom), EnhancementDescriptor, GameCompatibility, per-slot resolution & atomic INI persistence
│   │   ├── party_reader.h / .cpp   # Pure C++ Gen 9 SCBlock/PK9 party parser + species_map resolver (replaces launcher.mm slice)
│   │   ├── pokemon_data.h          # Moved/re-exported from runtime/ui/pokemon_data.h (JSON + PokemonSession)
│   │   ├── cheats_model.h / .cpp   # 14 cheat definitions, qty clamp, Shiny Charm state parser, category filter
│   │   ├── mods_model.h / .cpp     # ModEntry, deterministic priority reorder, global + per-slot enable logic
│   │   ├── saves_model.h / .cpp    # SaveSummary, BackupEntry, backup naming & sorting rules
│   │   ├── nuzlocke_reader.h / .cpp # Pure read-only parser for save_0/nuzlocke.txt (for Tools > Nuzlocke card)
│   │   ├── prompts_stamp.h / .cpp  # Prompt version/stamp calculation (replaces launcher.mm slice for xbox tests)
│   │   └── diagnostics_model.h / .cpp # System summary, log tail model, bug-report clipboard formatter
│   ├── infra/
│   │   ├── render_host.h / .mm     # SDL3 window, Vulkan/Metal ImGui frame lifecycle, texture create & DESTROY (fixes leak!), screenshot hook
│   │   ├── file_size_cache.h / .cpp # Lazy async worker with atomic generation counter & cancellation (SavageWind pattern)
│   │   ├── zaimport_client.h / .cpp # Unified subprocess wrapper for XCI/NSP/NUP import, --cheat, --pokemon (with mockable interface)
│   │   ├── asset_runner.h / .cpp   # Unified background manager for zaprompts (icons, raids, units, tower, prompts, xbox) & zahd
│   │   ├── save_store.h / .cpp     # SaveEditGuard + backup creation + import/export/restore + tar archive helper
│   │   ├── mod_store.h / .cpp      # Mod scan, archive/folder install (rejects exefs), safe delete
│   │   ├── font_store.h / .cpp     # Cross-platform Nintendo Switch font detection/import (fixes Windows `\` bug!) & revert
│   │   ├── game_files_store.h / .cpp # Package/keys discovery (.nup/.xci/.nsp/extracted), romfs copy, safe delete, cache clear
│   │   └── prepare_cli.h / .cpp    # Headless `--prepare` RecompLauncher workflow (extracted cleanly from launcher.mm:5081-5380)
│   ├── app/
│   │   ├── job_runner.h / .cpp     # Single-flight / keyed async worker pool with progress, cancellation & clean shutdown join
│   │   ├── notifications.h / .cpp  # Non-blocking toast queue + persistent inline alerts
│   │   ├── launcher_state.h        # Complete UI-readable snapshot state (zero hidden function-local statics!)
│   │   ├── launcher_controller.h / .cpp # Top-level action dispatcher, tab routing, drag-and-drop router, Play/onboarding gate
│   │   ├── game_workflow.h / .cpp  # Setup, import, cancellable compile, fixed Recompile, DLC check, Violet/Scarlet switching
│   │   ├── pokemon_workflow.h / .cpp # Async catalog/list/debounced-check/transactional-apply + icon texture LRU/cleanup
│   │   ├── cheat_workflow.h / .cpp # Async shiny_charm query & async cheat apply (fixes permanent lockout & UI freeze!)
│   │   ├── save_workflow.h / .cpp  # Async save scan, import, export, restore (fixes UI freeze!)
│   │   ├── mod_workflow.h / .cpp   # Async mod install/delete, reorder, per-game toggles
│   │   ├── hd_tex_workflow.h / .cpp # zahd lifecycle, disk-space pre-check, async delete
│   │   └── update_workflow.h / .cpp # Thin adapter over existing updater.h snapshot/commands + recovery gate
│   ├── components/
│   │   ├── primitives.h / .cpp     # Buttons (Primary/Secondary/Ghost/Danger), Cards, Badges, SectionHeader, Divider, EmptyState
│   │   ├── inputs.h / .cpp         # TextField (always wraps ui_input_text/OSK!), SearchBar, Stepper, Toggle, SearchablePicker
│   │   ├── game_switcher.h / .cpp  # ONE unified Scarlet/Violet switcher (full nav support!) replacing 5 copies
│   │   ├── dialogs.h / .cpp        # StandardModal, ConfirmDestructiveModal (with Esc + Gamepad B!), OnboardingModals
│   │   ├── progress.h / .cpp       # DeterminateBar, StepChecklist, Spinner, CancellableTaskBanner
│   │   └── toast_overlay.h / .cpp  # Non-blocking bottom-right toast stack
│   └── views/
│       ├── app_shell.h / .cpp      # Left sidebar rail, responsive collapse, header, bottom task/status bar, shortcuts
│       ├── home_view.h / .cpp      # Primary Dashboard (Hybrid B+A: split hero + 65/35 workspace + active Gameplay Profile)
│       ├── games_view.h / .cpp     # Scarlet & Violet cards, Setup/Import/Compile/Cancel, Saves sub-section, Fonts/Files
│       ├── pokemon_view.h / .cpp   # Split-pane Party + PC Boxes browser & PKHeX Editor
│       ├── enhancements_view.h/.cpp # Gameplay Profiles (Vanilla/Complete Edition/Custom) & modular enhancements boundary
│       ├── tools_view.h / .cpp     # Sub-tabbed workbench: Mods · Cheats · Battle Tower · HD Textures · Nuzlocke
│       ├── settings_view.h / .cpp  # Categorized Settings (General, Graphics, Performance, Controls, Audio, Link Play, Advanced)
│       └── updates_diag_view.h / .cpp # Updates + Markdown Release Notes, Diagnostics/Logs viewer, About & Credits
├── menu.mm / menu.h                # In-game F1 overlay (adopts shared design/theme tokens; runtime behavior preserved)
├── option_rows.mm / .h             # Shared 2-pane settings rows (styled via design/tokens.h instead of hardcoded kGold)
├── controls_ui.mm                  # Shared Controls UI (preserved)
├── updater.cpp / .h, win_zip.cpp / .h # Preserved intact (PR #63 exception — no core redesign!)
├── cjk_font.mm / .h, pad_nav.mm / .h, osk.mm / .h # Shared input/font helpers (preserved & cleaned up)
```

---

## 4. Explicit UI <-> Backend Contracts & Async Execution Model

### 4.1 Eliminating Every UI-Thread Freeze & Per-Frame Disk Walk
Every blocking operation and per-frame disk probe identified in `REFACTORING_BASELINE.md` §7.2 moves to a clean async/cached boundary:

| Operation | Current Behavior (Broken/Slow) | Target Architecture |
|---|---|---|
| Game directory size (`rt_game_files_size`) | Full recursive disk walk **every frame** on `Files` tab | **`FileSizeCache`** per slot (`violet`/`scarlet`): lazy background scan with atomic generation counter, suspended during setup/build, invalidated on setup/delete/cache-clear. |
| Game installation & DLC status (`check_game_files`, `tree_stat`, `aoc/`) | Polled on disk **every frame** on `Play` / `Cheats` / `Files` | Cached in `LauncherState::games[2]` and `saves[2]`; refreshed on startup, slot switch, window focus gain (`SDL_EVENT_WINDOW_FOCUS_GAINED`), and workflow completion. |
| `cheats_apply()` & `cheat_refresh_shiny()` | Blocks UI thread on `zaimport` + full `save_0` backup copy | **`CheatWorkflow`** runs on `JobRunner`; UI shows inline loading spinner on affected row/button and disables conflicting save writes until completion; never locks out after setup (`g_busy` vs `g_job` bug fixed!). |
| `import_save()` / `save_restore()` / `save_export()` | Blocks UI thread running `tar` & recursive file copy | **`SaveWorkflow`** runs on `JobRunner` with determinate/indeterminate progress; refreshes save summary + party preview + invalidates Pokémon/Cheat caches on verified success. |
| `rt_remove_game_files()` / `plat_remove_tree("textures/hd")` / `plat_remove_tree("mods/...")` / `build_cache_clear()` | Blocks UI thread deleting up to 18,000 files (~30 GB) | Async `JobRunner` task showing active progress toast/banner; blocks conflicting operations on that target until complete. |
| `xbox_layout_before_play()` | Blocks UI thread 1–2 s on Play click | Async pre-launch preparation step with brief `"Preparing battle button layout..."` overlay, then hands off cleanly to `boot()`. |
| `party_load()` & PNG sprite decode | Synchronous 64 MB save decrypt + `SDL_LoadPNG` on UI thread | Background save parse -> small `PartySnapshot` published atomically; PNGs decoded off-thread to RGBA buffers, uploaded on UI thread (budgeted <= 6 textures/frame), **and destroyed cleanly via `RenderHost::destroy_texture()`** when cleared or on launcher exit (fixes GPU/descriptor leak!). |
| Game Recompilation & Cancel | Cancel unreachable; Recompile button broken | `GameWorkflow` passes `std::atomic<bool> cancel_requested` to `gamebuild_run()`; busy view exposes explicit **"Cancel build"** button (preserving completed `.o` objects for resume). **"Recompile game"** properly sets `busy = true`, removes only `lasgame.*`/`.id`, and runs `build_game_code()` directly without re-running `find_game()`. |
| `updater.cpp` | Already cleanly decoupled (`UpdaterSnapshot` polling) | Kept intact! Wrapped by thin `UpdateWorkflow` for consistent status banners, Markdown release notes panel, and Windows recovery gate. |

### 4.2 Concurrency & Data-Safety Guarantees
- **Single Save-Mutation Mutex + `SaveEditGuard`:** All save-mutating workflows (`SaveWorkflow`, `CheatWorkflow`, `PokemonWorkflow`) share a per-slot `save_busy[2]` gate in `LauncherController` AND acquire OS-level `save_lock_edit(save_root)` inside the worker thread. Two edits can never race on the same save folder, and editing while a game process holds `save_lock_game()` fails gracefully with a localized message.
- **No Detached Orphan Threads on Exit:** `JobRunner` tracks active worker `std::thread`s (unlike current detached `pthread_t`s). On `SDL_EVENT_QUIT` or Play handoff, `JobRunner::shutdown()` signals cancellation tokens and joins background workers cleanly (while `zahd` pauses cleanly via `hd_stop(false)` and `updater_shutdown()` joins updater threads).
- **No Unsynchronized Cross-Thread `std::string`s:** All worker-to-UI state transitions copy into a mutex-protected snapshot (or lock-free atomic struct) read once per frame at the top of `AppShell::render()`.

### 4.3 Shared Launcher <-> F1 Menu Boundary
- **Unified Design Tokens:** Both `runtime/ui/launcher/` and `runtime/ui/menu.mm` / `option_rows.mm` include `runtime/ui/design/tokens.h` and `theme.h`. The F1 overlay keeps its familiar compact 2-pane in-game layout and zero-overhead draw-data reuse cache, while visually matching the launcher's neutral obsidian surfaces, crisp borders, and restrained accents.
- **Settings Rendering in Launcher:** Rather than embedding `menu_tabs_draw()` as an opaque sub-tab-bar inside another tab bar (tab-in-tab anti-pattern!), we expose clean per-category draw functions (or a shared settings section API over `option_rows.h` + `controls_ui.mm` + `linkplay_settings.h` + `sv_battle_tower.h`) so Launcher `Settings` renders a native single-level category sidebar (`General`, `Graphics`, `Performance`, `Controls`, `Audio`, `Link Play`, `Advanced`) using the **exact same `g_settings` fields and `option_rows` widgets** as F1 — zero duplicated setting definitions!
  - Bonus fix included cleanly: expose `Video > Dynamic resolution` (`g_settings.game_drs`) and `Video > Game mode` (`g_settings.opmode`) pre-launch (`!in_game || g_za_frame_hook`) so players can configure them before starting the game.
- **In-Place Reboot Game-Switch Guard:** Because `runtime/main.c` (`g_romfs_dir`) and `runtime/gamelib.c` (`gamelib_load()`) are currently one-shot per process, if the user returned to the Start Screen from a running game (`boot_count > 0`) and switches between Violet and Scarlet before clicking Play, `LauncherController` saves `g_settings.active_game` and invokes `rt_paths_restart()` so the newly selected game boots cleanly with the right RomFS, `lasgame`, and Link Play LCID — protecting users from cross-game contamination without modifying sensitive game runtime code!

---

## 5. Build System, Cross-Platform & `GAMELIB_ID` Plan

### 5.1 `Makefile` Changes (Zero Impact on `GAMELIB_ID`)
- Expand `UI_SRC` / `UI_OBJ` cleanly to include modular subdirectories:
  ```makefile
  LAUNCHER_CPP := $(wildcard runtime/ui/design/*.cpp runtime/ui/launcher/*/*.cpp)
  LAUNCHER_MM  := $(wildcard runtime/ui/launcher/infra/*.mm)
  UI_SRC       := $(wildcard runtime/ui/*.mm) $(wildcard runtime/ui/*.cpp) $(LAUNCHER_CPP) $(LAUNCHER_MM)
  ```
- Pass `$(OSFLAGS)` consistently to `runtime/ui/%.cpp` and `runtime/ui/launcher/%.cpp` on Windows (`-DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_FILE_OFFSET_BITS=64`).
- **Keep `GAMELIB_SRCS` (`Makefile:124-126`) 100% untouched** and add a CI/test check verifying `GAMELIB_ID` is unchanged.
- **Keep `#define LARECOMP_VERSION` in `runtime/ui/launcher.mm`** so `Makefile:292`, `dist-linux.sh`, `dist-macos.sh`, `bundle_macos.sh`, and `package.sh` continue extracting the release tag seamlessly.

### 5.2 Cross-Platform Commitments
- **Linux (Primary Validation Target):** All new C++17 modules compile cleanly with `clang++ -std=c++17` against glibc 2.35+ and Vulkan 1.3; zero Windows/macOS headers outside `infra/`. Preserves `~/.local/share/pokev-recomp`, AppImage `$APPIMAGE` updater, `APPIMAGE_EXTRACT_AND_RUN`, and `bsdtar`/`tar` fallback.
- **Windows:** Preserves portable `<exe_dir>` layout, `PokeV-Recomp-updater.exe` flow, `win_zip.cpp`, `zahd`, and fixes `font_store.cpp` path separator handling (`std::filesystem::u8path` for Unicode paths).
- **macOS (Experimental):** Isolates all Objective-C++/Metal/ImageIO calls into `infra/render_host.mm` (`#ifdef __APPLE__`); fixes `metal.m` launcher fullscreen consistency if approved as a minimal 1-line platform fix.

---

## 6. Testing & Lockstep Migration Architecture

### 6.1 Test Pyramid for the Refactored Launcher
1. **Domain Unit Tests (Headless C++17, zero GPU/SDL):**
   - `test_launcher_domain.cpp`: `GameSlot` & readiness state machine, `PartyReader` (Gen 9 PK9 decryption & Violet/Scarlet isolation), `CheatsModel` (qty clamp, Shiny Charm state parsing, category filters), `ModsModel` (priority order, global + per-slot Violet/Scarlet masking, UTF-8 badge safety), `SavesModel` (backup sorting & collision naming), `NuzlockeReader` (version 2 + FNV-1a verification & damaged-file handling), `PromptsStamp`, `DiagnosticsModel`.
2. **Infrastructure & Async Worker Tests (Isolated Temp Directories):**
   - `test_file_size_cache.cpp`: synthetic directory trees, cancellation mid-scan, generation counter stale-result rejection, symlink skip, suspension, Unicode filenames.
   - `test_job_runner.cpp`: concurrent submission, single-flight coalescing, cancellation, error propagation, clean join on shutdown.
   - `test_zaimport_client.cpp` & `test_save_store.cpp`: mocked `zaimport` scripts verifying CLI args, JSON error parsing, `SaveEditGuard` locking, automatic backup before mutation, rollback/untouched save on failure.
   - `test_font_store.cpp`: Windows `\` and POSIX `/` paths, Unicode paths, valid/invalid font extensions.
3. **Application Workflow & Failure-Scenario Tests (Mocked Infra, Temp Dirs):**
   - `test_launcher_workflows.cpp`:
     - Missing game files / foreign game dump (PLA/LA/ZA refused by name) / invalid build ID.
     - Interrupted recompilation -> resume preserves objects; explicit Cancel sets cancel flag & leaves resumable state; Recompile clears only `lasgame.*`/`.id` and triggers rebuild.
     - Failed game launch / `updater_is_recovery_blocked()` disables Play.
     - Corrupted `larecomp.ini` / missing keys -> graceful defaults.
     - Permanent Cheats lockout regression test (run setup -> complete -> verify Cheats remain unlocked!).
     - Scarlet/Violet save & config isolation across every workflow (Home, Games, Pokémon, Cheats, Mods).
     - Notification accuracy: error returns NEVER emit success toast.
4. **Presentation / Navigation / Localization Tests:**
   - `test_ui_text.py` (extended recursively to `runtime/ui/design/` and `runtime/ui/launcher/`): 100% EN/PT/ES/ZH parity, printf specifier match, zero orphaned keys, `NotoSansSC` glyph coverage.
   - `test_launcher_nav.cpp` / static audit: zero duplicate ImGui IDs, every custom interactive control passes `ImGuiButtonFlags_EnableNav`, every text input uses `ui_input_text()` (OSK support), every modal handles `Esc` + `GamepadFaceRight`.
5. **Lockstep Upgrade of Existing Source-Grepping Tests:**
   - During Milestones 1–3, upgrade `test_cheats.py`, `test_team_isolation.py`, `test_pokemon_tab.py`, `test_edit_lock.py`, `test_game_identity.py`, `test_recomplauncher.py`, `test_hd_pack.py`, `test_scarlet_support.py`, `test_global_settings_shared_mods.py`, and `test_xbox_attack_launcher.py` from slicing `launcher.mm` text to compiling/testing the real modular headers and workflows directly — and hook the 4 currently unhooked local tests into `.github/workflows/ci.yml`!

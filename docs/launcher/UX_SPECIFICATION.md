# PokeV-Recomp Launcher — UX Specification & Implementation Plan (Milestone 0)

> **Status:** Approved UX Specification (Updated for Milestone 2 — Hybrid B+A Direction & Gameplay Enhancements IA)  
> **Non-Negotiable Guarantee:** 100% of existing PokeV-Recomp launcher features verified in `REFACTORING_BASELINE.md` are preserved with explicit locations and intact backend behavior.

---

## 1. Information Architecture & Primary Navigation

### Why Left Sidebar Rail Replaces the 8-Tab Flat Top Bar
The existing top bar crowds **8 unrelated flat tabs** (`Play`, `Mods`, `Saves`, `Pokémon`, `Cheats`, `Settings`, `Files`, `About`) plus a logo, version, and 4-language switch into a single 64 px horizontal strip — and then embeds a *second* 6-tab horizontal bar inside `Settings` (tab-in-tab anti-pattern).

The redesigned launcher adopts a cohesive **7-section left sidebar rail** with a single persistent game-identity switcher, grouping related workflows logically while keeping Play one click away at all times and cleanly separating **Gameplay Enhancements**, **Cheats** (under Tools), and **Debug Tools** (under Updates & Diagnostics / Settings > Advanced):

```text
+----------------------+------------------------------------------------------------------+
| [V] PokeV-Recomp     |  VIEW HEADER (Title, Contextual Game Target or Quick Actions)    |
|     v0.25.0          |------------------------------------------------------------------|
|----------------------|                                                                  |
| [ Violet | Scarlet ] |                                                                  |
|----------------------|                                                                  |
| > Home               |                  MAIN VIEW WORKSPACE                             |
|   Games              |          (Clean neutral obsidian canvas #0E1116,                 |
|   Pokémon            |           Hybrid B+A layout or split-pane)                       |
|   Enhancements       |                                                                  |
|   Tools              |                                                                  |
|   Settings           |                                                                  |
|   Updates & Diag     |                                                                  |
|                      |                                                                  |
|----------------------|                                                                  |
| [Globe] EN | PT...   |                                         [Non-blocking Toasts]    |
+----------------------+------------------------------------------------------------------+
| (*) Active status / background task progress    |   Update status / v0.25.0 Up to date  |
+-------------------------------------------------+---------------------------------------+
```

- **Responsive Behavior:** At window widths `< 1100 px`, the `220 px` sidebar smoothly collapses to a `68 px` icon rail with hover/focus labels so 1024 px and Steam Deck (`1280x800`) viewports retain full workspace width.

---

## 2. Complete Feature Preservation Map (Old -> New)

Every single feature inventoried in `REFACTORING_BASELINE.md` §5 is mapped explicitly below:

| Existing Location (`v0.25.0`) | Feature | New Location | Notes / Fixes Included |
|---|---|---|---|
| `Play` tab (selector) | Active Violet / Scarlet game selector | **Sidebar Switcher** + **Home** + **Games** | Unified `GameSwitcher` component (keyboard/gamepad accessible) |
| `Play` tab (ready view) | Prominent Play button, readiness, version/DLC chips, mod count, save timestamp | **Home** | Primary hero; onboarding modals (`##videorec`, `##aspect`, `##units`, `##menutip`) preserved |
| `Play` tab (`Your Team`) | 6-slot Gen 9 PK9 party preview + RomFS sprites | **Home** (compact team strip with `"Open in Pokémon ->"` link) | Off-thread save parse + proper GPU texture cleanup |
| `Play` tab (setup / busy / recompile) | Initial setup (`.nup`/`.xci`/`.nsp`+keys/extracted), drag-drop, build progress, Rebuild, Recompile | **Home** (primary CTA routes to Setup/Build) + **Games** (full management) | **Fixes broken "Recompile game"** & **adds working "Cancel build" button** |
| `Play` tab (recovery banner) | Interrupted Windows update recovery blocker | **Home** (blocking alert banner) + **Updates & Diagnostics** | Play remains strictly disabled while `updater_is_recovery_blocked()` |
| `Files` tab (left pane) | Per-game installation details, size, DLC count, Open folder, Clear build cache, Delete files | **Games** (per-game Scarlet/Violet cards) | Async `FileSizeCache` (zero per-frame disk walk!) & async delete |
| `Files` tab (right top) | Shared Nintendo Switch Game Fonts (import `.bfttf`/`.ttf`, revert to substitute) | **Games** -> **Shared Assets** panel | **Fixes Windows `\` path separator bug** |
| `Saves` tab | Independent Violet/Scarlet saves inspect, Import (folder/zip/drag-drop), Export `.zip`, dated Backups list & Restore, Open folder | **Games** -> **Saves & Backups** sub-tab (also quick-linked from Home & Pokémon) | Runs async on `JobRunner`; preserves `SaveEditGuard` + auto-backup |
| `Pokémon` tab | Party + 32 PC Boxes browser, PKHeX Editor, search + Shiny/Illegal filters, live debounced `--check`, legality issues, Egg/Locked guards, batch Undo/Save | **Pokémon** (dedicated top-level section) | Preserves full `zaimport --pokemon` contract, `SaveEditGuard`, auto-backup; adds unmistakable active-slot banner |
| `Mods` tab | Shared `mods/` library, priority Up/Down, global + Violet/Scarlet toggles, archive/folder/drag-drop install (rejects `exefs`), PKG Traduções PT-BR card, Delete | **Tools -> Mods** | Fixes UTF-8 2-char badge slicing; async delete |
| `Cheats` tab | 11 PKHeX quantity cheats (`1-999`, `±10`, inline edit, category batch apply), Shiny Charm toggle (Paldea Dex lock), `Higher Shiny Rate`, `Tera Raid Shiny` | **Tools -> Cheats** | **Fixes permanent post-setup lockout bug**, async execution, OSK on search/qty, clear Offline-Save vs Runtime separation + note pointing to F1 Trade Evo cheat |
| `Settings > Battle Tower` | Battle Tower toggle, difficulty (Climb/UU/OU/Ubers/AG), W/L record, streak, last loss, Reset stats, `battle_tower_kick()` | **Tools -> Battle Tower** | Promoted out of Settings into Tools (also remains in in-game F1 menu) |
| `Files` tab (right bottom) | HD Textures (`zahd`) status, disk-space confirm modal, progress/ETA, Pause/Continue, Delete | **Tools -> HD Textures** | Async delete; clearly labeled Windows-bundled / source-checkout on Linux |
| *(In-game F1 only)* | Nuzlocke run status & `Nuzlocke Watermark` | **Tools -> Nuzlocke** *(new read-only viewer + watermark toggle)* | Pure read-only view of `<save_root>/save_0/nuzlocke.txt`; explains runs start in-game on new adventure (no runtime changes!) |
| `Settings` tab (`menu_tabs_draw`) | Controls, Video, Audio, Game (Language, Pokédex Units, Fast Forward), Link Play, Compatibility | **Settings** (7 clean categories: **General**, **Graphics**, **Performance**, **Controls**, **Audio**, **Network / Link Play**, **Advanced**) | Eliminates tab-in-tab nesting; exposes `Dynamic resolution` & `Game mode` pre-launch; shares `option_rows` & `controls_ui` with F1 |
| Top bar language pill | `PT \| EN \| ES \| 中文` live UI language switcher | **Sidebar Footer** + **Settings -> General** | Live atlas rebuild + PKHeX catalog reload preserved |
| Bottom bar + `##updnotes` + `About` | GitHub Update check, prerelease channel, Markdown release notes, Download/Cancel, SHA-256 verify, Install & Restart, Open Logs folder, GitHub/Issues links, Attributions | **Updates & Diagnostics** (3 sub-tabs: **Updates**, **Diagnostics & Logs**, **About**) + persistent compact bottom status bar | Preserves `updater.cpp` intact; adds safe-to-interrupt messaging, copyable system summary & read-only log tail |

---

## 3. Detailed Screen Specifications

### A. Home (Primary Dashboard — Approved Hybrid B+A Layout)
*Goal: One focused, calm launchpad — zero clutter, immediate confidence that the right game and gameplay profile are ready to play.*

```text
+------------------------------------------------------------------------+
| [3px Violet/Scarlet strip]                                             |
|  POKÉMON VIOLET                          |  SESSION SUMMARY            |
|  [v4.0.0] [DLC Installed] [• Ready]      |  Last Save      Today 21:14 |
|                                          |  Active Mods      3 enabled |
|  [ ▶ Play ] [ Recompile ] [ Folder ]     |  Gameplay Profile  Vanilla  |
+------------------------------------------------------------------------+
|  [Optional Alert Banner: Update recovery required / Rebuild needed /   |
|   Interrupted build can be resumed / Setup required]                   |
+------------------------------------------------------------------------+
|  ACTIVE PARTY (65%)            [Manage ->] |  QUICK ACTIONS (35%)      |
|  +-----------+ +-----------+ +-----------+ |  > Saves & Backups     -> |
|  | [spr] Mon | | [spr] Mon | | [spr] Mon | |  > Gameplay Profile    -> |
|  | Lv. 78    | | Lv. 82    | | Lv. 76    | |  > Mods (3 on)         -> |
|  +-----------+ +-----------+ +-----------+ |  > Cheats              -> |
|  +-----------+ +-----------+ +-----------+ |  > Settings            -> |
|  | [spr] Mon | | [spr] Mon | | + Empty   | |                           |
|  | Lv. 75    | | Lv. 80    | |           | |  • Status / Update note   |
|  +-----------+ +-----------+ +-----------+ |                           |
+--------------------------------------------+---------------------------+
```

- **Active Gameplay Profile on Home:** Shown cleanly inside the split hero's **Session Summary** column (`Vanilla` in neutral muted/success tone, `Complete Edition` or `Custom (N active)` in distinct info/accent badge) with one-click navigation to **Enhancements** — immediately visible without overwhelming Home.
- **Real Data Only:** Last Save timestamp, Active Mods count, Active Party slots, and Active Gameplay Profile are populated exclusively from real local state; empty states are shown honestly when no save or installation exists.

- **State Variants on Home:**
  1. **Not Set Up:** Hero displays concise setup prompt for the selected game (`Pokémon Violet 4.0.0` or `Pokémon Scarlet 4.0.0`), supported formats (`.nup`, extracted `exefs`+`romfs`, or `.xci`/`.nsp`+`prod.keys`), drag-and-drop dropzone, `"Choose folder..."`, and primary `"Set up the game"` CTA.
  2. **Setting Up / Compiling (`busy`):** Hero transforms into a clean progress card with the 3-step checklist, live progress bar + percentage, active step detail, and **"Cancel build"** button (explaining completed objects are preserved).
  3. **Needs Rebuild (after app update or interrupted build):** Hero shows `"Game code rebuild required"` (or `"Resume interrupted build"`) with primary `"Compile now"` / `"Resume build"` button.
  4. **Update Recovery Blocked:** Prominent `status_danger` banner above disabled Play button with direct **"Run Update Recovery"** action.
  5. **Ready:** Hero Play CTA + compact 6-slot Your Team strip (or clean empty state when no save exists yet) + subtle quick-access row.

---

### B. Games (Scarlet & Violet Management, Saves & Shared Assets)
*Goal: Complete, isolated management of both games without ever mixing saves or game directories.*

- **Sub-tabs:** `Installations` | `Saves & Backups` | `Shared Assets`
- **1. Installations:**
  - Two structured cards (**Pokémon Violet** with subtle Violet 3 px left strip, **Pokémon Scarlet** with subtle Scarlet 3 px left strip) side by side on wide windows (stacked `< 1000 px`).
  - Each card displays:
    - Status badge (`Ready`, `Needs Rebuild`, `Not Installed`, `Foreign Files Refused`)
    - Version (`4.0.0`), DLC badge (`2 DLC packages` or `No DLC`), Install path (`extracted` / `games/violet` / `games/scarlet`), Storage size (async `FileSizeCache`: `"Calculating..."` -> `"9.92 GB"`), Shared cache reuse note (`cache/objects`).
    - Actions: `"Set as Active"`, `"Set up / Change folder"`, `"Recompile"` (fixed!), `"Clear build cache"`, `"Open folder"`, `"Delete files"` (danger confirm).
    - Inline setup/import dropzone & failure card (when setup fails, showing `fail_head` + sanitized `detail` + `fail_hint`).
- **2. Saves & Backups:**
  - Explicit `GameSwitcher (ScopedTarget)` + bold **Isolation Banner** (`"Showing saves for Pokémon Scarlet · save/scarlet/save_0"`).
  - Left column: Current Save summary card (last modified, size, path, Nuzlocke badge if `nuzlocke.txt` present), actions (`Import save...`, `Export (.zip)`, `Open folder`), drag-and-drop hint for JKSV/emulator folders & `.zip`.
  - Right column: Scrollable dated Backups list (`backup-YYYYMMDD-HHMMSS`) with timestamp, size, and `"Restore"` (opens destructive-safe confirmation noting current save is backed up first).
- **3. Shared Assets:**
  - **Nintendo Switch Game Fonts:** Status of text & button icon fonts, `"Import fonts..."` (cross-platform multi-file picker), `"Use substitute font"` (confirm).
  - **Data Folder (Read-only Info in Milestone 3):** Displays current `rt_data_root()` and `"Open data folder"`. *(Note: `rt_data_move()` UI stays gated/deferred until `paths.c` `DATA_ENTRIES[]` includes `mods/`, `screenshots/`, `aoc/`, `textures/`, `linkplay.ini`, and `battle_tower.ini`.)*

---

### C. Pokémon (Party, PC Boxes & PKHeX Editor)
*Goal: Clear, safe, responsive Pokémon management preserving 100% of `PKHeX.Core` rules.*

- **Header:** `"Pokémon"` + `GameSwitcher (ScopedTarget)` + **Isolation Target Pill** (`"Violet · save/save_0"` or `"Scarlet · save/scarlet/save_0"`) + Save status indicator (`"No unsaved changes"` vs `"3 unsaved edits — backup will be created on Save"`).
- **Split-Pane Layout (Left ~42% Browser | Right ~58% Editor):**
  - **Left Browser:**
    - Search bar (`ui_input_text()` with OSK) + filter chips (`Shiny`, `Not legal`, `Clear`).
    - **Party (6 slots):** Dedicated compact row with sprite, level, shiny sparkle, illegal red dot, dirty amber dot.
    - **PC Boxes (6×5 grid):** Prev/Next box arrows + searchable box dropdown (`Box 1 (18)`), or paginated search results when filter active.
  - **Right Editor (Read-Only vs Modifying Distinction):**
    - Read-only states (empty slot, **Egg**, **Competition-Locked Box Slot**, or **Save locked by running game**) render an explicit read-only info banner and disable mutating fields.
    - Editable Pokémon displays: 72 px sprite, nickname/species, colored Type pills, OT/Origin metadata, live debounced (`350 ms`) **Legality Badge** (`Checking...` / `Legal` / `Not legal`).
    - Structured form groups: Identity (Nickname, Level, Shiny), Traits (Nature, Mint, Ability, Held Item, Tera Type, Poké Ball), Moves (`Show illegal moves` explicit warning toggle + 4 searchable move pickers with Physical/Special/Status icon, Type, PP), Stats (6-column IV/EV/Stat table with clickable mint headers, right-click max EV, `Max IVs`, `Clear EVs`, `total/510`).
    - Scrollable Legality Issues box.
    - Sticky Footer: `"Undo this Pokémon"`, `"Undo all (N)"`, primary `"Save changes"` (acquires `SaveEditGuard` -> auto-backup -> `zaimport --pokemon --apply` -> verifies exit 0 -> clears dirty state & shows toast).

---

### D. Gameplay Enhancements (Profiles & Modular Enhancements)
*Goal: Give players a first-class, transparent way to choose between unmodified Vanilla gameplay, a curated Complete Edition experience, or a Custom enhancement mix — strictly separated from Cheats and Debug Tools.*

- **Profile Selector Bar (3 cards / segmented options):**
  - **Vanilla:** Original Pokémon Scarlet & Violet experience with zero gameplay enhancements enabled.
  - **Complete Edition:** Curated collection of compatible enhancements for an expanded Scarlet/Violet experience.
  - **Custom:** User-configurable mix of individual enhancements (switching away to Vanilla and back to Custom preserves prior custom selections).
- **Active Game Context Pill:** Clearly displays the currently selected game (`Pokémon Violet` or `Pokémon Scarlet`) and evaluates each enhancement's explicit `GameCompatibility` (`Violet & Scarlet`, `Violet only`, `Scarlet only`). Enhancements incompatible with the active game are flagged clearly and never silently treated as active.
- **Modular Enhancement List (Future Milestones):** Structured list grouped by category (Encounters, Evolution, Quality of Life, World, Battle) showing name, concise description, compatibility badge, and individual toggle. Toggling an individual item while on `Vanilla` or `Complete Edition` switches cleanly to `Custom` without mutating presets.
- **Milestone 2 Boundary State:** In M2, the profile selector and persistent `gameplay_profiles.ini` configuration are live and exposed on Home, while the enhancement list displays an honest empty state (`"No gameplay enhancements are registered in this build yet"`) with zero fake toggles, plus clear navigation links to **Tools → Cheats** and **Updates & Diagnostics** reinforcing the three-way separation.

---

### E. Tools (Centralized Utility Workbench)
*Goal: Keep game utilities organized and off the Home dashboard.*

Sub-tabs inside **Tools**: `Mods` | `Cheats` | `Battle Tower` | `HD Textures` | `Nuzlocke`

1. **Mods:**
   - Top bar: `"N of M enabled"`, `"Install archive..."`, `"Install folder..."`, `"Open mods folder"`.
   - Compact **PKG Traduções (PT-BR)** info banner (hidden when PT-BR mod is detected, preserving download + site links).
   - Ordered mod list (top = highest priority): Drag-and-drop zone + rows showing mod name, file count/status, independent **Violet** & **Scarlet** enable pills, Global switch, Move Up/Down arrows, Delete (`Trash` -> confirmation).
2. **Cheats:**
   - Explicit **Game Target Switcher** + Save Status Banner (`"Target save: Pokémon Violet · save/save_0"` or warning if no save exists).
   - **Clearly separated into two visual sections:**
     - **Offline Save Cheats (`PKHeX.Core`, automatic backup before write):** Category filter pills (`All`, `Items`, `Training`, `TMs`, `Key Items`), search bar (`ui_input_text`), `"Apply all in category"` button, 11 quantity rows (`-10` / clickable inline `ui_input_text` `1–999` / `+10` / `Apply`), and **Shiny Charm** toggle row with live async query state & Paldea Pokédex-complete lock explanation.
     - **Runtime Gameplay Cheats (`larecomp.ini`, never modifies save):** `Higher Shiny Rate` toggle (`sv_higher_shiny_rate`), `Tera Raid Shiny Cheat` toggle (`sv_tera_raid_shiny`, triggers `raid_tables_kick()`), plus subtle info note: *"Trade Evolution → Level Evolution is session-only and available in-game via F1 → Cheats."*
3. **Battle Tower:**
   - Enable toggle (`battle_tower`, applies next launch), Difficulty selector (`Climb`, `UU`, `OU`, `Ubers`, `Anything Goes`), Trainer Pack status (`Ready` / `Building...` / `Custom sets loaded`), `"Open custom sets folder"` (`battle_tower_teams.txt`), Win Streak & Tier W/L Record table, Last Loss summary, and `"Reset statistics"` (confirmation modal).
4. **HD Textures:**
   - Status badge (`Ready`, `Creating X% (ETA)`, `Paused`, `Incomplete`, `Incompatible hash — rebuild needed`, `Not bundled on this OS`), determinate progress bar, description, `"Create HD textures"` / `"Continue"` (opens disk-space check confirmation modal) / `"Pause"`, `"Delete HD textures"` (async delete with confirmation).
5. **Nuzlocke (Read-Only Companion):**
   - Scoped to selected game slot; parses `<save_root>/save_0/nuzlocke.txt` read-only.
   - If active run: shows Run Status (`Active` / `Game Over` / `Given up`), Dead count, Areas used, Families caught, and recent event log.
   - Includes `Nuzlocke Watermark` toggle (`g_settings.nuzlocke_watermark`) and concise note explaining Nuzlocke mode is opted into in-game when starting a new adventure.

---

### E. Settings
*Goal: Clean single-level category navigation without exposing low-level Vulkan workarounds to newcomers.*

Vertical category list on left (`180 px`) + 2-pane `option_rows` workspace on right (preserving description pane & live save-on-change):
1. **General:** UI Language (`EN / PT / ES / 中文`), Game Text Language (12 options), Pokédex Units (`Auto / Imperial / Metric`).
2. **Graphics:** Aspect Ratio, Fullscreen, Internal Resolution, Upscaler (+ XeSS Quality), Anti-Aliasing (SMAA), Temporal AA (FSR 2 / DLAA), Sharpening, Texture Filtering (Aniso 16x), Textures (`Original / HD`), Shadows (Resolution & Sharpness), Ambient Occlusion (GTAO + strength), Indirect Light (SSGI + strength), Water Reflections (+ method, depth, caustics, vivid), World Detail (5 parts), NPC/Pokémon Detail & Far Animation, Distance Blur, Bloom, HDR (+ Peak & Paper White nits).
3. **Performance:** Frame Rate (`30 / 60 fps`), Drop to 30 fps when needed (`!fps60_lock`), Frame Pacing (`Standard / Smooth FIFO`), Dynamic Resolution (`game_drs` — now visible pre-launch!), Game Mode (`Auto / Docked / Handheld` — now visible pre-launch!), Show FPS, Fast Forward (`Off / 2x / 3x`, controller & keyboard Hold/Toggle), and **"Apply Recommended Profile"** button (when `g_video_rec.known`).
4. **Controls:** Full `controls_ui.mm` (`Configure inputs` subpage, Background inputs, Rumble + Intensity, Button icons, Battle moves by position, Xbox attack layout, Confirm button, Dead zone, Right-stick axis snap, Mouse camera + speed + 5 mouse buttons).
5. **Audio:** Master Volume (`0–200%`), Room Reverb, Movie Audio.
6. **Network / Link Play:** Link Play toggle, Host invite (`Copy my invite`, UPnP `Router` status, `New invite`), Join a friend (`Paste a friend's invite`, `Host instead`), LAN host address.
7. **Advanced:** Explicit caution banner (*"Only change these if troubleshooting a GPU or driver issue"*); 8 Vulkan GPU Compatibility flags (`gpu_compat[0..7]`), Data Root path display, Shared Object Cache info.

---

### F. Updates & Diagnostics
*Goal: Transparent update lifecycle and one-click troubleshooting.*

Sub-tabs: `Updates` | `Diagnostics & Logs` | `About`

1. **Updates:**
   - Current version (`v0.25.0`), active channel badge (`Stable` or `Pre-release`), update state badge, `"Check for updates"` button.
   - If suppressed by RecompLauncher: clear info notice explaining updates are managed by RecompLauncher.
   - If `recovery_pending` / `recovery_blocked`: prominent danger recovery card with `"Restore previous version"` action.
   - Rendered Markdown release notes (`updater_parse_markdown()` with keyboard/gamepad-accessible links!).
   - Download progress bar + MB/MB counter + **"Cancel download"** button + explicit safety note: *"Safe to cancel during download. Do not close the app during final installation."*
   - SHA-256 verification status + primary `"Download & Update"` / `"Install & Restart"` (triggers `##updconfirm_install` with Esc + Gamepad B support) + `"Open GitHub Release"`.
2. **Diagnostics & Logs:**
   - **System Summary Card:** Version, OS, CPU & ISA (`x86-64-v3` / `v2`), GPU, Backend (Vulkan/Metal), Data Root, Active Game & Build ID, `GAMELIB_ID` status.
   - **Actions:** `"Copy system summary"`, `"Open logs folder"`, `"Report a problem (GitHub)"`.
   - **Recent Log Preview:** Read-only scrollable tail (last ~120 lines) of `lasrecomp.log` (or `logs/play.log` on Windows) with `"Refresh"` button, loaded asynchronously on open.
3. **About:**
   - Authentic split-V brand mark, `"PokeV-Recomp v0.25.0"`, MIT license summary, and full preserved upstream attributions (**Peiikai / LAS Recomp**, **Hexveil404 / PokeZ-ARecomp**, **fabioschmidt01**, **Ryujinx**, **PKG Traduções**, **SDL3, Dear ImGui, Vulkan, FFmpeg, LibHac, PKHeX.Core, Intel XeSS**).

---

## 4. Interaction Design Contract

| Pattern | Specification |
|---|---|
| **Keyboard Navigation** | Full `Tab` / Arrow / `Enter` / `Space` / `Esc` navigation across every view. `Ctrl+1..6` (or `Q`/`E` when not in text input or Settings) switches top-level sections. Every custom button/pill/link uses `ImGuiButtonFlags_EnableNav`. |
| **Mouse Navigation** | Single-click primary actions, drag-and-drop file/folder routing (Games -> setup, Saves -> import, Mods -> install), scroll wheel in all scrollable regions, right-click EV max shortcut in Pokémon editor. |
| **Controller Navigation** | `pad_nav.mm` honors `g_settings.menu_confirm` (Game layout vs Controller convention) and displays dynamic button prompt hints in the footer. `L1`/`R1` cycles sections; `B` returns to Home or closes active modal/subpage; **every** text input invokes `ui_input_text()` -> `osk.mm`. |
| **Focus Management** | Opening a modal focuses the safe default action (Cancel on destructive confirmations); closing restores focus to the opener; completing setup/build focuses Play. |
| **Destructive Operations** | Delete game files, Delete mod, Delete HD textures, Restore backup, Reset Battle Tower stats, Install update ALL require explicit confirmation modals detailing exact target and preserved data. |
| **Save-Affecting Operations** | Always acquire `SaveEditGuard` -> verify save unchanged -> create timestamped `backup-YYYYMMDD-HHMMSS` -> write atomically -> verify backend exit `0` -> only then show success toast and refresh UI state. |
| **Long-Running Tasks** | Never block the UI thread. Show live progress in-context + compact bottom-bar indicator. Clearly indicate cancellable tasks (build, update download, HD textures pause) vs non-interruptible atomic writes. |

---

## 5. Incremental Implementation Plan (Milestones 1–5)

> **GATE:** Implementation starts at **Milestone 1 ONLY after explicit user approval** of Milestone 0 deliverables.

### Milestone 1 — Architectural Foundation (No Visual Cutover Yet)
- **Scope:**
  - Add `Makefile` rules for `runtime/ui/design/*.cpp`, `runtime/ui/launcher/*/*.cpp`, `runtime/ui/launcher/infra/*.mm` (verify `GAMELIB_ID` unchanged!).
  - Create `runtime/ui/design/{tokens.h, theme.*, typography.*, icons.*}` (including authentic split-V brand icon).
  - Extract pure **Domain** modules (`game_slot.h`, `party_reader.*`, `cheats_model.*`, `mods_model.*`, `saves_model.*`, `nuzlocke_reader.*`, `prompts_stamp.*`, `diagnostics_model.*`) and **Infra** modules (`file_size_cache.*`, `job_runner.*`, `zaimport_client.*`, `save_store.*`, `mod_store.*`, `font_store.*` fixing Windows `\`, `asset_runner.*`, `game_files_store.*`, `prepare_cli.*`, `render_host.*` fixing GPU texture leaks).
  - Create core **Components** (`primitives`, `inputs`, `game_switcher`, `dialogs`, `progress`, `toast_overlay`) and `notifications`.
  - Upgrade brittle source-slicing tests (`test_cheats.py`, `test_team_isolation.py`, `test_xbox_attack_launcher.py`, `test_edit_lock.py`) in lockstep to compile against the extracted headers + add new headless C++ unit tests for Domain, `FileSizeCache`, and `JobRunner`.
- **Exit Criteria:** Clean build on Linux/Windows/macOS; `GAMELIB_ID` identical; all existing + new unit tests pass; legacy launcher still boots and functions identically.

### Milestone 2 — Main Application Shell & Core Game Switching
- **Scope:**
  - Implement `LauncherState`, `LauncherController`, `GameWorkflow`, `AppShell` (left sidebar rail + responsive collapse + bottom status/task bar + toast overlay + modal host), **Home** view, and **Games -> Installations** view (with working **Cancel build**, fixed **Recompile game**, async `FileSizeCache`, onboarding modals, and in-place reboot Scarlet/Violet switch safety).
  - Switch `launcher.mm` into a thin ~150-line facade invoking the new shell (keeping `#define LARECOMP_VERSION` anchored).
  - Remove dead legacy Windows updater (`launcher.mm:120-266`) while retaining `.old` cleanup safely.
- **Exit Criteria:** Full Linux + Windows smoke verification of startup, Scarlet/Violet switching, setup/import, cancellable build, recompile, onboarding, and launching into gameplay; workflow tests pass.

### Milestone 3 — Progressive Feature Migration
Migrate and verify one feature area per focused PR/step:
1. **Games -> Saves & Backups + Shared Fonts** (`SaveWorkflow`, async import/export/restore, `SaveEditGuard` tests).
2. **Settings** (`SettingsView` 7 categories sharing `option_rows.mm` + `controls_ui.mm` + `linkplay_settings.h` under unified `design/tokens.h`, plus pre-launch `game_drs` & `opmode` visibility fix).
3. **Pokémon Management** (`PokemonWorkflow` + `PokemonView`, preserving full `PKHeX.Core` contract, `test_pokemon_tab.py` & `test_pokemon_editor.py`).
4. **Tools -> Cheats** (`CheatWorkflow`, fixing permanent post-setup lockout, async query/apply, OSK inputs, `test_cheats.py`).
5. **Tools -> Mods** (`ModWorkflow`, fixing UTF-8 badge, per-game Violet/Scarlet toggles, PKG PT-BR card, `test_global_settings_shared_mods.py`).
6. **Tools -> Battle Tower, HD Textures & Nuzlocke** (`HdTexWorkflow`, Battle Tower stats/config, read-only Nuzlocke viewer, `test_hd_pack.py`, `test_sv_battle_tower*.py`, `test_sv_nuzlocke*.py`).
7. **Tools / Settings -> Link Play** (verified cleanly under `Settings -> Network / Link Play`).
8. **Updates & Diagnostics** (`UpdateWorkflow` wrapping `updater.h` intact, Markdown notes with nav-accessible links, recovery blocker, read-only log tail & copyable system summary, `test_updater.py`, `test_diag.py`).
- **Exit Criteria:** Every migrated feature passes its existing and new regression tests; `runtime/ui/pokemon_tab.h` absorbed cleanly; `launcher.mm` reduced to thin facade.

### Milestone 4 — Polish, Accessibility & Unified F1 Styling
- **Scope:**
  - Keyboard & controller accessibility audit across every view and modal (zero unreachable controls, OSK on all text inputs, consistent Back/Cancel, focus restoration).
  - Responsive layout verification at `1024x640`, `1280x720`, `1280x800` (Steam Deck), `1920x1080`, `2560x1440`, `3440x1440` (21:9), `3840x2160` (HiDPI).
  - Full 4-language localization audit (`EN`, `PT`, `ES`, `ZH`) in `runtime/ui_text.c` passing `tools/test_ui_text.py` with zero missing/orphaned entries and verified `NotoSansSC` glyphs.
  - Apply shared `runtime/ui/design/theme.h` tokens cleanly to `menu.mm` and `option_rows.mm` (plus fixing stale `"PokeL-ARecomp"` / `"v0.0.28"` strings) without altering any gameplay/runtime behavior.
  - Refine empty states, loading states, error recovery copy, and subtle hover/focus transitions.

### Milestone 5 — Comprehensive Cross-Platform Validation
- **Scope:**
  - Run full CI matrix + hook previously local-only tests (`test_global_settings_shared_mods.py`, `test_multi_game_shared_build.py`, `test_team_isolation.py`, `test_xbox_attack_launcher.py`) into `.github/workflows/ci.yml`.
  - Verify all failure scenarios in isolated temp dirs: missing game files, invalid/foreign game version, interrupted & cancelled recompilation, failed game launch, corrupted `larecomp.ini`, interrupted update & Windows recovery blocker, missing dependencies, backend errors, dual Scarlet + Violet coexistence.
  - Confirm `GAMELIB_ID` invariance, Linux AppImage & Windows portable ZIP packaging, RecompLauncher `--prepare` / `--play` compatibility, controller navigation, and zero unintended save modifications.

# PokeV-Recomp Launcher Redesign — Executable Manual UAT Checklist

- **Target Branch:** `feat/launcher-redesign`
- **Rule #1 (Non-Negotiable):** Run **all** UAT steps inside an isolated disposable `LARECOMP_DATA_ROOT`. **Never** test save editing, cheats, imports, restores, deletes, or updates against your real user data folder.
- **Emergency Rollback:** `LARECOMP_LEGACY_LAUNCHER=1` remains available as an opt-in fallback during UAT.

---

## 1. Automated vs. Manual Verification Boundary

| Area | Already Verified Automatically (CI / Sanitizers / Headless) | Requires Human / Hardware Manual UAT |
|---|---|---|
| **Architecture, State & Isolation** | Gameplay Profiles (9 scenarios), Scarlet/Violet slot isolation, `SaveWorkflow` atomic staging/rollback, `CheatWorkflow` per-slot state & clamping, `PokemonWorkflow` PKHeX JSON/key-drift guards, `FileSizeCache`, `JobRunner` shutdown, real `vk_glue` C1/C2 (`test_launcher_foundation.py`, `test_launcher_m2.py` under Standard + ASan/UBSan/LSan + TSan) | Switching Violet ↔ Scarlet **after** a real game session has booted (verifying live OS process relaunch handoff) |
| **UI, Accessibility & i18n** | `ui::numeric_stepper` cross-frame OSK writeback under ASan `detect_stack_use_after_return=1`, `ui::text_field` args, `confirm_modal` Esc/B cancel & `confirm_enabled=false`, Settings `Esc`/`B` `popup_was_open` guard, `Ctrl+E` suppression, all 7 views × 4 viewports × 4 languages (`test_launcher_ui.py`), 1017/1017 translations (`test_ui_text.py`), 13 live Vulkan screenshots | Physical gamepad ergonomics (`L1`/`R1`, D-pad, `A`/`B` OSK typing) & real HiDPI monitor crispness (Windows 150%/200% DPI, macOS Retina) |
| **Game Setup, Build & Play** | State transitions, build cancellation/resume state machine, `GAMELIB_ID` stability (`test_gamebuild_resume.py`, `test_game_identity.py`, `test_scarlet_support.py`) | Real 4.0.0 `.nsp`/`.xci`/`.nup` + `prod.keys` extraction, cancel mid-compile → resume, full native build, and **Play** fullscreen handoff into live gameplay |
| **Saves, PKHeX & Cheats** | `.NET 10` `PKHeX.Core` catalog/list/check/apply/refusals (`test_pokemon_editor.py`), SaveCheatEngine + Shiny Charm Pokédex gating (`test_cheats.py`), `SaveEditGuard` (`test_edit_lock.py`), byte-for-byte read-only immutability across 13 live Vulkan sessions | End-to-end save edit/cheat applied via UI and verified to load cleanly **inside the running game** on a disposable copy |
| **OS Integrations & Hardware Tools** | Updater Phase A/B/C + Windows ZIP user-data protection + external helper E2E (`test_updater.py`), HD pack image logic (`test_hd_pack.py`), Nuzlocke 32-bit FNV-1a checksum (`test_sv_nuzlocke.py`) | OS native file/folder pickers, drag-and-drop mod archives (`.zip`/`.rar`/`.7z`), `xdg-open`/Explorer/Finder folder reveal, Real-ESRGAN `zahd` GPU upscaling start/pause/quit, non-ASCII Windows install paths |

---

## 2. Pre-Flight: Create Disposable Sandbox & Record SHA-256 Baseline

> **Never point `LARECOMP_DATA_ROOT` at your real data folder.** Copy saves **into** the sandbox and hash **both** original and disposable files before launching.

### Linux / macOS (Bash)
```bash
# 1. Set paths (edit ORIG_DATA to your real data folder if you want to test with a disposable copy of your saves)
export ORIG_DATA="${XDG_DATA_HOME:-$HOME/.local/share}/pokev-recomp"
export UAT_ROOT="/tmp/pokev-uat-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$UAT_ROOT/save/save_0" "$UAT_ROOT/save/scarlet/save_0" "$UAT_ROOT/logs"

# 2. Copy saves into the disposable sandbox (read-only copy; originals are NEVER modified)
[ -f "$ORIG_DATA/save/save_0/main" ] && cp -a "$ORIG_DATA/save/save_0/main" "$UAT_ROOT/save/save_0/main"
[ -f "$ORIG_DATA/save/save_0/nuzlocke.txt" ] && cp -a "$ORIG_DATA/save/save_0/nuzlocke.txt" "$UAT_ROOT/save/save_0/nuzlocke.txt"
[ -f "$ORIG_DATA/save/scarlet/save_0/main" ] && cp -a "$ORIG_DATA/save/scarlet/save_0/main" "$UAT_ROOT/save/scarlet/save_0/main"

# 3. Record BEFORE SHA-256 baselines (originals + sandbox)
(shasum -a 256 2>/dev/null || sha256sum) \
  "$ORIG_DATA/save/save_0/main" "$ORIG_DATA/save/scarlet/save_0/main" 2>/dev/null \
  > "$UAT_ROOT/sha256_originals_before.txt" || true
(shasum -a 256 2>/dev/null || sha256sum) \
  "$UAT_ROOT/save/save_0/main" "$UAT_ROOT/save/save_0/nuzlocke.txt" "$UAT_ROOT/save/scarlet/save_0/main" 2>/dev/null \
  > "$UAT_ROOT/sha256_sandbox_before.txt" || true

cat "$UAT_ROOT/sha256_originals_before.txt"
cat "$UAT_ROOT/sha256_sandbox_before.txt"

# 4. Launch PokeV-Recomp strictly inside the disposable sandbox
LARECOMP_DATA_ROOT="$UAT_ROOT" ./PokeV-Recomp
```

### Windows (PowerShell)
```powershell
# 1. Set paths (edit $OrigData to your real portable/AppData folder)
$OrigData = "$env:APPDATA\PokeV-Recomp"
$UatRoot  = "$env:TEMP\pokev-uat-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
New-Item -ItemType Directory -Force "$UatRoot\save\save_0", "$UatRoot\save\scarlet\save_0", "$UatRoot\logs" | Out-Null

# 2. Copy saves into the disposable sandbox (originals remain untouched)
if (Test-Path "$OrigData\save\save_0\main")         { Copy-Item "$OrigData\save\save_0\main" "$UatRoot\save\save_0\main" }
if (Test-Path "$OrigData\save\save_0\nuzlocke.txt") { Copy-Item "$OrigData\save\save_0\nuzlocke.txt" "$UatRoot\save\save_0\nuzlocke.txt" }
if (Test-Path "$OrigData\save\scarlet\save_0\main") { Copy-Item "$OrigData\save\scarlet\save_0\main" "$UatRoot\save\scarlet\save_0\main" }

# 3. Record BEFORE SHA-256 baselines
$OrigBefore = @("$OrigData\save\save_0\main", "$OrigData\save\scarlet\save_0\main") |
  Where-Object { Test-Path $_ } | Get-FileHash -Algorithm SHA256
$SandBefore = @("$UatRoot\save\save_0\main", "$UatRoot\save\save_0\nuzlocke.txt", "$UatRoot\save\scarlet\save_0\main") |
  Where-Object { Test-Path $_ } | Get-FileHash -Algorithm SHA256
$OrigBefore | Format-Table -AutoSize
$SandBefore | Format-Table -AutoSize

# 4. Launch PokeV-Recomp strictly inside the disposable sandbox
$env:LARECOMP_DATA_ROOT = $UatRoot
.\PokeV-Recomp.exe
```

---

## 3. Executable UAT Checklist

### UAT-1 — Read-Only Browsing, Localization, Profiles & Immutability Gate
- [ ] Visit all 7 sections (`Home`, `Games`, `Pokémon`, `Enhancements`, `Tools`, `Settings`, `Updates & Diagnostics`) via sidebar clicks and `Ctrl+1..7`.
- [ ] Switch `EN` → `PT` → `ES` → `中文` → `EN` using the bottom-left switcher; confirm zero `?` glyphs (including `中文` pill in EN mode and Chinese Pokémon names/types in **Pokémon**).
- [ ] Resize window below `1100px` width (e.g., `960×640`) and back to `1600×900` / `1920×1080`; confirm sidebar collapses to `68px`, `Home` quick actions do not overlap, and **Pokémon** stays legible without horizontal overlap.
- [ ] In **Enhancements**, switch `Vanilla` → `Complete Edition` → `Custom` → `Vanilla` across Violet & Scarlet; confirm honest 0-registered empty state and **Home** badge reflects active profile.
- [ ] In **Tools → Nuzlocke**, confirm valid `nuzlocke.txt` shows `Active run` + `Integrity OK` and formatted timestamps.
- [ ] **Close launcher and run Mid-UAT Immutability Check** (compare sandbox SHA-256 against `sha256_sandbox_before.txt` / `$SandBefore`):
  - **Expected:** **100% byte-for-byte identical** — zero save bytes modified during read-only browsing and profile switching.

### UAT-2 — Game Setup, Build Cancel/Resume, Recompile & Game Launch
- [ ] In **Games → Installations**, select **Choose...** on Violet and pick a legally dumped 4.0.0 folder (`.nsp`/`.xci`/`.nup` + `prod.keys`).
- [ ] Click **Set up the game**; during compilation, click **Cancel Build** and confirm:
  - Status shows cancellation cleanly without freezing UI.
  - Completed objects are preserved and CTA becomes **Resume build**.
- [ ] Click **Resume build** to completion (`Ready` badge, version `4.0.0`, DLC count shown, async size replaces `Calculating...`).
- [ ] Click **Play** from **Home**; confirm fullscreen handoff (if enabled) and clean game boot.
- [ ] Exit back to launcher (or restart in-session) and switch active slot Violet ↔ Scarlet; confirm post-boot switch triggers clean process restart and never mixes Violet/Scarlet folders or saves.
- [ ] Verify **Open Folder** and **Open Data Folder** open the OS file manager on the expected path, and **Clear Cache** / **Delete Files** open confirmation modals with **Cancel** focused by default.

### UAT-3 — Disposable Pokémon Manager & Cheats Save Round-Trip
- [ ] Open **Pokémon** on disposable Violet save; confirm Party and Boxes load asynchronously without UI stutter.
- [ ] Edit a Pokémon's nickname, level, move, and IVs; confirm debounced `Checking...` → `Legal` badge updates, then click **Save**.
  - **Expected:** Collision-safe timestamped backup appears under `$UAT_ROOT/save/`, success toast appears **after** PKHeX verification, and disposable Scarlet save remains byte-for-byte identical.
- [ ] Open **Tools → Cheats** targeting Violet:
  - Confirm `Shiny Charm` live status resolves asynchronously without flicker.
  - Type `250` into `Master Balls` stepper and click **Apply** directly **without pressing Enter** (verifies M4-C1 deactivation commit).
  - Switch Cheats target to **Scarlet**; confirm Violet's `Applied` badge and status banner do **not** leak onto Scarlet.
- [ ] Launch Violet in the disposable sandbox and confirm the edited Pokémon and `250` Master Balls load cleanly in-game.

### UAT-4 — Saves & Backups + Drag-and-Drop Mods
- [ ] In **Games → Saves & Backups**, click **Export save (.zip)** and verify a valid `.zip` is created.
- [ ] Click **Restore** on the pre-edit backup created in UAT-3; confirm current save becomes a backup too and previous save is restored cleanly.
- [ ] In **Tools → Mods**, drag and drop a `.zip` / `.7z` mod archive onto the window; confirm async extraction, per-game Violet/Scarlet pill toggles, priority `^`/`v` reorder, and confirmed async delete.

### UAT-5 — Controller-Only Navigation, OSK & Settings Parity
- [ ] Using **only a controller** (no mouse): cycle sections with `L1`/`R1`, navigate lists with D-pad, activate a search bar and a Cheats `numeric_stepper` with `A`.
  - **Expected:** On-screen keyboard opens with localized title (`Quantity` / `Search`), confirmed number updates cleanly without crash, `B` cancels OSK without navigating away.
- [ ] Open **Settings → Controls**, open a dropdown/popup or capture a binding, press `Esc` / `B`.
  - **Expected:** Only the popup/capture closes — launcher stays in **Settings** (does not jump to **Home** on the same keypress).
- [ ] Toggle a video/game setting (e.g., `Frame Rate` or `Dynamic Resolution`), launch the game, press `F1`, and confirm the exact same setting value is active in-game.

### UAT-6 — Platform-Specific Spot Checks
- [ ] **Windows (150% or 200% Display Scaling):** Confirm UI scales up crisply (not shrunken/blurry) and launch from a non-ASCII directory (e.g., `C:\Temp\PokeV_José_测试\`) to verify UTF-8 font/save/diagnostics paths.
- [ ] **macOS (Apple Silicon / Metal):** Browse **Pokémon** (triggering icon uploads), switch slots/pages, resize window, and quit cleanly; confirm zero Metal validation errors or crash-on-exit.

### UAT-7 — HD Textures (`zahd`) & Updates/Diagnostics Safe Check
- [ ] In **Tools → HD Textures**, open the Start modal; verify Start button is disabled when free space is insufficient (`confirm_enabled = false`), and if testing with `zahd`, verify Start → Pause → window close stops `zahd` cleanly.
- [ ] In **Updates & Diagnostics**, click **Check for updates**, confirm Markdown release notes wrap cleanly, open **Diagnostics** and confirm log tail auto-refreshes and **Copy Diagnostic Report** copies valid system summary + `GameLib ID: 2b2d471f795e5475`.

---

## 4. Post-UAT Byte-for-Byte Integrity Verification & Cleanup

Run immediately after closing the launcher to prove your **original user saves were never touched**:

### Linux / macOS (Bash)
```bash
(shasum -a 256 2>/dev/null || sha256sum) \
  "$ORIG_DATA/save/save_0/main" "$ORIG_DATA/save/scarlet/save_0/main" 2>/dev/null \
  > "$UAT_ROOT/sha256_originals_after.txt" || true

diff -u "$UAT_ROOT/sha256_originals_before.txt" "$UAT_ROOT/sha256_originals_after.txt" \
  && echo "PASS: Original user saves 100% byte-for-byte untouched!"

# Optional cleanup once UAT is complete:
# rm -rf "$UAT_ROOT"
```

### Windows (PowerShell)
```powershell
$OrigAfter = @("$OrigData\save\save_0\main", "$OrigData\save\scarlet\save_0\main") |
  Where-Object { Test-Path $_ } | Get-FileHash -Algorithm SHA256
$Diff = Compare-Object $OrigBefore $OrigAfter -Property Path, Hash
if (-not $Diff) { Write-Host "PASS: Original user saves 100% byte-for-byte untouched!" -ForegroundColor Green }
else            { Write-Error "FAIL: Original save hash changed!"; $Diff }

# Optional cleanup once UAT is complete:
# Remove-Item -Recurse -Force $UatRoot
```

---

## 5. UAT Sign-Off Record

| Check | Linux | Windows | macOS | Notes |
|---|---|---|---|---|
| UAT-1 (Read-Only, i18n, Immutability) | [ ] | [ ] | [ ] | |
| UAT-2 (Setup, Cancel/Resume, Play) | [ ] | [ ] | [ ] | |
| UAT-3 (Pokémon & Cheats Round-Trip) | [ ] | [ ] | [ ] | |
| UAT-4 (Saves & Drag-and-Drop Mods) | [ ] | [ ] | [ ] | |
| UAT-5 (Controller, OSK & Settings F1) | [ ] | [ ] | [ ] | |
| UAT-6 (HiDPI / Non-ASCII / Metal) | [ ] | [ ] | [ ] | |
| UAT-7 (HD Textures & Diagnostics) | [ ] | [ ] | [ ] | |
| Original Saves SHA-256 Identical | [ ] | [ ] | [ ] | |

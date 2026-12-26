# PokeV-Recomp Launcher — Design System Specification (Milestone 0)

> **Status:** Approved Visual & Component Specification (Hybrid B+A Direction, DejaVu Sans Primary, 7-Section Rail)  
> **Implementation Target:** `runtime/ui/design/{tokens.h, theme.h, theme.cpp, typography.h, typography.cpp, icons.h, icons.cpp}` and `runtime/ui/launcher/components/*`

---

## 1. Visual Direction & Design Principles

### Core Aesthetic: Calm, Utilitarian, Premium Desktop Application
PokeV-Recomp is a native PC desktop application, not a web marketing dashboard or mobile game menu. Its interface should feel composed, crisp, fast, and instantly legible across 720p, 1080p, 1440p, 4K, and ultrawide displays.

**What we deliberately build toward:**
- **Dark-first neutral charcoal/obsidian canvas** with clear, quiet surface elevation hierarchy (`canvas` -> `sidebar` -> `surface_1` -> `surface_2` -> `modal`).
- **Crisp 1 px hairline borders** instead of muddy heavy shadows or bloated frosted-glass pills.
- **Restrained Scarlet & Violet identity accents** — used surgically as a subtle 3 px left identity indicator, game-badge tint, active game switcher pill, and subtle hero top-edge wash. The window never turns aggressively red or neon purple.
- **Authentic PokeV-Recomp brand mark:** Replace the legacy Legends: Arceus procedural `'A'` circle (`launcher.mm:2015`, `menu.mm:2477`) with the official **split Scarlet/Violet "V" emblem** (`docs/icon/icon.svg` / `icon_1024.png`).
- **High-clarity typography** with strict hierarchy, generous breathing room, and tabular alignment for numbers (levels, IVs/EVs, file sizes, win streaks, percentages).
- **Consistent shared visual language** between the Launcher and the in-game **F1 Settings Menu** via shared tokens (`runtime/ui/design/tokens.h`).

**What we deliberately avoid:**
- Generic web-dashboard card grids stuffed with decorative KPI widgets.
- Loud purple-to-cyan gradients, animated twinkling starfields behind dense tables/forms, and excessive rounded bubbles (`18px` radii everywhere). *(Note: A subtle, ultra-quiet dark atmospheric backdrop may appear behind the Home hero ONLY if kept below 10% contrast and never interfering with text legibility; operational screens like Pokémon, Tools, Settings, and Diagnostics always sit on flat neutral surfaces.)*
- Unnecessary motion or spring animations that delay keyboard/controller responsiveness.
- Overuse of saturated accent colors (yellow/gold + teal + violet + scarlet + green all competing on the same row).

---

## 2. Design Tokens (`runtime/ui/design/tokens.h`)

All colors, typography sizes, spacing, and radii are centralized in one header (`struct UiTokens`) shared by the launcher and `option_rows.mm` / `menu.mm`. No hardcoded RGB tuples in views or components.

### 2.1 Color System (Dark-First Neutral Palette)

| Token | Hex / RGBA | Contrast vs `surface_1` | Role & Usage Rules |
|---|---|---:|---|
| **`bg_canvas`** | `#0E1116` | — | Main content viewport background |
| **`bg_sidebar`** | `#0B0D12` | — | Left navigation rail & bottom status bar |
| **`surface_1`** | `#151921` | Base | Primary containers, section cards, list containers |
| **`surface_2`** | `#1C222D` | — | Interactive controls (inputs, secondary buttons, inactive pills, nested wells) |
| **`surface_hover`** | `#232A38` | — | Hovered rows, hovered secondary controls |
| **`surface_active`** | `#2A3344` | — | Pressed controls, selected list items |
| **`surface_modal`** | `#171C26` | — | Modal dialog panels (with `rgba(0,0,0,0.62)` backdrop scrim) |
| **`border_subtle`** | `rgba(255,255,255, 0.08)` (`#252B36`) | — | Default 1 px structural hairline borders & dividers |
| **`border_strong`** | `rgba(255,255,255, 0.16)` (`#384152`) | — | Focused inputs, active card rims, modal borders |
| **`text_primary`** | `#F0F3F8` | **14.9:1** (AAA) | Headings, primary labels, active values |
| **`text_secondary`** | `#A6B1C2` | **7.7:1** (AAA) | Descriptions, metadata, secondary labels |
| **`text_muted`** | `#748094` | **4.6:1** (AA) | Placeholders, timestamps, disabled hints, section kickers |
| **`text_disabled`** | `#4F596B` | — | Non-interactive disabled controls |

#### Game Identity Accents (Restrained & Contextual)
| Token | Hex | Role & Usage Rules |
|---|---|---|
| **`violet_accent`** | `#8B6CE0` | Active Violet badge border/text, 3 px identity strip, active Violet switcher pill |
| **`violet_tint`** | `rgba(139,108,224, 0.14)` | Subtle background fill for Violet status badges & active selector |
| **`scarlet_accent`** | `#DE5D52` | Active Scarlet badge border/text, 3 px identity strip, active Scarlet switcher pill |
| **`scarlet_tint`** | `rgba(222,93,82, 0.14)` | Subtle background fill for Scarlet status badges & active selector |
| **`cta_primary`** | `#E8B24B` | Reserved **strictly** for the primary **Play** CTA and primary affirmative submit button (`Save`, `Set up the game`, `Install & Restart`) |
| **`cta_primary_hover`** | `#F2C264` | Hover state for primary CTA |
| **`cta_primary_active`** | `#D49C36` | Pressed state for primary CTA |
| **`cta_primary_ink`** | `#141008` | Text on `cta_primary` (**10.6:1** contrast) |
| **`focus_ring`** | `#F0C66B` | 2 px keyboard & controller focus outline (distinct from hover, visible on every surface) |

#### Semantic Status Tokens
| Token | Foreground | Subtle Tint Fill (`14%`) | Usage |
|---|---|---|---|
| **`status_success`** | `#46C987` | `rgba(70,201,135, 0.14)` | Ready to play, Legal Pokémon, Save verified, Up to date, Toggle ON track |
| **`status_warning`** | `#E8A845` | `rgba(232,168,69, 0.14)` | Update available, Rebuild needed, Missing save, Restart required |
| **`status_danger`** | `#F06A5E` | `rgba(240,106,94, 0.14)` | Setup failed, Illegal Pokémon issues, Recovery blocker, Destructive actions |
| **`status_info`** | `#5CB8E6` | `rgba(92,184,230, 0.14)` | Active background task, Informational notices, Link Play status |

*Strict Rule:* Never mix `violet_accent`/`scarlet_accent` with `status_danger` on the same element — Scarlet's identity is always paired with a game label (`Pokémon Scarlet`), whereas errors always carry an explicit alert icon + `status_danger` banner treatment.

---

## 3. Typography & DPI Scaling (`runtime/ui/design/typography.*`)

### Font Stack (Zero New Third-Party Fonts Required)
Every font below is **already bundled in `third_party/fonts/`** with clean licenses:
1. **Primary UI Font (Everywhere — Display, Headings, Body, Controls, Tables, Settings, Editor):** `third_party/fonts/DejaVu/DejaVuSans.ttf` (Regular) and `DejaVuSans-Bold.ttf` (Bold) — crisp, balanced humanist desktop legibility at small and large sizes with broad Latin/punctuation/arrow/symbol coverage. `Baloo 2` is **not** required.
2. **CJK Fallback Merge:** `third_party/fonts/NotoSansSC/NotoSansSC-Medium.otf` via existing `cjk_font.mm` dynamic `cjk_want()` / `cjk_merge()`, ensuring full Simplified Chinese UI and CJK Pokémon/OT/box names without bloating the font atlas.

### Type Scale (Base `1.0x` at 96 DPI / 720p–1080p logical px)
| Slot | Font | Size (logical px) | Line Height | Usage |
|---|---|---:|---:|---|
| `FONT_DISPLAY` | Bold / Baloo2 | `28 px` | `1.2` | Home hero title (`Pokémon Violet` / `Pokémon Scarlet`) |
| `FONT_H1` | Bold | `22 px` | `1.25` | Screen titles (`Games`, `Pokémon`, `Tools`, `Settings`, `Updates & Diagnostics`) |
| `FONT_H2` | Bold | `16 px` | `1.3` | Section headers, modal titles, Pokémon editor name |
| `FONT_BODY` | Regular | `14 px` | `1.45` | Default UI text, descriptions, list items, settings labels |
| `FONT_BODY_BOLD` | Bold | `14 px` | `1.45` | Button labels, table headers, emphasized values, active nav item |
| `FONT_CAPTION` | Regular | `12 px` | `1.35` | Metadata, file paths, timestamps, badges, hints, status bar |
| `FONT_KICKER` | Bold (ALL CAPS) | `11 px` | `1.2` | Subtle section kickers (`PARTY`, `ACTIVE INSTALLATION`, `SAVE ISOLATION`) |

### DPI & Window Scaling Policy
- **Fix the dual-scale hack** (`launcher.mm` 720p virtual units vs `menu.mm` 1080p scale vs `FontGlobalScale = s * 0.5f`).
- Adopt **native logical pixels + OS DPI scale factor** (`dpi = SDL_GetWindowDisplayScale(win)`, clamped `[1.0, 2.5]`):
  - Rasterize fonts at `logical_px * framebuffer_scale` (`io.FontGlobalScale = 1.0f / framebuffer_scale`) for razor-sharp HiDPI text on 4K/Retina/Steam Deck without blurry upscaling.
  - Responsive layout adapts fluidly to actual window width/height (`min 1024x640`, default `1280x720`) instead of stretching everything proportionally to `window_height / 720`.

---

## 4. Spacing, Layout Grid, Borders & Radii

### Spacing Scale (4 px Base Unit)
| Token | Value | Usage |
|---|---:|---|
| `SP_1` | `4 px` | Tight inline gaps (icon-to-label inside badge, badge-to-badge) |
| `SP_2` | `8 px` | Compact control spacing, list item internal gap |
| `SP_3` | `12 px` | Standard horizontal button gap, form row spacing |
| `SP_4` | `16 px` | Card internal padding (compact), section element spacing |
| `SP_5` | `20 px` | Card internal padding (standard), pane gutter |
| `SP_6` | `24 px` | Page outer horizontal/vertical margins, major section gap |
| `SP_8` | `32 px` | Hero breathing room, modal outer padding |

### Corner Radii (Refined Desktop Proportions)
| Token | Value | Usage |
|---|---:|---|
| `RAD_SM` | `4 px` | Badges, tags, small checkboxes, progress tracks |
| `RAD_MD` | `6 px` | Buttons, text inputs, dropdowns, nav items, segmented controls |
| `RAD_LG` | `8 px` | Content cards, grouped panels, list containers, banners |
| `RAD_XL` | `10 px` | Modal dialogs, toast notifications |
| `RAD_PILL` | `999 px` | Toggle switches, circular status dots |

### Shell Proportions & Responsive Breakpoints
- **Left Navigation Rail:** `220 px` expanded (>= `1100 px` window width); collapses cleanly to `68 px` icon-only rail with tooltips (`< 1100 px`).
- **Bottom Status / Task Bar:** `36 px` fixed height across full width.
- **Content Max Reading Width:** Constrained cleanly (`max 1120 px` centered or fluid split-pane on Pokémon/Settings) so 21:9 / 32:9 ultrawide windows never stretch single-column text across 3440 px!

---

## 5. Iconography System (`runtime/ui/design/icons.*`)

- **Consistent Stroke Geometry:** All UI icons rendered on a `16x16` or `20x20` vector grid using `ImDrawList` at `1.6 px` stroke weight, rounded caps/joins, aligned to half-pixel coordinates for crispness.
- **Brand Mark:** Split **Scarlet (`#DE5D52`) / Violet (`#8B6CE0`) "V"** emblem (`draw_brand_v_icon()`) matching `docs/icon/icon.svg` — used in the sidebar header and About view (replacing the old `'A'` circle).
- **Complete Icon Set:**
  - Navigation: `Home`, `Games` (cartridge/disc), `Pokemon` (Poké Ball outline), `Enhancements` (sparkle/sliders emblem), `Tools` (wrench/layers), `Settings` (sliders), `Updates & Diagnostics` (activity/download).
  - Actions: `Play`, `Folder`, `Import`, `Export`, `Restore`, `Recompile/Refresh`, `Cancel/Close`, `Trash/Delete`, `ChevronUp`, `ChevronDown`, `Search`, `Copy`, `ExternalLink`, `Check`, `Warning`, `Error`, `Info`, `Globe` (language), `Lock` (competition/Pokedex lock).
  - Domain: Shiny 3-sparkle mark, Move category badges (Physical / Special / Status), Poké Ball sprite fallback.

---

## 6. Reusable Component Catalog (`runtime/ui/launcher/components/*`)

Every interactive component MUST:
1. Pass `ImGuiButtonFlags_EnableNav` (never raw mouse-only `InvisibleButton`).
2. Render a visible `2 px` `focus_ring` when keyboard/gamepad-focused (`IsItemFocused()`).
3. Support disabled state (`text_disabled`, `0.45` alpha, `BeginDisabled`) with tooltip/hint explaining *why* when disabled.
4. Respect `ui_invisible_button` zero-size guards so resize/minimize never triggers ImGui asserts.

### 6.1 Navigation Rail (`AppShell` — Hybrid B+A)
- **Top:** Brand V mark + `"PokeV-Recomp"` + subtle version caption (`v0.25.0`).
- **Active Game Switcher:** Compact, unmistakable Scarlet/Violet selector anchored directly below brand mark (showing active game's subtle 3 px colored accent dot + name).
- **7 Primary Items:** `Home`, `Games`, `Pokémon`, `Enhancements`, `Tools`, `Settings`, `Updates & Diagnostics` — full-width `38 px` rows (`RAD_MD`); active item has `surface_2` fill + `3 px` left accent bar (tinted to active game's identity!) + `text_primary`.
- **Footer:** Compact language switcher pill (`EN | PT | ES | 中文`) in the bottom-left sidebar + update indicator dot on `Updates & Diagnostics` when an update is available.

### 6.2 Unified `GameSwitcher` (Replaces 5 Copy-Pasted Implementations!)
- **Two Modes:**
  - `Mode::ActiveGame` (Sidebar / Home): Changes `g_settings.active_game` (disabled during active build/setup).
  - `Mode::ScopedTarget` (Pokémon / Cheats / Games-Saves): Independently scopes the current tool to **Pokémon Violet** or **Pokémon Scarlet** without changing Home's active game, paired with a persistent **Target Banner** (`"Editing: Pokémon Scarlet · save/scarlet/save_0"`) so users can NEVER confuse which save they are modifying.
- **Visuals:** Segmented 2-option pill (`surface_2` track, `RAD_MD`), active segment filled with `violet_tint` + `1 px` `violet_accent` border (or `scarlet_tint` + `scarlet_accent`), keyboard/gamepad navigable via Left/Right or Enter/A.

### 6.3 Buttons (`components/primitives.*`)
| Variant | Fill | Border | Text | Height | Usage |
|---|---|---|---|---:|---|
| **Hero Play CTA** | `cta_primary` (`#E8B24B`) | None | `cta_primary_ink` | `46 px` | Home screen `Play` action ONLY |
| **Primary** | `cta_primary` | None | `cta_primary_ink` | `34 px` | Primary commit (`Set up the game`, `Save changes`, `Install & Restart`, `Apply all`) |
| **Secondary** | `surface_2` | `border_subtle` | `text_primary` | `34 px` | Standard actions (`Choose folder`, `Import save`, `Export .zip`, `Recompile`) |
| **Ghost / Subtle** | Transparent (`surface_hover` on hover) | None | `text_secondary` | `30 px` | Utility actions (`Open folder`, `Undo`, `Copy`, toolbar actions) |
| **Danger** | `status_danger` tint (`status_danger` solid inside confirm dialog) | `status_danger` (40%) | `status_danger` (or `#FFF` solid) | `34 px` | Destructive triggers (`Delete files`, `Delete mod`, `Delete HD textures`, `Reset statistics`) |

### 6.4 Inputs (`components/inputs.*`)
- **TextField & SearchBar:** Always built on **`ui_input_text()`** (`osk.h`) so gamepad users automatically get the On-Screen Keyboard (fixes the Cheats search & inline quantity bugs!). Height `34 px`, `surface_2` fill, `border_subtle` default / `border_strong` on focus, optional clear `×` button on SearchBar.
- **Numeric Stepper (`-` / inline value / `+`):** Used for Cheat quantities (`1–999`, `±10`) and Pokémon Level/IV/EV editing. Clicking or pressing A on the value switches cleanly to `ui_input_text()` with immediate validation and clamping.
- **Toggle Switch:** `38x20 px` `RAD_PILL` track (`surface_active` OFF -> `status_success` ON), crisp white `14 px` thumb, keyboard/gamepad toggleable via Enter/Space/A.
- **Searchable Picker (`SearchablePicker`):** Reusable evolution of `pokemon_tab.h`'s `pk_pick` (`ImGuiListClipper`, auto-search box when > 20 items, OSK reopen support, optional rich columns like Move Type/PP/Category).

### 6.5 Cards, Badges & Status Indicators
- **Panel / Card:** `surface_1` fill, `1 px` `border_subtle`, `RAD_LG`, `20 px` padding. Optional `3 px` left accent strip for game identity or semantic alert status.
- **Status Badge / Chip:** Compact `24 px` height, `RAD_SM`, `14%` semantic tint fill + `1 px` `30%` border + `12 px` semantic text (e.g., `Ready`, `v4.0.0 + DLC`, `Legal`, `Not legal`, `Applied`, `Update available`).
- **Inline Banner:** Full-width `RAD_LG` bar with semantic icon, bold title, concise 1-line explanation, and optional right-aligned recovery action button.

### 6.6 Progress Indicators (`components/progress.*`)
- **Determinate Bar:** `8 px` height track (`surface_2`, `RAD_SM`), solid `status_info` or active game accent fill, percentage + current step label on top right.
- **Setup/Build Step Checklist:** Clean vertical 3-step list (`1. Read & verify files`, `2. Compile native game code`, `3. Prepare controller prompts`) showing Completed (`status_success` check), Active (spinner + live progress + elapsed/detail), Pending (`text_muted`), or Failed (`status_danger` icon), paired with an explicit **"Cancel build"** secondary button that explains `"Completed pieces are kept so you can resume later"`.
- **Non-Interruptible Indicator:** During atomic apply steps (save write, update apply), displays a lock/shield caption: *"Writing to disk — please do not close PokeV-Recomp."*

### 6.7 Dialogs & Modals (`components/dialogs.*`)
- **Backdrop:** `rgba(0,0,0,0.62)` full-window dim; centered panel (`surface_modal`, `border_strong`, `RAD_XL`, `24 px` padding, max width `480 px` for confirmations / `680 px` for Release Notes).
- **Keyboard & Gamepad Contract (Universal):** Every modal traps background shortcuts, focuses the safe default button on open (for destructive confirmations, focus **Cancel** by default!), closes on `Esc` OR `GamepadFaceRight` (`B`), and restores focus to the triggering control on close.
- **Destructive Confirmation Pattern:** Explicit title (`"Delete Pokémon Scarlet game files?"`), bullet/line naming the exact affected path & what is **preserved** (`"Your saves, mods, and settings will not be touched."`), Cancel (secondary, default focus) + Confirm action (solid Danger button).

### 6.8 Notifications / Toasts & Empty / Error States
- **Toast Stack (`components/toast_overlay.*`):** Non-blocking bottom-right stack (max 3 visible, `4–6 s` auto-dismiss, hover pauses timer, dismissible with `×`). Used for completed operations (`"Backup restored"`, `"3 cheats applied (backup created)"`, `"Invite copied"`). **Strict rule:** A success toast may ONLY be enqueued after the backend operation returns verified success!
- **Empty States:** Centered icon (`28 px`, `text_muted`), concise title, 1-sentence actionable explanation, and 1 primary/secondary action button (e.g., `"No mods installed yet — drag a mod archive here or choose a folder"`, `"No save file found for Pokémon Scarlet yet"`).
- **Error States:** Never a silent failure or raw exception trace. Displays plain-language title, sanitized detail, actionable next step (`Retry`, `Open logs folder`, `Report issue`), and preserves user state/files untouched.

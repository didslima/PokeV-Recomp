# PokeV-Recomp: notes for Claude

A static-recompilation PC port of Pokémon Scarlet and Violet, descended from LAS Recomp (Zelda: Link's Awakening, by
Peiikai). The game's ARM64 code is turned into C ahead of time; the runtime re-implements the Switch's OS and its GPU
(NVN -> Vulkan). Supported game version: 4.0.0 (Scarlet and Violet; build IDs in `tools/sv_patches.py`). Development
branch: `main`. This project covers Scarlet/Violet only: other games' files are recognised only to be refused
(`runtime/game_identity.h`).

Machine-specific paths (game files, install folder) are in `CLAUDE.local.md` when present.

## Where things are

- `tools/gen.py`, `lifter.py`, `analyze.py`, `patches.py`, `simd_c.py`, `flagfuse.py`, `sv_patches.py`: the generator,
  which turns ARM64 into C. Players' machines run it from the start screen (`runtime/gamebuild.c`). `flagfuse.py`
  fuses a compare with its branch when nothing else reads the flags (a flag-liveness pass); `regpromote.py` keeps x19..x28 in C locals (callee-saved: written back only at exits). (`tools/passes.py`
  is a log summarizer, not part of the generator.) Players' copy (lasgen) starts at `lasgen_main.py`: gen.py with helper
  processes for `main`, the same files byte for byte (`LARECOMP_GEN_JOBS=<n>`, 0 off; outside `GAMELIB_ID`).
- Dev rebuild of the game code: `cd tools && PYTHONUTF8=1 ../build/gen-venv/Scripts/python.exe gen.py main
  ../testroot/extracted/exefs/main 0x7000000000 ../generated/main --simd c` (and `sdk ... 0x7008000000 ../generated/sdk
  --hle ../runtime/hle/hle_symbols.txt`, and `subsdk0 ... 0x700a000000 ../generated/subsdk0`), then `make ... build/za-dist/lasgame.dll` (~20 min).
- `runtime/kernel.c`: threads, mutexes and condvars, the address arbiter, the memory map, SVCs.
- `runtime/services/fs.c`: the RomFS, the mod layers (`mods/<name>/romfs`, with `arc/data.trpfd` unlisting) and the
  save files (`save/save_0/`).
- `runtime/nvn/rqueue.c`: the render thread. `nvnQueueSubmitCommands` queues the call's lists (one item:
  `rq_submit_lists`) and returns; the render thread translates them. Fences are item numbers.
- `runtime/nvn/vulkan/exec.c`: command-list translation, per draw: pipeline key (with a memo), descriptor sets (reused
  while their contents repeat), uniforms. Also GMEM_FAST (compute-buffer copies with a merge copy-back,
  `gfast_merge.comp`), the vertex cache, page-write tracking, and the guest window (`gwin`).
- `runtime/nvn/vulkan/record.c`: the recorder thread. Every `vkCmd*` / descriptor / queue call goes through a `rec_*`
  wrapper - never call `vkCmd*` directly from translation code (a race with the recorder).
- `runtime/nvn/vulkan/textures.c`: texture upload and change checks. Unpacking (deswizzle) is queued and done on a
  few threads just before the submission (`vk_tex_unpack_finish`, `LARECOMP_TEX_UNPACK_THREADS`). Textures are
  uploaded when the game registers them (`backend_prefetch_texture`, a render-queue item from
  `nvnTexturePoolRegisterTexture`; `LARECOMP_TEX_PREFETCH=0` off): a battle's textures load during its loading
  freeze, not on its first frame. Costs ~350 MB more GPU memory.
- `runtime/nvn/shader_prep.c` / `shader_seen.c`: shader preparation. The runtime records every variant it builds
  (`cache/shader_seen.txt`) and its shader code (`cache/shader_code.bin`, the player's own data, never shipped), and
  prepares them at its GPU device setup (`shader_prep_boot`, ~0.2 s warm; `LARECOMP_SHADER_PREP=0` off). Not from the
  start screen: before boot the guest memory window isn't the game's and the translations would bake the wrong one in.
- `runtime/crash_explain.c`: the crash dialog's plain-language explanation.
- `runtime/diag.c`: crash-report formatting (svcBreak `[break]` lines, guest frames as module+offset, result codes,
  unhandled-service-command lines with a rate limit); pure, tested by `tools/test_diag.py`; `docs/CRASH-DIAGNOSTICS.md`.
- `runtime/hle/sv_event_wait.c`: `[event]` log lines, what a story event that stands still is waiting for
  (`LARECOMP_SV_EVENT_WAIT=<s>`, default 20, 0 off; `docs/CRASH-DIAGNOSTICS.md`).
- `runtime/hle/sv_iv_judge.c`: the Boxes' Judge from the start of the game, with the IVs as numbers (F1 > Cheats, off by
  default; `LARECOMP_SV_IV_JUDGE=1/0`). The save's own flag for it is never changed.
- `runtime/hle/sv_exp_mult.c`: battle XP and EVs x0.5 to x2 (a slider; issue #320; F1 > Cheats and Cheats > Training, off by default;
  `LARECOMP_SV_EXP_MULT=<0.5..2>`). XP: `CalcExp`'s result, through the mods' entry hook (`sv_plugin.c`). EVs: the
  defeated Pokémon's yields as the EV function asks for them (`hle_override`; a fraction is a chance of one more, never 0 for a stat it gives); a Power item's 8 isn't multiplied.
  Nothing recompiled. `[expmult]` log lines.
- `runtime/hle/sv_shiny_alert.c`: Shiny Alert (issue #205; F1 > Cheats, both off by default): a synthesized chime
  (`sv_shiny_sound`, mixed by `services/audio.c`) and / or a notice (`sv_shiny_notice`), at most one in 4 s, when a wild
  spawn is generated shiny (`LARECOMP_SV_SHINY_SOUND` / `_NOTICE=1/0`). Which spawn: `sv_shiny_rate.c`'s loop count; when: the script's generate function returning
  (`sv_move_arrival.c`'s hook). Nothing recompiled. `[shiny]` log lines. `tools/test_sv_shiny_c.py`.
- `runtime/hle/sv_shiny_sparkle.c`: Shiny sparkle (issue #205; F1 > Cheats, off by default; `LARECOMP_SV_SHINY_SPARKLE=1/0`):
  two emote bubbles of our own (737 and 738 in the scripts' list) over a wild shiny, the game's Fire Tera sparkle above its
  Water one, played by the game's bubble function (`LARECOMP_SV_SPARKLE_HEIGHT=<h>`, default 1.7).
  Their templates are new files made from the player's (`tools/za/sv_shiny_sparkle.py`, by the start screen, into
  `cache/shiny_sparkle/`), laid over the packs whenever made. The actor is read in the scripts' spawn method
  (`sv_move_arrival.c`'s hook); nothing recompiled. `[sparkle]` log lines. `tools/test_sv_shiny_sparkle.py`.
- `runtime/ui/launcher/domain/enhancements.cpp`: the gameplay enhancements of the start screen's Enhancements page (unified
  encounters, Paradox Pokémon, armor exchanges, starters, DLC Paradoxes, Walking Wake and Iron Leaves in Tera Raids, Snacksworth's legendaries, the other version's legendary) and the runtime switch(es) each one is.
  The choice is a profile in `gameplay_profiles.ini`, read at each boot (`rt_enhancements_load`, also without the start
  screen); the runtime asks `rt_enhancement_on("LARECOMP_SV_...")` (`runtime/hle/enhancements.h`): the variable goes first
  where it is set (exactly `1` on, else off). Default Vanilla: none; the first Play asks once,
  Vanilla or Complete Edition (`profile_asked` in the settings), but not who has picked their own. `tools/test_enhancements.py`.
- `runtime/hle/sv_encounters.c` / `sv_encounters_list.c`: wild Pokémon that are the other version's alone, unlocked in
  the game's own encounter tables in memory (one byte a row, put back when off; `LARECOMP_SV_VERSION_EXCLUSIVES=1`,
  `LARECOMP_SV_PARADOX_PAST=1`, `LARECOMP_SV_PARADOX_FUTURE=1`, all off by default, on the Enhancements page). `[encounters]`
  log lines. A table or a row that isn't 4.0.0's (a mod's): refused, nothing written. `tools/test_sv_encounters.py`.
- `runtime/hle/sv_spawn_random.c`: randomizer of the wild Pokémon (issue #250; `LARECOMP_SV_SPAWN_RANDOM=1`, off by
  default, on the start screen's Tools > Randomizer, not a gameplay profile's). The three encounter tables' species shuffled among
  themselves, near in base stat total and on the same things (land / water / air), companions too; only species and form
  are written, in memory, after the unified encounters (which read their rows through
  `rt_sv_spawn_random_original`). On / off and seed: `spawn_random.txt` in the data folder (`sv_spawn_settings.h`;
  `LARECOMP_SV_SPAWN_SEED=<n>` first). Base stats and companions: `cache/spawn_random/data.txt` (`tools/za/sv_spawn_random.py`, by the start
  screen). `[random]` log lines. `tools/test_sv_spawn_random.py`.
- `runtime/hle/sv_cross_version.c`: the scripts' "is this Scarlet?" answered as the other game's for the functions listed
  there (ASKERS) and nobody else. `LARECOMP_SV_CROSS_VERSION_ARMOR=1` (off by default): both of Zapapico's armor
  exchanges in one game, by who is talked to. The other game's person is let in and placed on the free one of two spots
  (the map's, and one by the fountain); this game's own is never moved. The game saves where they stand, so the same save
  in the other game shows its own person by the fountain. `[crossver]` log lines. `tools/test_sv_cross_version.py`.
  Also there: Snacksworth's 25 legendaries all by solo quests (`LARECOMP_SV_SNACK_LEGENDARIES=1`, off by default, on the
  Enhancements page as beta, part of Complete Edition): the two solo marks of the game's table answered true to the script that reads it (at each talk).
  Alone, the game has 13 of them (the rest are group quests). `[legends]` log lines.
- `runtime/hle/sv_starter_raids.c`: event Tera Raids of our own, three switches, all off by default, on the Enhancements page:
  Paldea's starters, three crystals of each a day (`LARECOMP_SV_STARTER_RAIDS=1`), and the other game's two Indigo Disk
  Paradoxes, two of each a day, never shiny (`LARECOMP_SV_PARADOX_RAIDS=1`; only once this game's own two of Perrin's quest
  are met, read from the save; `..._ANY=1` for tests skips that, never edit the story in a save), and Walking Wake and Iron Leaves in both games, two of each a
  day, never shiny unless the Tera Raid Shiny Cheat is on (`LARECOMP_SV_WAKE_LEAVES_RAIDS=1`; only once the save has the 5-star raids open; `..._ANY=1` for tests
  skips that). The game keeps the event
  in the save and draws from it each day, also offline: ours is put in the bytes the game has just read, never in the
  file. One event only, so what is on is made into one (an ID each in `EVENT_IDS`). The save's own event goes to
  `save_0/raid_event_before.bin` and comes back when off. Its tables changed: a new ID, the old one in `ours()`. Species are
  the game's internal numbers, not the Pokédex's. `[raids]` log lines. `tools/test_sv_starter_raids.py`.
- `runtime/hle/sv_spawn_distance.c`: how far wild Pokémon appear (F1 > Graphics, `spawn_distance` 60 / 80 m with 30 / 48 at once;
  the game's 40 m / 15 by default; `LARECOMP_SV_SPAWN_DISTANCE=<m>`). A layer after the mods (`cache/spawn_distance/`, made
  by `tools/za/sv_spawn_distance.py` from the player's files), read once at boot. `[spawn]` log lines.
  `tools/test_sv_spawn_distance.py`.
- `runtime/hle/sv_hisui_forms.c`: Hisuian forms and 899-904 in Paldea's wild (`LARECOMP_SV_HISUI_FORMS=1`, off by default,
  on the Enhancements page). The game's Paldea table with 22 rows added, a layer after the mods
  (`cache/hisui_forms/`, made by `tools/za/sv_hisui_forms.py` from the player's files: each row a copy of one of the
  game's, half as frequent; no mod's data). And the species table with evolutions into those forms (Soothe Bell at the
  usual level; Petilil by Shiny Stone). `sv_encounters.c` doesn't count those rows (`sv_hisui_row`). Either changed: new
  size / hash in `MADE`. `[hisui]` log lines. `tools/test_sv_hisui_forms.py`.
- `runtime/hle/sv_opposite_legendary.c`: a prototype (`LARECOMP_SV_OPPOSITE_LEGENDARY=1`, off by default, on the Enhancements page but not in Complete Edition):
  Area Zero's second legendary (event `sub_018`) once more as the other game's, after this game's own is caught (from
  the next start of the game: the scene is read once). Its scene file is a layer (`cache/opposite_legendary/`, made by
  `tools/za/sv_opposite_legendary.py` from the player's files), its species changed as the game reads it; the version
  answers go through `sv_cross_version.c`. Never write the event's state (save data: InProgress would bring this game's
  own back). That the other one was caught: `sv_opposite_save.c`. `[opposite]` log lines.
  `tools/test_sv_opposite_legendary.py`.
- `runtime/hle/sv_opposite_save.c`: `save_0/opposite_legendary.txt`, the saves that have the other game's legendary
  already, each by the first half of the SHA-256 it ends in: never by folder or trainer, so a save swapped, restored or
  older isn't taken for one that has it. Added to after a commit, once the save on the disk is whole and holds a
  Pokémon of the event's by the save's own trainer (one traded isn't) that the one loaded hadn't, and with every
  later save of the same trainer ID (option off too). The save played is the one the game read last: the title's backup
  screen (Up + B + X) reads `backup`, going back reads `main` again. Any doubt (no file, damaged, a later version's): not
  caught (met again rather than lost). Whoever changes a save in place carries its line over: the start screen's editors
  go through `launcher::edit_save_in_place` (`runtime/ui/launcher/infra/save_edit.h`; not part of `SaveEditGuard`: an import
  or a restore puts another save there). `tools/test_sv_save_edit.py`. Apart from the list, and never written down:
  whether the player has a Koraidon / Miraidon in the party or the 32 boxes, whatever it came from
  (`sv_opposite_save_owned`; the one they ride, form argument 1, isn't counted); then nobody stands there either.
  The save's format: `sv_save_format.h`. `tools/test_sv_opposite_save.py`.
- `runtime/ui/battle_poll.cpp` + `tools/presence-worker/battle.js`: the start screen's "Daily Poll" (`battle` in the code: two Pokémon, one vote,
  counts only for who has voted, 3 days of history, pairs listed in the worker; `battle_poll` in the settings). A button in
  the status bar opens it (`launcher/views/battle_view.cpp`). The worker needs a deploy to change. `tools/test_battle_poll.py`.
- `runtime/nvn/vulkan/device.c`: present, `[mem]` and `[scale]` log lines, screenshots.
- `runtime/nvn/maxwell/translate.c`: Maxwell shader -> GLSL/MSL.
- `runtime/ui/launcher.mm`: the start screen (game-file setup, save import, update check).
- `runtime/ui/menu.mm`: the F1 settings menu.
- `runtime/hle/*`: host-side function hooks. The Zelda-only ones (warp, souls, digs, rando, cheats...) read Zelda
  addresses through `GA()` (`runtime/game_addresses.h`); for Scarlet/Violet that table is Zelda 1.0.0's and the hooks are gated
  off by `g_game_is_la`. Any new per-frame or per-draw code that reads or writes `GA()` must check it.
- Some runtime decisions were inherited from the ZA Recomp / PokeL-ARecomp forks this project descends from (saves
  written in place, no heap chunks, pacer off); `tools/za_patches.py` and `tools/pla_patches.py` are their leftovers,
  kept only so the generator and its tests stay unchanged (`GAMELIB_ID`).
- Issue numbers in comments that came from upstream (`issue #205`, `#19`, ...) are LAS Recomp's
  (github.com/peiikai/LASRecomp/issues), not this repository's: kept as they are so upstream merges stay clean.
  Link's Awakening-only code (randomizer, cosmetics, hint sheet, LiveSplit, `runtime/nvn/shader_variants.txt`...) is
  kept for the same reason; it is gated off for Scarlet/Violet (`g_game_is_la`, and the menus' `menu_la_rows()`).
- `runtime/ui/launcher.mm` is PokeV-Recomp's own start screen (not upstream's): upstream launcher changes are ported by
  hand. Never delete `romfs.bin` there - it is the game's only data (zaimport writes no romfs/).
- `tools/za/` (name kept from the fork): the game's scripts (perf runs, log watcher, stack symbolizer, texture and font tools).

## Building (Windows, Git Bash)

One-time setup: `tools/setup_windows.ps1` (MSYS2 UCRT64 toolchain). Fast exe rebuild:

    (export PATH="/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH"; make -j"$(nproc)" B=build/za-dist \
      DEPS="$PWD/build/deps-win" RELEASE=1 GENARCH=-march=x86-64-v3 GENOPT="-O1 -DGUEST_VOLATILE" \
      build/za-dist/lasrecomp.exe)

- Keep the PATH change in a subshell: an exported MSYS PATH breaks `cmd` in later commands.
- `build/za-dist/lasrecomp.exe` has no DLLs next to it, so it can't start from there. Copy `lasrecomp.exe` and
  `lasrecomp.dll.a` into `build/dist-za/PokeV-Recomp/` (the test copy) and run that.
- **`GAMELIB_ID`** (Makefile) hashes the generator sources, `cpu.h`, `simd*.h`, `gamelib.h`, `hle_symbols.txt` and the
  flags. Changing any of them makes every player recompile the game (10-30 min). Runtime, Vulkan and UI changes
  don't, so prefer them.
- LF line endings everywhere (`core.autocrlf=false`, set by the setup script).

## Testing and debugging

- Test windows ignore keyboard and controller. Warn the user before starting one, and never kill or replace their
  running game.
- `tools/za/perf-win.sh`: a scripted run on a scratch copy (never touches the player's save, settings or caches).
  Takes `GAME=`, `EXE=`, `IN=@<recorded input>`, `SAVE=`, `INI=`, `T=`. Settings and data paths must be absolute
  Windows paths, or the run silently uses defaults.
- Record input: `LARECOMP_RECORD_INPUT=<file>`. Replay: `LARECOMP_INPUT=@<file>`.
- `GAME=<install> tools/za/watch-log.sh`: follows `logs/play.log` live (hitches, errors, crashes, `[shot]`).
- Profiling:
  - `LARECOMP_VK_PROF=1`: ms per second by category in the fps line (recorder, set reuse, key memo stats too).
  - `[slow]` lines: every frame over `LARECOMP_SLOW_FRAME_MS` (default 50) with what it did.
  - `LARECOMP_SAMPLE=<delay>,<dur>` with `LARECOMP_SAMPLE_EXEC=1`: stack sampling of the command-list thread into
    `build/stacks.txt`; symbolize it with `tools/za/stacks.py`. Without `_EXEC`: every thread's instruction pointer
    (~30 Hz each) into `<data root>/build/samples.txt`, for `tools/za/samples.py`. Run with `LARECOMP_RENDER_THREAD=0`
    to stack-sample the game thread.
  - `LARECOMP_PROF_SVC=1`: kernel calls over 10 ms, and per-thread call counts (`[svcprof]`).
  - `LARECOMP_LOG_READS=<file>`: every RomFS read with its time and duration.
- Windows: never `VirtualQuery` inside the guest window on a hot path. It measures the run of like pages, GBs here,
  ~15 ms a call (it made every file read 3 ms and every first touch of guest memory slow until 2026-10-27).
- Test runs read an ini with `fps60 = 0`: pass `LARECOMP_FPS=60`, or the fps line shows 30.
- In game: F1 opens the menu, F9 dumps the next frame's passes, F10 saves a screenshot to `screenshots/`.
- Kill switches for recent changes, to bisect visual bugs:
  - `LARECOMP_VK_GMEM_FAST=0` (with issue #27's uniform-buffer staging, unless `LARECOMP_VK_UBO_STAGE=1`),
    `LARECOMP_VK_UBO_STAGE=0` (that staging alone), `LARECOMP_VK_GFAST_MERGE=0`, `LARECOMP_IB_GUARD=0`, `LARECOMP_VK_CLAMP_COLOR=0`,
    `LARECOMP_WARP_EMU=0`
  - `LARECOMP_VK_SUBMIT_EACH=1`, `LARECOMP_VK_BATCH_DRAWS=<n>`
  - `LARECOMP_RENDER_THREAD=0` (translate on the game thread), `LARECOMP_VK_RECORDER=0`, `LARECOMP_VK_NO_SET_REUSE=1`,
    `LARECOMP_VK_NO_KEY_MEMO=1`, `LARECOMP_VK_NO_CBUF_LEAN=1`
  - `LARECOMP_VK_PAGES_OUTSIDE=0`, `LARECOMP_VK_NO_SLOT_MEMO=1`
  - `LARECOMP_VK_ADDR_REPORT=1`: the GPU address binding report on AMD's Windows driver, off there by default (issue
    #286: the game got slower the longer it ran); `=0` off anywhere
  - `LARECOMP_ISSUE22_FIX=0`: issue #22's workaround off (draw E, the Terastallized Water moves' particle draw, with
    its own vertex shader again: it stops NVIDIA GPUs; `docs/issue-22-gpu-hang.md`)
  - `LARECOMP_LATE_DISCARD=0`: issue #191's workaround off (the local lights' discard at the end of their shader: RADV's
    compiler draws discarded pixels on RX 7000 / 9000; `late_discard.h`), `=1` with any driver
  - `LARECOMP_SKY_MOON=0`: the Moon as wide as its shader makes it (16:9: stretched in ultrawide; `sky_moon.h`)
  - `LARECOMP_WATER_MODE=0` screen search, `1` SSPR, `2` planar (F1 > Reflection method); `LARECOMP_WATER_SKY_MATCH=0`
    (the reflection cube unscaled), `LARECOMP_WATER_CUBE=0` (the lighting's cube, not the water's)
- Unit and fuzz tests exist (`tools/test_translate.sh`, `test_vk_pipelines.sh`, `test_lift.py`, `test_simd.py`,
  `test_flagfuse.py`, `test_regpromote.py`) but there is no CI. Most checks are real game runs.

## Rules

- Never commit or attach Nintendo files: game files, `extracted/`, `generated/`, fonts, textures, saves.
- Mods from GameBanana etc. are not ours to bundle. They go in the player's `mods/` folder only.
- Comments follow the existing style: dense, explaining *why*, with parenthetical asides and the env var that
  changes the behaviour. Match it.
- Guest threads are real host threads, around 150. Any shared kernel state needs a lock (`g_klock`, or
  `g_mlock` for the memory map).

# Pokémon Compass

[Pokémon Compass](https://www.nexusmods.com/pokemonscarletandviolet/mods/21) is an overhaul mod for Scarlet and Violet. It
isn't part of PokeV-Recomp and isn't shipped with it: players download it from its own page.

## For players

1. Download the **Standalone** file, 2.1.1.1, from the mod's page (Scarlet's or Violet's: either works in both games here).
   The separate "ROMFS Release Trinity" file isn't a complete mod.
2. Start screen > Mods: drop the file on the window, or *Install a folder* if you extracted it.
3. Press PLAY. The first time, the mod's code is prepared (a few seconds).

- Compass needs a new save: start screen > Games > Saves & Backups > New game (your save becomes a backup, and Restore
  brings it back; turn Compass off before you play it again). With a save made without Compass
  the game says "An error occurred. Unable to load save." That is Compass's own check (its boot script looks for
  `Compass_TrainerSeed` in the save), not a damaged save; with the mod off it loads again.
- With other mods on, the one higher in the list wins where both change the same file. A translation above Compass replaces
  its texts.
- Raids and Link Play: everyone needs the same Compass version.
- Another version of Compass says "Its code doesn't run here" in the Mods list until PokeV-Recomp supports it.

## How it works

The mod has two halves: `romfs/` (game files, a layer like any mod's: `runtime/services/fs.c`) and `exefs/subsdk9`, an
[exlaunch](https://github.com/shadowninja108/exlaunch) module. Its scripts call functions that only the module adds, so one
is never used without the other (`sv_plugin_blocks`).

On a Switch the module writes branches into the game's code. The game's code is compiled C here, so:

- `tools/sv_patches.py`: the game code asks `runtime/sv_plugin.c` at each site the module hooks (`SV_PLUGIN_ENTRY`,
  `SV_PLUGIN_INLINE`). Without the mod that is one load and a branch.
- `gamebuild_plugin` (`runtime/gamebuild.c`): `gen.py subsdk9 <file> 0x700b000000 <out> --plugin`, compiled into
  `cache/plugins/<generator id>-P<module id>`. Turning the mod on or off doesn't touch the game code.
- `sv_plugin_patches`: exlaunch's functions that reach into the running system are replaced with the runtime's.

| Site in main | Kind | What it is |
|---|---|---|
| 0x3b420 | function | keeps the Lua state |
| 0x4c550 | function | adds the `compass.*` Lua functions |
| 0x1781ce8, 0x183b3e4, 0x114e98c | function | |
| 0x108370c | instruction | replaced: `w21` = 1 |
| 0x1141ba0 | instruction | the number of Pokémon that get experience; hooked again when the setting changes |

Compass's exlaunch differs from the public one: an inline hook returns *past* the instruction it displaced. At 0x1141ba0
that skips a `tst` whose flags the next branch reads; PokeV-Recomp runs it, on the value the callback left (see the
comment at `SV_PLUGIN_INLINE`).

## A new version of Compass

Both lists name exact builds: `PLUGINS` (`runtime/sv_plugin.c`) and `SV_PLUGINS` (`tools/sv_patches.py`), by module ID. For a
new one, check in its disassembly: the offsets in `SV_PLUGIN_REPLACED`, the ones in `sv_plugin_loaded`, and the sites its
two installers hook. A new site changes the game code (`GAMELIB_ID`: every player's is updated).

Tests: `tools/test_sv_plugin.py`. Log lines: `[plugin]`.

# Nuzlocke mode (Pokémon Scarlet / Violet 4.0.0)

Code: `runtime/hle/sv_nuzlocke.c` (rules, record), `sv_battle_tower.c` (switch question, bag), `services/ldn.c` (local
play), `ui/menu.mm` (questions, game over, F1 > Nuzlocke),
`ui/nuzlocke_rules_text.h` (the rules in words), `ui/launcher/views/tools_view.cpp` (Tools > Nuzlocke), `tools/sv_patches.py` (`_sv_nuzlocke_hp`, `_sv_nuzlocke_exp`:
changing either makes every player recompile the game). Tests: `tools/test_sv_nuzlocke.py`, `test_sv_battle_tower_c.py`,
`test_net_services.py`, `test_sv_prologue.py`; `tools/za/sv_nuzlocke_data.py` checks the families and the bosses' levels against the
player's own game files (not in CI: it needs the game).

## Rules

Picked on the "Enrollment complete!" screen of a new adventure, for that adventure; it can't be turned on later. They begin
with the first Poké Ball in the bag.

Every rule but permanent death (with the game over) and no Link Play can be turned off and on again for that save, in F1 > Nuzlocke or in the
start screen's Tools > Nuzlocke (issue #280). Both explain the rules as well (the start screen: an (i) on each rule's
card, and a show / hide button for how they work together). With no run under way there, the start screen's toggles set what new runs start with (`nuzlocke_rules_off` in
`larecomp.ini`).

| Toggle | Record | Turned off |
|---|---|---|
| One catch per area | `off areas` | any number of catches; a shiny one's line on the screen goes too |
| No duplicates | `off dupes` | a family can be caught again |
| Level cap | `off cap` | experience as in the game |
| No switching between opponents | `off set` | the game asks "switch Pokémon?" (its Switch style) |
| No items in battle | `off bag` | the bag is in the battle menu; the items that revive still do nothing |
| Exp. Share off | `off expshare` | the player's own Exp. Share setting applies |

Areas and families are written down whether their rule is on or not, so a rule turned on again knows of the catches made
meanwhile. A change during a battle may only show from the next one. The start screen writes only a whole record (version 2,
check line right); a run that is over or given up can't be changed.

No Link Play is locked for the first release: in a room no rule applies (the game's data can't be changed on one side only),
so a run that could open one would get around permanent death.

| Rule | How it is told |
|---|---|
| A party Pokémon whose HP reaches 0 is dead | the one store of the current HP (0x7000e149ac), by the Pokémon's encryption constant |
| Nothing brings it back | the same store; the items that revive do nothing, Revival Blessing has 0 PP |
| The whole party dead: game over | at the next heal; Boxes, eggs and empty slots don't count |
| Tera Raids and Let's Go battles count | whatever writes a party Pokémon's HP goes through that store (raids: seen in the game; Let's Go: not yet) |
| Battle Tower: nothing counts | see below |
| One catch per area | the battle's result says "caught"; the area is the map's place name label |
| Dupes Clause | no second catch from an evolutionary family; the area stays free; see below |
| Shiny Pokémon are free | TID ^ SID ^ PID of the battle's opponent < 16; doesn't use the area up; goes before the Dupes Clause |
| Level cap | the store of the experience (0x7000df0938), cut to what the cap level needs |
| No switch question, no bag | the Battle Tower's two changes, in every battle; Poké Balls have their own button |
| No local play | rooms are neither made nor joined; with one open all the same, no HP, PP or item is changed |

Areas: places without a name are one area for each map (Paldea, Kitakami, Blueberry). An area is written down with the game's
next save, so closing without saving loses the Pokémon and frees the area together. A raid's catch uses no area up.

Level cap: the ace of the lowest-level boss not yet beaten, in whatever order they are fought. Levels from the game's own
tables: Katy 15, Klawf 16, Brassius 17, Bombirdier 20, Giacomo 21, Iono 24, Mela 27, Orthworm 29, Kofu 30, Atticus 33, Larry 36,
Ryme 42, Tulip 45, Great Tusk or Iron Treads 45, Grusha 48, Ortega 51, Eri 56, Dondozo 57; then 67 until the credits, then none.
A Pokémon already past the cap keeps its level and gains nothing. If one of the 18 flags can't be read there is no cap. The bosses of
the DLC don't count: before the credits the Teal Mask is under the main story's cap.

Every way of gaining experience ends in one function (0x7000df07a4), which has the hook: battles, Let's Go, Exp. Candy and Rare
Candy. **A candy is spent even if it does nothing**: the game's scripts only refuse one at level 100, and take it out of the bag
before they give the experience. Seen in the game: a Rare Candy at the cap goes (20 -> 19), "Lv. Up!" shows for a moment and the level
stays; an Exp. Candy XL (30,000) stops at the cap level's first point and the rest is lost.

## The Battle Tower is not part of the run

`sv_tower_state() == TOWER_RUNNING` from the draw of the tournament's opponents until its last result. The game writes the
party's HP at the end of a battle about 1.4 s *before* the scripts read that result, so the tournament still counts as running
then. `tower_update` doesn't rely on that order: a battle that began in the tournament stays exempt until it closes, and 5 s
longer. A battle that begins after the tournament ends counts at once. The state is kept in memory only: a restart clears it.

With the Battle Tower option **off**, the Academy Ace Tournament is the game's own and its faints count. So they do if the option is
on but the Tower's teams aren't there: not made yet, or another mod changes the trainers' file.

The 5 s are for battles only seen by their HP. A Let's Go faint has no battle of its own in the scripts, so one in those 5 s wouldn't
count; the player is still inside the academy then, where there are no wild Pokémon.

## The record

`save_0/nuzlocke.txt`, in the save's folder (backups carry it). Version 2: `nuzlocke 2`, `started`, `<EC> Lv.<n> <name>`,
`area <label>`, `family <species> <name>`, `event <time> <kind> <text>`, `off <rule>`, `over`, `given up`, `check <FNV-1a of what is before it>`. It is written to
`nuzlocke.txt.new`, synced and renamed. On loading: a damaged file gives way to a whole `.new`; without one, every line that can
be read counts and the file is kept as `nuzlocke.txt.damaged`, once the new one is whole on the disk. Version 1 (test builds) had no first number and no check: its
dead are kept, its areas are not (any battle used them up).

A death is written at once; areas, families and events with each save of the game. The game's own backup save (Up + X + B on the title
screen) doesn't bring an older record back: the dead stay dead and the areas used. The start screen's backups do carry it.

## The story's own catches

Ogerpon and Terapagos have to be caught for the story to go on (Bloodmoon Ursaluna and Pecharunt, of side stories, work the same).
They are never refused, whatever the area or the family, and use no area up; the family is registered.

The game marks them itself. Their battles are set up with Poké Balls off (field 51 of the setup, as in a Tera Raid) and, when they
are won, the game asks which ball to use; field 124 makes that question ignore the cancel button. The scripts set 124 for these four
battles only, and the scripts and the table of event battles are the same files in Scarlet and Violet. As the balls were already off in
them, the area rule never got in the way; reading 124 makes sure of it.

`eventEncount` of `eventBattlePokemon_array.bin` is not that mark: optional legendaries have it and Terapagos doesn't.
Optional one-time Pokémon (the Treasures of Ruin, the Loyal Three, the Snacksworth legendaries, Meloetta...) are ordinary catches: they are refused in a used
area. No scene of the main story waits for one of them to be caught.

## The Dupes Clause

A family is registered by any catch: in the wild, shiny or in a Tera Raid (whose catches are never refused). From then on its
other members have Poké Balls off, dead or alive, wherever the first one went: only the record is asked. Gifts, trades, eggs
and the first partner aren't catches and register nothing.

A family is the species its members' eggs hatch, from the game's own species table in memory (`avalon/data/personal_array.bin`,
field 15), so there is no list to keep. Against the evolutions of the same file: the 733 species in the game make 381 lines and 380
families, one hatched species for each line, every branch and special evolution included; only Manaphy and Phione, which don't
evolve into each other, come out as one. Gimmighoul and Gholdengo alone have no hatched species there (0) and are a family by
themselves. It goes by species, not by form: Wooper of Johto and of Paldea are one family, with Quagsire and Clodsire. If the table can't be read
nothing is refused.

`family` lines are written with the game's next save, as areas are. A record of a test build from before them has none, and none is
made up: its events only have nicknames. The dead and the areas are kept; the families start with the next catch.

## Scarlet and Violet

Compared on 2026-12-23, version 4.0.0 with both DLCs: the 408,641 data files are the same, byte for byte, scripts, trainers, event
battles and species included. The programs differ in one function (0x700149b9c8, four instructions: which of the two it is) and their
build id. So addresses, flags, areas, bosses and families are the same. That is about the files: see below for what was played.

## The mark on the screen

F1 > Nuzlocke > Nuzlocke Watermark (settings `nuzlocke_watermark`, on by default): a small white mark in the picture's bottom left
corner while a run is on and the game is being played. Only to be seen: `runtime/hle/sv_nuzlocke_mark.c` reads and writes nothing of
the run, and `sv_nuzlocke.c` doesn't know of it. It is there with the field's own display (the map in the corner) and in battles,
and goes with it: menus, bag, map, talks, scenes, loads (a Tera Raid's too), a battle's Pokémon screen, the title screen, F1. A
battle's own scenes, as a raid's opening, keep it. 32 pixels a side on a 1080-line picture, 70% opaque,
as much of any other size; with 16:9 kept on a wider screen it stays in the picture, not in the bars.

The drawing: `docs/nuzlocke/watermark.png`, trimmed by `tools/make_nuzlocke_mark.py`, which makes `runtime/ui/nuzlocke_mark_image.h`
from it. Tests: `tools/test_sv_nuzlocke_mark.py`, `test_settings.py`.

## To check by hand

Test saves only. `LARECOMP_NUZLOCKE_LOG=1` logs every HP and experience change of the party.

1. *(done 2026-12-23)* **Battle Tower**, whole: option on, a Nuzlocke save past the story, one Pokémon faints and then a loss with the whole team.
   Expected: `in the Battle Tower: not a death`, F1 > Nuzlocke shows the same number of dead, no game over; 5 s later
   `faints count again`.
2. **Let's Go**: send a Pokémon out with R until it is low; the log must show its HP written, and a faint `DIED`.
3. **Exp. Candy**, several at once (the quantity box) across the cap, and one on a Pokémon that could evolve.
4. **Trainer battle**: a double knock-out, no switch question, no bag, a forced switch works.
5. *(done 2026-12-23: Giacomo, 21 to 51)* **Boss beaten**: the cap goes up with a line on the screen, first with one out of order.
6. **Area**: catch one, change area, come back; a cave, a town, Kitakami and Blueberry.
7. **Dupes Clause**: meet the evolution, or the regional form, of one caught before, dead and in a Box.
8. *(pending: never seen in the game yet)* **Story catch**: Ogerpon or Terapagos in a used area: the log says `the story's own catch, always allowed`, the ball is asked for
   after the battle, the area count stays, and the next wild Pokémon there still has no Poké Balls;
   F1 > Nuzlocke has one more family. For each of the four:
   - keep a copy of the save's folder from just before it, and use up the area first with an ordinary catch;
   - lose the battle once: it can be tried again, nothing was caught in the log (`battle over ...: nothing caught`);
   - win, throw the ball: `battle over ...: caught, area not used up`; save, close the game, open it: the family is still there;
   - with one of the same family caught before (Ursaluna: a Teddiursa): caught all the same.
9. **Link Play**: opening or joining a room is refused with a line on the screen.
10. **Whole party dead** in a normal battle: game over at the Pokémon Center.
11. **Second session**: load a save of the run, catch one, save, close, open: areas and families in F1 > Nuzlocke are the same.

Test switches: `LARECOMP_NUZLOCKE=1` / `0`, `LARECOMP_NUZLOCKE_TEST=1` (any damage kills), `LARECOMP_NUZLOCKE_CAP=<level>`,
`LARECOMP_TOWER_TEST=1` (every battle is the tournament's).

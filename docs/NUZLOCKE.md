# Nuzlocke mode (Pokémon Scarlet / Violet 4.0.0)

Code: `runtime/hle/sv_nuzlocke.c` (rules, record), `sv_battle_tower.c` (switch question, bag), `services/ldn.c` (local
play), `ui/menu.mm` (questions, game over, F1 > Nuzlocke), `tools/sv_patches.py` (`_sv_nuzlocke_hp`, `_sv_nuzlocke_exp`:
changing either makes every player recompile the game). Tests: `tools/test_sv_nuzlocke.py`, `test_sv_battle_tower_c.py`,
`test_net_services.py`.

## Rules

Picked on the "Enrollment complete!" screen of a new adventure, for that adventure; it can't be turned on later. They begin
with the first Poké Ball in the bag.

| Rule | How it is told |
|---|---|
| A party Pokémon whose HP reaches 0 is dead | the one store of the current HP (0x7000e149ac), by the Pokémon's encryption constant |
| Nothing brings it back | the same store; the items that revive do nothing, Revival Blessing has 0 PP |
| The whole party dead: game over | at the next heal; Boxes, eggs and empty slots don't count |
| Tera Raids and Let's Go battles count | whatever writes a party Pokémon's HP goes through that store (raids: seen in the game; Let's Go: not yet) |
| Battle Tower: nothing counts | see below |
| One catch per area | the battle's result says "caught"; the area is the map's place name label |
| Shiny Pokémon are free | TID ^ SID ^ PID of the battle's opponent < 16; doesn't use the area up |
| Level cap | the store of the experience (0x7000df0938), cut to what the cap level needs |
| No switch question, no bag | the Battle Tower's two changes, in every battle; Poké Balls have their own button |
| No local play | rooms are neither made nor joined; with one open all the same, no HP, PP or item is changed |

Areas: places without a name are one area for each map (Paldea, Kitakami, Blueberry). An area is written down with the game's
next save, so closing without saving loses the Pokémon and frees the area together. A raid's catch uses no area up.

Level cap: the ace of the lowest-level boss not yet beaten, in whatever order they are fought. Levels from the game's own
tables: Katy 15, Klawf 16, Brassius 17, Bombirdier 20, Giacomo 21, Iono 24, Mela 27, Orthworm 29, Kofu 30, Atticus 33, Larry 36,
Ryme 42, Tulip 45, Great Tusk or Iron Treads 45, Grusha 48, Ortega 51, Eri 56, Dondozo 57; then 67 until the credits, then none.
A Pokémon already past the cap keeps its level and gains nothing. If one of the 18 flags can't be read there is no cap.

## The Battle Tower is not part of the run

`sv_tower_state() == TOWER_RUNNING` from the draw of the tournament's opponents until its last result. The game writes the
party's HP at the end of a battle about 1.4 s *before* the scripts read that result, so the tournament still counts as running
then. `tower_update` doesn't rely on that order: a battle that began in the tournament stays exempt until it closes, and 5 s
longer. A battle that begins after the tournament ends counts at once. The state is kept in memory only: a restart clears it.

With the Battle Tower option **off**, the Academy Ace Tournament is the game's own and its faints count.

## The record

`save_0/nuzlocke.txt`, in the save's folder (backups carry it). Version 2: `nuzlocke 2`, `started`, `<EC> Lv.<n> <name>`,
`area <label>`, `event <time> <kind> <text>`, `over`, `given up`, `check <FNV-1a of what is before it>`. It is written to
`nuzlocke.txt.new`, synced and renamed. On loading: a damaged file gives way to a whole `.new`; without one, every line that can
be read counts and the file is kept as `nuzlocke.txt.damaged`. Version 1 (test builds) had no first number and no check: its
dead are kept, its areas are not (any battle used them up).

## Open: the Dupes Clause

Not implemented. Options, for the player to pick from: (a) none, as now; (b) by species: one already caught can't be caught in
a new area, and doesn't use it up; (c) by evolution family, the usual rule, which needs the family table (personal data) read;
and whether the dead count as owned. It would go in `battle_begins`, next to the shiny exemption.

## To check by hand

Test saves only. `LARECOMP_NUZLOCKE_LOG=1` logs every HP and experience change of the party.

1. **Battle Tower**, whole: option on, a Nuzlocke save past the story, one Pokémon faints and then a loss with the whole team.
   Expected: `in the Battle Tower: not a death`, F1 > Nuzlocke shows the same number of dead, no game over; 5 s later
   `faints count again`.
2. **Let's Go**: send a Pokémon out with R until it is low; the log must show its HP written, and a faint `DIED`.
3. **Rare Candy and Exp. Candy** at the cap: the level must not change (`level cap` in the log); is the candy spent?
4. **Trainer battle**: a double knock-out, no switch question, no bag, a forced switch works.
5. **Boss beaten**: the cap goes up with a line on the screen, first with one out of order.
6. **Area**: catch one, change area, come back; a cave, a town, Kitakami and Blueberry.
7. **Link Play**: opening or joining a room is refused with a line on the screen.
8. **Whole party dead** in a normal battle: game over at the Pokémon Center.

Test switches: `LARECOMP_NUZLOCKE=1` / `0`, `LARECOMP_NUZLOCKE_TEST=1` (any damage kills), `LARECOMP_NUZLOCKE_CAP=<level>`,
`LARECOMP_TOWER_TEST=1` (every battle is the tournament's).

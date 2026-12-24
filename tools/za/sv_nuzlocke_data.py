#!/usr/bin/env python3
"""Checks what the Nuzlocke mode (runtime/hle/sv_nuzlocke.c) takes for granted about Pokémon Scarlet / Violet's data, against the
player's own copy: every species' family, and the 18 bosses' levels. Not a CI test: it needs the game.

    sv_nuzlocke_data.py <extracted/romfs.bin> <libooz.so>

- Families: a family is the species its members' eggs hatch (personal_array.bin, field 15). Every line of species joined by
  evolutions (field 23) must have exactly one, and two lines must never share one, but for the exceptions below.
- Bosses: the BOSSES table's levels against the strongest Pokémon of trdata's *_leader_01 / *_boss_01 and of the titans'
  rows (nusi_*) in eventBattlePokemon."""
import collections, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sv_battle_tower as tower, trinity

FILES = {'personal': tower.FILES['personal'], 'trdata': tower.TRDATA,
         'event': 'world/data/battle/eventBattlePokemon/eventBattlePokemon_array.bin'}
SHARED = {489: {489, 490}}   # Phione and Manaphy: one family, no evolution between them
NO_EGG = {976, 977}          # Gimmighoul and Gholdengo: field 15 is 0 (NO_EGG_FAMILY)
# Whose rows a boss of the table is (the titans' by the game's own species numbers; Dondozo's battle has Tatsugiri's too)
ROWS = {'Katy': ['gym_mushi_leader_01'], 'Brassius': ['gym_kusa_leader_01'], 'Iono': ['gym_denki_leader_01'], 'Kofu': ['gym_mizu_leader_01'],
        'Larry': ['gym_normal_leader_01'], 'Ryme': ['gym_ghost_leader_01'], 'Tulip': ['gym_esper_leader_01'], 'Grusha': ['gym_koori_leader_01'],
        'Giacomo': ['dan_aku_boss_01'], 'Mela': ['dan_hono_boss_01'], 'Atticus': ['dan_doku_boss_01'], 'Ortega': ['dan_fairy_boss_01'],
        'Eri': ['dan_kakutou_boss_01'], 'Klawf': ['nusi_962_01'], 'Bombirdier': ['nusi_959_01'], 'Orthworm': ['nusi_944_01'],
        'Great Tusk / Iron Treads': ['nusi_978_01', 'nusi_986_01'], 'Dondozo': ['nusi_931_01', 'nusi_952_01']}


def rows(d):
    fb = trinity.FB(d)
    n, p = fb.vec(fb.table(fb.u32(0))[0])
    for i in range(n): yield fb, fb.table(p + 4 * i + fb.u32(p + 4 * i))


def families(d):
    """-> (lines of species joined by evolutions, {species: what its eggs hatch}); a species whose forms differ is an error"""
    line, hatch, evolves = {}, {}, []

    def top(s):
        while line.setdefault(s, s) != s: s = line[s]
        return s
    for fb, t in rows(d):
        if not t[1] or not d[t[1]]: continue  # (not in this game)
        species, form = struct.unpack_from('<HH', d, t[0])
        egg = struct.unpack_from('<H', d, t[15])[0]
        assert hatch.setdefault(species, egg) == egg, f'species {species}: form {form} hatches from another egg'
        top(species)
        if t[23]:
            n, p = fb.vec(t[23])
            evolves += [(species, struct.unpack_from('<H', d, p + 16 * j + 12)[0]) for j in range(n)]
    for a, b in evolves:
        assert b in hatch, f'{a} evolves into {b}, which is not in the game'
        line[top(b)] = top(a)
    lines = collections.defaultdict(set)
    for s in hatch: lines[top(s)].add(s)
    return list(lines.values()), hatch


def check_families(d):
    lines, hatch = families(d)
    for one in lines: assert len({hatch[s] for s in one}) == 1, f'{sorted(one)}: more than one family'
    by_egg = collections.defaultdict(set)
    for s, egg in hatch.items(): by_egg[egg].add(s)
    assert by_egg.pop(0) == NO_EGG and NO_EGG in lines, 'the species without an egg'
    for egg, group in by_egg.items():
        assert egg in group, f'{egg}: not of its own family'
        assert group in lines or SHARED.get(egg) == group, f'{sorted(group)}: one family, not one line'
    return f'{len(hatch)} species, {len(lines)} lines, {len(by_egg) + 1} families'


def check_bosses(trdata, event, source):
    levels = {r['trid']: max(r[f'poke{i}'].get('level', 0) for i in range(1, 7) if r.get(f'poke{i}')) for r in tower.decode(trdata)
              if r['trid'].endswith(('leader_01', 'boss_01'))}
    for fb, t in rows(event):
        at = t[0] + fb.u32(t[0])
        name = event[at + 4:at + 4 + fb.u32(at)].decode()
        if not name.startswith('nusi_'): continue
        poke = fb.table(t[1] + fb.u32(t[1]))
        levels[name] = struct.unpack_from('<H', event, poke[3])[0]
    table = {n: int(v) for n, v in re.findall(r'\{"WEVT_\w+", "([^"]+)", (\d+)\}', source)}
    assert set(table) == set(ROWS), f'the table and this script name other bosses: {set(table) ^ set(ROWS)}'
    for name, ids in ROWS.items():
        assert max(levels[i] for i in ids) == table[name], f'{name}: {table[name]}, in the game {[levels[i] for i in ids]}'
    return f'{len(table)} bosses'


if __name__ == '__main__':
    if len(sys.argv) != 3: raise SystemExit(__doc__)
    got = tower.extract(tower.open_packs(sys.argv[1]), tower.ooz_unpack(sys.argv[2]), FILES)
    with open(os.path.join(tower.HERE, '..', '..', 'runtime', 'hle', 'sv_nuzlocke.c'), encoding='utf-8') as f: source = f.read()
    print(check_families(got['personal']))
    print(check_bosses(got['trdata'], got['event'], source))
    print('ok')

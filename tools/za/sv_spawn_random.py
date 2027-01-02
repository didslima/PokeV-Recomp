#!/usr/bin/env python3
"""The spawn randomizer's data (runtime/hle/sv_spawn_random.c, issue #250): what the runtime can't read from
the game's memory yet, taken from the player's own data.trpfs: each species' base stat total, and the companions the
encounter tables' rows spawn beside their Pokémon. Never shipped.

usage: python tools/za/sv_spawn_random.py --ooz <libooz.so> --romfs <extracted/romfs.bin> <data folder>
"""
import argparse, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sv_hisui_forms as forms
import sv_opposite_legendary
import trinity

SEX, LEVEL_MIN, LEVEL_MAX, LOT, BAND_SPECIES, BAND_FORM = 1, 3, 4, 5, 23, 25
STATS = 22  # (the species row's base stats, a byte each)
TABLES = (forms.TABLE,) + tuple(f'world/data/encount/pokedata/pokedata_{d}/pokedata_{d}_array.bin' for d in ('su1', 'su2'))


class Error(Exception):
    pass


def make(m, unpack, out):
    """the packs (data.trpfs), (compression, size, raw) -> bytes, the folder -> out/data.txt"""
    find = lambda name: sv_opposite_legendary.find(m, unpack, name)
    personal, tables = find(forms.PERSONAL), [find(t) for t in TABLES]
    lines = []
    for p in forms.parse(personal):
        f, _ = forms.table(personal, p)
        if len(f) <= STATS or f[STATS] is None: continue
        bst = sum(personal[f[STATS]:f[STATS] + 6])
        if bst: lines.append(f's {forms.u16(personal, f[0])} {forms.u16(personal, f[0] + 2)} {bst}')
    for table, p in ((t, p) for t in tables for p in forms.parse(t)):
        v = {k: x for k, (_, x) in forms.values(table, p).items()}
        who = f'{v[forms.SPECIES]} {v.get(forms.FORM, 0)}'
        if v.get(SEX): lines.append(f'x {who}')  # (a row that forces a sex: its species is left as it is)
        if v.get(BAND_SPECIES):
            lines.append(f'b {who} {v.get(LEVEL_MIN, 0)} {v.get(LEVEL_MAX, 0)} {v.get(LOT, 0)} '
                         f'{v[BAND_SPECIES]} {v.get(BAND_FORM, 0)}')
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, 'data.txt')
    with open(path + '.part', 'w') as f: f.write('\n'.join(lines) + '\n')
    os.replace(path + '.part', path)
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ooz', required=True)
    ap.add_argument('--romfs', required=True)
    ap.add_argument('data')
    args = ap.parse_args()
    out = os.path.join(args.data, 'cache', 'spawn_random')
    try: print('made', make(trinity.open_trpfs(args.romfs), trinity.Oodle(args.ooz).unpack, out))
    except (Error, sv_opposite_legendary.Error) as e: sys.exit(str(e))


if __name__ == '__main__':
    main()

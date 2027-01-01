#!/usr/bin/env python3
"""How far away wild Pokémon appear (runtime/hle/sv_spawn_distance.c): the game's object generation table with the wild
Pokémon row raised, one copy per level, made from the player's own data.trpfs. Never shipped. The start screen makes them,
by zaprompts --spawn-distance (prompt_textures.py).

usage: python tools/za/sv_spawn_distance.py --ooz <libooz.so> --romfs <extracted/romfs.bin> <data folder>
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sv_opposite_legendary
import trinity

TABLE = 'world/data/system/object_generation_range/object_generation_range_array.bin'
FNV = 0xA8C0B735E5FA5054  # (4.0.0's, FNV-1a 64; what is made of it: sv_spawn_distance.c)
WILD = 1    # ObjectType EncountPokemon
# a row: objectType, minCreateDistance, maxCreateDistance, minDestroyDistance, maxDestroyDistance, maxGenerationNum
GAME = (25.0, 40.0, 45.0, 45.0, 15)
# by level (the farthest a wild Pokémon appears, m): the same, farther, and more of them - the same 15 spread over a
# wider circle would leave the field emptier than the game's
LEVELS = {60: (25.0, 60.0, 65.0, 65.0, 30), 80: (25.0, 80.0, 85.0, 85.0, 48)}


class Error(Exception):
    pass


def change(data, level):
    """the table with the wild Pokémon row set to a level; nothing else moves"""
    out = bytearray(data)
    fb = trinity.FB(data)
    n, rows = fb.vec(fb.table(fb.u32(0))[0])
    for i in range(n):
        e = rows + 4 * i
        f = fb.table(e + fb.u32(e))
        if len(f) < 6 or f[0] is None or data[f[0]] != WILD: continue
        if any(p is None for p in f[1:6]): raise Error('the wild Pokémon row lacks a value')
        now = tuple(struct.unpack_from('<f', data, p)[0] for p in f[1:5]) + (struct.unpack_from('<I', data, f[5])[0],)
        if now != GAME: raise Error(f'the wild Pokémon row is not the game\'s: {now}')
        for p, v in zip(f[1:5], LEVELS[level][:4]): struct.pack_into('<f', out, p, v)
        struct.pack_into('<I', out, f[5], LEVELS[level][4])
        return bytes(out)
    raise Error('no wild Pokémon row')


def make(m, unpack, out):
    """the packs (data.trpfs), (compression, size, raw) -> bytes -> out/<level>/romfs/..., out/.made"""
    try: data = sv_opposite_legendary.find(m, unpack, TABLE)
    except sv_opposite_legendary.Error as e: raise Error(str(e))
    if sv_opposite_legendary.fnv(data, 0xCBF29CE484222325) != FNV: raise Error("not version 4.0.0's table")
    made = os.path.join(out, '.made')
    if os.path.exists(made): os.remove(made)  # (stopped half-way, it isn't made: the runtime checks the files as well)
    for level in LEVELS:
        path = os.path.join(out, str(level), 'romfs', TABLE)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path + '.part', 'wb') as f: f.write(change(data, level))
        os.replace(path + '.part', path)
    with open(made, 'w') as f: f.write('1')
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ooz', required=True)
    ap.add_argument('--romfs', required=True)
    ap.add_argument('data')
    args = ap.parse_args()
    out = os.path.join(args.data, 'cache', 'spawn_distance')
    try: path = make(trinity.open_trpfs(args.romfs), trinity.Oodle(args.ooz).unpack, out)
    except Error as e: sys.exit(str(e))
    print('made', path)


if __name__ == '__main__':
    main()

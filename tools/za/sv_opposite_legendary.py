#!/usr/bin/env python3
"""Area Zero's second legendary (runtime/hle/sv_opposite_legendary.c, a prototype): the scene it stands in, taken from the
player's own data.trpfs to where the runtime lays it over the packs. Unchanged: the runtime changes the species as the game
reads it. Never shipped. The start screen makes it, by zaprompts --opposite-legendary (prompt_textures.py), once it is chosen.

usage: python tools/za/sv_opposite_legendary.py --ooz <libooz.so> --romfs <extracted/romfs.bin> <scarlet|violet> <data folder>
"""
import argparse, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import trinity

SCENE = 'world/scene/parts/event/event_scenario/sub_scenario/sub_018_/sub_018_pre_start_%d.trsog'
FNV = (0xCF60D765A1640626, 0x1BC700CED7339D96)  # (4.0.0's, FNV-1a 64: the runtime has the same)


def fnv(data, h):
    for b in data: h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


class Error(Exception):
    pass


def find(m, unpack, name):
    want, fb = fnv(name.encode(), 0xCBF29CE484222645), trinity.FB(m)  # (the packs' hash of names has a start of its own)
    root = fb.u64(8)
    n, packs = fb.vec(fb.table(root + fb.u32(root))[1])
    for i in range(n):
        off = fb.u64(packs + 8 * i)
        t = fb.table(off + fb.u32(off))
        (nh, hashes), (_, files) = fb.vec(t[0]), fb.vec(t[1])
        for j in range(nh):
            if fb.u64(hashes + 8 * j) != want: continue
            e = files + 4 * j
            f = fb.table(e + fb.u32(e))
            size, at = fb.vec(f[4])
            return bytes(unpack(m[f[1]] if len(f) > 1 and f[1] else 0xFF, fb.u64(f[3]) or size, m[at:at + size]))
    raise Error(f'not in the packs: {name}')


def make(m, unpack, game, out):
    """the packs (data.trpfs), (compression, size, raw) -> bytes, 'scarlet' or 'violet' -> out/romfs/..., out/.made"""
    i = ('scarlet', 'violet').index(game)
    data = find(m, unpack, SCENE % i)
    if fnv(data, 0xCBF29CE484222325) != FNV[i]: raise Error("not version 4.0.0's scene")
    path = os.path.join(out, 'romfs', SCENE % i)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    made = os.path.join(out, '.made')
    if os.path.exists(made): os.remove(made)  # (stopped half-way, it isn't made: the runtime checks the file as well)
    with open(path + '.part', 'wb') as f: f.write(data)
    os.replace(path + '.part', path)
    with open(made, 'w') as f: f.write('1')
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ooz', required=True)
    ap.add_argument('--romfs', required=True)
    ap.add_argument('game', choices=('scarlet', 'violet'))
    ap.add_argument('data')
    args = ap.parse_args()
    out = os.path.join(args.data, 'cache', 'opposite_legendary', args.game)
    try: path = make(trinity.open_trpfs(args.romfs), trinity.Oodle(args.ooz).unpack, args.game, out)
    except Error as e: sys.exit(str(e))
    print('made', path)


if __name__ == '__main__':
    main()

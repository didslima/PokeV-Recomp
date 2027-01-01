#!/usr/bin/env python3
"""The sparkle over a wild shiny Pokémon (runtime/hle/sv_shiny_sparkle.c): the templates of a new emote bubble, made from
the player's own data.trpfs: the game's "?" bubble's, under our name, naming the Tera crystals' sparkle instead of the
"?". No mod's data. Never shipped. The start screen makes them, by zaprompts --shiny-sparkle (prompt_textures.py).

usage: python tools/za/sv_shiny_sparkle.py --ooz <libooz.so> --romfs <extracted/romfs.bin> <data folder>
"""
import argparse, os, re, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sv_opposite_legendary
import trinity

DIR = 'world/obj_template/parts/event/hukidashi_icon'
FROM = 'ef_icon_question'  # the game's bubble copied
NAME = 'pokevs'            # ours (sv_shiny_sparkle.c NAME)
PARTICLES = 'effect/field/jewel/ef_jewel/ef_jewel04.ptcl'


class Error(Exception):
    pass


def set_string(d, old, new):
    """the FlatBuffers string `old` made `new`: the new one appended, everything that pointed at the old one at it"""
    raw = struct.pack('<I', len(old)) + old + b'\0'
    ats = [m.start() for m in re.finditer(re.escape(raw), bytes(d)) if not m.start() % 4]
    refs = [p for p in range(0, len(d) - 3, 4) if p + struct.unpack_from('<I', d, p)[0] in ats]
    if not ats or not refs: raise Error(f'not the template this is made for: no {old.decode()}')
    d += bytes(-len(d) % 4)
    for p in refs: struct.pack_into('<I', d, p, len(d) - p)
    d += struct.pack('<I', len(new)) + new + bytes(4 - len(new) % 4)


def retarget(data):
    """the "?" bubble's template as ours"""
    d = bytearray(data)
    start = f'effect/field/icon/ef_icon/{FROM}.ptcl'.encode()
    set_string(d, start, PARTICLES.encode())
    old, new = FROM.encode(), NAME.encode()
    for s in (old + b'_ParticleComponentT', old):
        set_string(d, s, s.replace(old, new))
    return bytes(d)


def make(m, unpack, out):
    """the packs (data.trpfs), (compression, size, raw) -> bytes -> out/romfs/..., out/.made"""
    files = []
    try:
        sv_opposite_legendary.find(m, unpack, PARTICLES)  # (there, or nothing is made)
        for i in (0, 1):
            data = sv_opposite_legendary.find(m, unpack, f'{DIR}/{FROM}_/{FROM}_{i}.trsot')
            files.append((os.path.join(out, 'romfs', DIR, f'{NAME}_', f'{NAME}_{i}.trsot'), retarget(data)))
    except sv_opposite_legendary.Error as e:
        raise Error(str(e))
    os.makedirs(out, exist_ok=True)
    made = os.path.join(out, '.made')
    if os.path.exists(made): os.remove(made)  # (stopped half-way, it isn't made)
    for path, data in files:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path + '.part', 'wb') as f: f.write(data)
        os.replace(path + '.part', path)
    with open(made, 'w') as f: f.write('1')


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--ooz', required=True)
    ap.add_argument('--romfs', required=True)
    ap.add_argument('out')
    a = ap.parse_args()
    make(trinity.open_trpfs(a.romfs), trinity.Oodle(a.ooz).unpack, a.out)

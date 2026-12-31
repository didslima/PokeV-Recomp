#!/usr/bin/env python3
"""Hisuian Pokémon in Paldea (runtime/hle/sv_hisui_forms.c): the game's own wild encounter table with rows added, made from
the player's own data.trpfs to where the runtime lays it over the packs. Each new row is a copy of one of the game's rows
(the same species', or a species that lives where the new one would), with the species and form changed and half as
frequent. No mod's data. Never shipped. The start screen makes it, by zaprompts --hisui-forms (prompt_textures.py).

usage: python tools/za/sv_hisui_forms.py --ooz <libooz.so> --romfs <extracted/romfs.bin> <data folder>
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sv_opposite_legendary
import trinity

TABLE = 'world/data/encount/pokedata/pokedata/pokedata_array.bin'
FNV = 0xA90FE3E71466DBC1  # (4.0.0's table, FNV-1a 64; what is made of it: sv_hisui_forms.c)

# (species, form) added <- the game's row it copies: (species, form, which of that species' rows)
ROWS = [
    ((58, 1), (58, 0, 0)), ((59, 1), (59, 0, 0)), ((100, 1), (100, 0, 0)), ((101, 1), (101, 0, 0)),
    ((157, 1), (93, 0, 0)),   # Typhlosion (Fire / Ghost): where Haunter lives
    ((211, 1), (211, 0, 0)), ((215, 1), (215, 0, 0)),
    ((503, 1), (80, 0, 0)),   # Samurott: Slowbro's lakes and rivers
    ((549, 1), (549, 0, 0)), ((550, 2), (550, 0, 0)), ((570, 1), (570, 0, 0)), ((571, 1), (571, 0, 0)),
    ((628, 1), (628, 0, 0)), ((705, 1), (705, 0, 0)), ((706, 1), (705, 0, 0)), ((713, 1), (713, 0, 0)),
    ((899, 0), (234, 0, 0)),  # Wyrdeer: Stantler
    ((900, 0), (123, 0, 1)),  # Kleavor: Scyther, in the forest
    ((901, 0), (217, 0, 0)),  # Ursaluna: Ursaring
    ((902, 0), (550, 0, 0)),  # Basculegion: Basculin
    ((903, 0), (215, 0, 1)),  # Sneasler: Sneasel, in the caves
    ((904, 0), (211, 0, 0)),  # Overqwil: Qwilfish
]

# The row's fields (pkNX EncountPokeData): these are offsets to something else; every other one is the value itself
OFFSETS = {14, 15, 18, 19, 20, 27, 28, 29}
SPECIES, FORM, WEIGHTS = 0, 2, (5, 7, 9, 11, 13)
BAND = range(21, 26)  # (rate, type, species, sex, form)

PERSONAL = 'avalon/data/personal_array.bin'
PERSONAL_FNV = 0x9E1290BF07DAD563  # (4.0.0's species table)

# Evolutions added (the game has none of these: it gets these forms only from Hisui's own games). Holding a Soothe Bell, at
# the level the species evolves anyway (the SV+ mod's idea, with its item's code: 92), the Hisuian one comes out; without
# it, the usual one. Lilligant evolves by a stone: the Shiny Stone, where the usual one takes the Sun Stone.
BELL, SHINY = 92, 7  # (the game's numbers for an evolution's item)
HELD_DAY, HELD_NIGHT, USE_ITEM = 19, 20, 8  # (methods)
EVOLUTIONS = [  # (species, form) <- level, species, form
    ((156, 0), 36, 157, 1), ((502, 0), 36, 503, 1), ((723, 0), 34, 724, 1), ((627, 0), 54, 628, 1),
    ((704, 0), 40, 705, 1), ((712, 0), 37, 713, 1),
    ((234, 0), 25, 899, 0), ((123, 0), 30, 900, 0), ((217, 0), 30, 901, 0),
]
STONES = [((548, 0), SHINY, 549, 1)]
SPECIES_INFO, EVOS = 0, 23  # (the species row's fields; an evolution is 8 u16: level, method, item, 0, 0, 0, species, form)


class Error(Exception):
    pass


def u16(d, p): return struct.unpack_from('<H', d, p)[0]
def u32(d, p): return struct.unpack_from('<I', d, p)[0]


def table(d, p):
    """the table at p: its fields' positions (None: absent) and its size"""
    vt = p - struct.unpack_from('<i', d, p)[0]
    n = (u16(d, vt) - 4) // 2
    return [p + o if (o := u16(d, vt + 4 + 2 * i)) else None for i in range(n)], u16(d, vt + 2)


def parse(d):
    """the root table, its rows' vector field and the rows' positions"""
    fields, _ = table(d, u32(d, 0))
    v = fields[0] + u32(d, fields[0])
    return [e + u32(d, e) for e in (v + 4 + 4 * i for i in range(u32(d, v)))]


def values(d, p):
    """a row as {field: (size, value)}; an offset's value is where it points"""
    fields, size = table(d, p)
    used = sorted((f, i) for i, f in enumerate(fields) if f is not None)
    out = {}
    for k, (at, i) in enumerate(used):
        room = (used[k + 1][0] if k + 1 < len(used) else p + size) - at
        if i in OFFSETS:
            out[i] = (4, at + u32(d, at))
        else:
            n = 1 if room == 1 or i == FORM else min(room, 2)
            out[i] = (n, int.from_bytes(d[at:at + n], 'little'))
    return out


def add_rows(d, rows=ROWS):
    """the table with the rows added: a new root, rows vector and rows, then the original file, byte for byte (an offset in
    a flatbuffer only points forward, so what is new goes first)"""
    old = parse(d)
    of = {}
    for p in old:
        v = values(d, p)
        of.setdefault((v[SPECIES][1], v.get(FORM, (1, 0))[1]), []).append(v)
    new = []
    for (species, form), (bs, bf, k) in rows:
        if (species, form) in of:
            raise Error(f'the table has species {species} form {form} already')
        if len(of.get((bs, bf), [])) <= k:
            raise Error(f'no row {k} of species {bs} form {bf} to copy')
        v = dict(of[bs, bf][k])
        v[SPECIES] = (2, species)
        if form: v[FORM] = (1, form)
        else: v.pop(FORM, None)
        for i in WEIGHTS:
            if i in v: v[i] = (v[i][0], (v[i][1] + 1) // 2)
        for i in BAND: v.pop(i, None)  # (no group of the copied species around it)
        new.append(v)
    count = len(old) + len(new)
    # root offset (4) | its vtable (6, padded to 8) | root table (8) | vector | new rows, each after its vtable
    vec = 20
    head = bytearray(vec + 4 + 4 * count)
    struct.pack_into('<I', head, 0, 12)
    struct.pack_into('<HHH', head, 4, 6, 8, 4)
    struct.pack_into('<iI', head, 12, 12 - 4, vec - 16)
    struct.pack_into('<I', head, vec, count)
    at, offsets = [], []
    for v in new:
        n = max(v) + 1
        place, size = [0] * n, 4
        for i in sorted(v, key=lambda i: (-v[i][0], i)):  # (the widest first: every value aligned to its size)
            size = (size + v[i][0] - 1) // v[i][0] * v[i][0]
            place[i] = size
            size += v[i][0]
        size = (size + 3) & ~3
        while len(head) % 4: head.append(0)
        vt = len(head)
        head += struct.pack(f'<{n + 2}H', 4 + 2 * n, size, *place)
        while len(head) % 4: head.append(0)
        p = len(head)
        head += bytes(size)
        struct.pack_into('<i', head, p, p - vt)
        for i, (w, value) in v.items():
            if i in OFFSETS: offsets.append((p + place[i], value))
            else: head[p + place[i]:p + place[i] + w] = value.to_bytes(w, 'little')
        at.append(p)
    while len(head) % 16: head.append(0)
    base = len(head)  # (where the original starts)
    for i, p in enumerate([base + p for p in old] + at):
        e = vec + 4 + 4 * i
        struct.pack_into('<I', head, e, p - e)
    for e, to in offsets:
        struct.pack_into('<I', head, e, base + to - e)
    return bytes(head) + bytes(d)


def add_evolutions(d, evolutions=EVOLUTIONS, stones=STONES):
    """the species table with the evolutions added, before the game's own (the first that applies wins): each changed
    species' list is written again at the end of the file, and its row points there. Nothing else moves"""
    out = bytearray(d)
    at = {}
    for p in parse(d):
        f, _ = table(d, p)
        at[u16(d, f[SPECIES_INFO]), u16(d, f[SPECIES_INFO] + 2)] = f
    new = {}
    for key, level, species, form in evolutions:
        new.setdefault(key, []).extend((level, method, BELL, 0, 0, 0, species, form) for method in (HELD_DAY, HELD_NIGHT))
    for key, stone, species, form in stones:
        new.setdefault(key, []).append((0, USE_ITEM, stone, 0, 0, 0, species, form))
    for key, add in new.items():
        f = at.get(key)
        if f is None or len(f) <= EVOS or f[EVOS] is None:
            raise Error(f'species {key[0]} form {key[1]} has no evolutions to add to')
        v = f[EVOS] + u32(d, f[EVOS])
        old = [struct.unpack_from('<8H', d, v + 4 + 16 * i) for i in range(u32(d, v))]
        if any(e[1:3] == a[1:3] and e[6:] == a[6:] for e in old for a in add):  # (the game's own lead there other ways)
            raise Error(f'species {key[0]} has this evolution already')
        while len(out) % 4: out.append(0)
        struct.pack_into('<I', out, f[EVOS], len(out) - f[EVOS])
        out += struct.pack('<I', len(add) + len(old))
        for e in add + old: out += struct.pack('<8H', *e)
    return bytes(out)


def make(m, unpack, out):
    """the packs (data.trpfs), (compression, size, raw) -> bytes -> out/romfs/..., out/.made"""
    files = []
    for name, want, change in ((TABLE, FNV, add_rows), (PERSONAL, PERSONAL_FNV, add_evolutions)):
        try: data = sv_opposite_legendary.find(m, unpack, name)
        except sv_opposite_legendary.Error as e: raise Error(str(e))
        if sv_opposite_legendary.fnv(data, 0xCBF29CE484222325) != want: raise Error(f"not version 4.0.0's {name}")
        files.append((os.path.join(out, 'romfs', name), change(data)))
    made = os.path.join(out, '.made')
    if os.path.exists(made): os.remove(made)  # (stopped half-way, it isn't made: the runtime checks the files as well)
    for path, data in files:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path + '.part', 'wb') as f: f.write(data)
        os.replace(path + '.part', path)
    os.makedirs(out, exist_ok=True)
    with open(made, 'w') as f: f.write('1')
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ooz', required=True)
    ap.add_argument('--romfs', required=True)
    ap.add_argument('data')
    args = ap.parse_args()
    out = os.path.join(args.data, 'cache', 'hisui_forms')
    try: path = make(trinity.open_trpfs(args.romfs), trinity.Oodle(args.ooz).unpack, out)
    except Error as e: sys.exit(str(e))
    print('made', path)


if __name__ == '__main__':
    main()

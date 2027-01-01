#!/usr/bin/env python3
"""tools/za/sv_spawn_distance.py on a made-up generation table: only the wild Pokémon row changes, and only from the
game's values. No game files.
    python3 tools/test_sv_spawn_distance.py
"""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'za'))
import sv_spawn_distance as s


def table(rows):
    """a flatbuffer as the game's: a root table with a vector of {u8 type, 4 floats, u32 count}"""
    d = bytearray(struct.pack('<I', 12))
    d += struct.pack('<HHH', 6, 8, 4) + b'\0\0'           # the root's vtable, at 4
    d += struct.pack('<iI', 12 - 4, 4)                     # the root, at 12: the vector follows its field
    d += struct.pack('<I', len(rows))                      # at 20
    slots = len(d)
    d += b'\0' * 4 * len(rows)
    for i, (kind, values) in enumerate(rows):
        vt = len(d)
        d += struct.pack('<8H', 16, 28, 4, 8, 12, 16, 20, 24)
        row = len(d)
        d += struct.pack('<iB3x4fI', row - vt, kind, *values)
        struct.pack_into('<I', d, slots + 4 * i, row - (slots + 4 * i))
    return bytes(d)


other = (2, (25.0, 50.0, 45.0, 45.0, 12))
game = table([other, (s.WILD, s.GAME)])
for level, want in s.LEVELS.items():
    assert s.change(game, level) == table([other, (s.WILD, want)]), level
    assert want[1] == level

for bad in (table([other]), table([(s.WILD, s.LEVELS[60])])):  # (no wild row; a mod's values)
    try: s.change(bad, 80)
    except s.Error: pass
    else: raise AssertionError('changed a table that is not the game\'s')
print('sv_spawn_distance: ok')

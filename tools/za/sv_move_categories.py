# Which Scarlet / Violet moves are status, physical or special: PKHeX.Core has each move's type and PP but not this, so
# tools/zaimport/MoveCategories.cs keeps it as a string of digits, one per move number (0 status, 1 physical, 2 special,
# - no such move), made by this from the game's own move table. Only for a new game version:
#   python3 tools/za/sv_move_categories.py <romfs.bin> <build/ooz/libooz.so>
# The table (avalon/data/waza_array.bin, a flatbuffer): a list of moves with 0 number, 1 usable, 2 type, 3 kind of
# effect, 4 category, 5 power, 6 accuracy, 7 PP...
import struct, sys

import trinity
from sv_zukan_units import fnv1a64

PATH = 'avalon/data/waza_array.bin'


def find(path, oodle):
    m = trinity.open_trpfs(path)
    fb, want = trinity.FB(m), fnv1a64(PATH)
    root = fb.u64(8)
    n, op = fb.vec(fb.table(root + fb.u32(root))[1])
    for i in range(n):
        off = fb.u64(op + 8 * i)
        t = fb.table(off + fb.u32(off))
        nh, hp = fb.vec(t[0])
        for j in range(nh):
            if fb.u64(hp + 8 * j) != want: continue
            e = fb.vec(t[1])[1] + 4 * j
            ft = fb.table(e + fb.u32(e))
            comp = m[ft[1]] if len(ft) > 1 and ft[1] else 0xFF
            size = fb.u64(ft[3]) if len(ft) > 3 and ft[3] else 0
            dn, dp = fb.vec(ft[4])
            return oodle.unpack(comp, size, m[dp:dp + dn])
    raise SystemExit(f'error: no {PATH} in the game files')


def moves(d):
    """-> {number: (usable, type, category, power, PP)}"""
    fb, out = trinity.FB(d), {}
    n, p = fb.vec(fb.table(fb.u32(0))[0])
    for i in range(n):
        t = fb.table(p + 4 * i + fb.u32(p + 4 * i))
        t += [None] * (8 - len(t))
        byte = lambda k: d[t[k]] if t[k] else 0
        out[struct.unpack_from('<H', d, t[0])[0] if t[0] else 0] = (bool(byte(1)), byte(2), byte(4), byte(5), byte(7))
    return out


if __name__ == '__main__':
    ms = moves(find(sys.argv[1], trinity.Oodle(sys.argv[2])))
    if '--all' in sys.argv:
        for k, v in sorted(ms.items()): print(k, *v)
    else: print(''.join(str(ms[k][2]) if k in ms else '-' for k in range(max(ms) + 1)))

# Scarlet / Violet's Pokédex heights and weights in the other unit system (settings "units", runtime/services/fs.c).
# The game doesn't convert anything: each text language has its own ready-made strings, one per Pokédex entry, in
# message/dat/<language>/common/zkn_height.dat and zkn_weight.dat (English: 2'4" / 15.2 lbs., every other language:
# metres / kilograms, as 0,7 m / 6,9 kg or 0.7m / 6.9kg). Neither the console region (set GetRegionCode: the game never
# asks) nor en-GB changes them - tested in game, 2026-12-17. So the option swaps the files: from the player's own
# data.trpfs, zaprompts --zukan-units writes
#   <out>/metric/romfs/message/dat/English/common/zkn_{height,weight}.dat     English with Korean's numbers (0.7 m)
#   <out>/imperial/romfs/message/dat/<other>/common/zkn_{height,weight}.dat   English's strings for the other languages
# and the runtime layers one of the two as a mod would (never shipped: made from the player's files).
# The message files: u16 languages (1), u16 lines, u32 section size, u32 0, u32 section offset (0x10); the section:
# u32 size, per line (i32 offset from the section, u16 length in UTF-16 units with the 0 ending, u16 flags), then the
# text, each line XORed with a key that starts at 0x7C89 (+0x2983 a line) and rotates left by 3 a character.
import struct

LANGS = ('JPN', 'JPN_KANJI', 'English', 'French', 'Italian', 'German', 'Spanish', 'Korean', 'Simp_Chinese',
         'Trad_Chinese')
KINDS = ('zkn_height', 'zkn_weight')
METRIC_SOURCE = 'Korean'  # ASCII digits, '.' decimals, no space: 0.7m, 6.9kg, 24.0m~ (open-ended), ???.?m (unseen)


def path(lang, kind): return f'message/dat/{lang}/common/{kind}.dat'


def fnv1a64(s):  # data.trpfd's file names (runtime/services/fs.c trpfd_unlist: the same hash)
    h = 0xCBF29CE484222645
    for b in s.encode(): h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def decode(d):
    """-> [(UTF-16 units with the 0 ending, flags)]"""
    nlang, nlines = struct.unpack_from('<HH', d, 0)
    base, = struct.unpack_from('<I', d, 0x0C)
    if nlang != 1 or base != 0x10: raise ValueError(f'unexpected message file (languages {nlang}, section {base:#x})')
    lines, key = [], 0x7C89
    for i in range(nlines):
        off, n, flags = struct.unpack_from('<iHH', d, base + 4 + 8 * i)
        k, cs = key, []
        for j in range(n):
            cs.append(struct.unpack_from('<H', d, base + off + 2 * j)[0] ^ k)
            k = ((k << 3) | (k >> 13)) & 0xFFFF
        lines.append((cs, flags))
        key = (key + 0x2983) & 0xFFFF
    return lines


def encode(lines):
    """decode's inverse (byte for byte on the game's own files: tools/test_sv_zukan_units.py)"""
    table, data, ents, key = 4 + 8 * len(lines), bytearray(), [], 0x7C89
    for cs, flags in lines:
        ents.append(struct.pack('<iHH', table + len(data), len(cs), flags))
        k = key
        for c in cs:
            data += struct.pack('<H', c ^ k)
            k = ((k << 3) | (k >> 13)) & 0xFFFF
        if len(data) % 4: data += b'\0\0'
        key = (key + 0x2983) & 0xFFFF
    sec = b''.join(ents) + data
    return struct.pack('<HHIIII', 1, len(lines), 4 + len(sec), 0, 0x10, 4 + len(sec)) + sec


def text(cs): return ''.join(chr(c) for c in cs if c)


def metric_english(source, english):
    """English's lines with the metric source's numbers, in English's style: '0.7 m', '6.9 kg', '24.0 m+' (English
    marks the open-ended sizes with '+' where the source has '~'), '???.? m'. Raises on any line it doesn't know."""
    if len(source) != len(english): raise ValueError(f'{len(source)} metric lines, {len(english)} English')
    out = []
    for (cs, _), (ecs, flags) in zip(source, english):
        s, e = text(cs), text(ecs)
        if not s and not e:
            out.append((ecs, flags))
            continue
        num, unit, tail = _split(s)
        t = f'{num} {unit}' + ('+' if tail else '')
        out.append(([ord(c) for c in t] + [0], flags))
    return out


def _split(s):
    for unit in ('kg', 'm'):
        for tail in ('~', ''):
            if s.endswith(unit + tail):
                num = s[:len(s) - len(unit + tail)]
                if num == '???.?' or (num.count('.') == 1 and num.replace('.', '').isdigit()):
                    return num, unit, tail
    raise ValueError(f'unexpected metric entry {s!r}')


def from_onepack(m, fb, unpack):
    """the 20 message files out of data.trpfs (m: its bytes, fb: a FlatBuffers reader with u32/u64/table/vec, unpack:
    (comp, size, raw) -> bytes; as tools/za/sv_raid_tables.py) -> {(language, kind): bytes}"""
    want = {fnv1a64(path(l, k)): (l, k) for l in LANGS for k in KINDS}
    found = {}
    root = fb.u64(8)
    n, op = fb.vec(fb.table(root + fb.u32(root))[1])
    for i in range(n):
        off = fb.u64(op + 8 * i)
        t = fb.table(off + fb.u32(off))
        nh, hp = fb.vec(t[0])
        nf, fp = fb.vec(t[1])
        for j in range(min(nh, nf)):
            lk = want.get(fb.u64(hp + 8 * j))
            if lk is None or lk in found: continue
            e = fp + 4 * j
            ft = fb.table(e + fb.u32(e))
            comp = m[ft[1]] if len(ft) > 1 and ft[1] else 0xFF
            size = fb.u64(ft[3]) if len(ft) > 3 and ft[3] else 0
            dn, dp = fb.vec(ft[4])
            found[lk] = bytes(unpack(comp, size, m[dp:dp + dn]))
        if len(found) == len(want): break
    missing = sorted(set(want.values()) - set(found))
    if missing: raise ValueError(f'not in the game files: {missing}')
    return found


def make(files):
    """{(language, kind): bytes} -> {relative output path: bytes} (metric/romfs/..., imperial/romfs/...)"""
    out = {}
    for k in KINDS:
        english = files['English', k]
        out[f'metric/romfs/{path("English", k)}'] = encode(metric_english(decode(files[METRIC_SOURCE, k]), decode(english)))
        for l in LANGS:
            if l != 'English': out[f'imperial/romfs/{path(l, k)}'] = english
    return out

#!/usr/bin/env python3
"""tools/za/sv_hisui_forms.py on a made-up encounter table: the rows added, the game's own untouched. No game files.
    python3 tools/test_sv_hisui_forms.py
"""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'za'))
import sv_hisui_forms as h


def game_table(species):
    """a table as the game's, one row per (species, form): species, form, levels, lot, one biome, a name, a group"""
    n = len(species)
    d = bytearray(struct.pack('<IHHHxxiI', 12, 6, 8, 4, 8, 4) + struct.pack('<I', n) + bytes(4 * n))
    for k, (s, f) in enumerate(species):
        fields = {0: struct.pack('<H', s), 3: b'\x0a', 4: b'\x1e', 5: struct.pack('<H', 60), 6: struct.pack('<H', 2),
                  7: struct.pack('<H', 25), 14: None, 23: struct.pack('<H', s)}
        if f: fields[2] = bytes([f])
        while len(d) % 4: d.append(0)
        place, body = [0] * 24, bytearray(4)
        for i, v in sorted(fields.items()):
            place[i] = len(body)
            body += v if v else bytes(4)
        while len(body) % 4: body.append(0)
        vt = len(d)
        d += struct.pack('<26H', 52, len(body), *place)
        p = len(d)
        d += body
        struct.pack_into('<i', d, p, p - vt)
        struct.pack_into('<I', d, p + place[14], len(d) - (p + place[14]))
        d += struct.pack('<I', 4) + b'area\0\0\0\0'
        struct.pack_into('<I', d, 24 + 4 * k, p - (24 + 4 * k))
    return bytes(d)


def read(d, p):
    v = h.values(d, p)
    return {i: (d[at:at + 8] if i in h.OFFSETS else at) for i, (_, at) in v.items()}


def species_table(keys):
    """one row per (species, form): the species struct and one evolution (level up at 30 into itself)"""
    n = len(keys)
    d = bytearray(struct.pack('<IHHHxxiI', 12, 6, 8, 4, 8, 4) + struct.pack('<I', n) + bytes(4 * n))
    for k, (s, f) in enumerate(keys):
        while len(d) % 4: d.append(0)
        place = [4] + [0] * 22 + [8]
        vt = len(d)
        d += struct.pack('<26H', 52, 12, *place)
        p = len(d)
        d += struct.pack('<iHHI', p - vt, s, f, 4) + struct.pack('<I8H', 1, 30, 4, 0, 0, 0, 0, s, 0)
        struct.pack_into('<I', d, 24 + 4 * k, p - (24 + 4 * k))
    return bytes(d)


def evolutions_of(d):
    out = {}
    for p in h.parse(d):
        f, _ = h.table(d, p)
        v = f[h.EVOS] + h.u32(d, f[h.EVOS])
        out[h.u16(d, f[0]), h.u16(d, f[0] + 2)] = [struct.unpack_from('<8H', d, v + 4 + 16 * i) for i in range(h.u32(d, v))]
    return out


def evolutions():
    keys = [e[0] for e in h.EVOLUTIONS + h.STONES]
    table = species_table(keys + [(1, 0)])
    out = h.add_evolutions(table)
    before, after = evolutions_of(table), evolutions_of(out)
    assert after[1, 0] == before[1, 0]
    for key, level, s, f in h.EVOLUTIONS:  # (held, by day and by night, first: then the game's own)
        assert after[key] == [(level, 19, 92, 0, 0, 0, s, f), (level, 20, 92, 0, 0, 0, s, f)] + before[key]
    for key, stone, s, f in h.STONES:
        assert after[key] == [(0, 8, stone, 0, 0, 0, s, f)] + before[key]
    for bad in (out, species_table(keys[1:])):
        try: h.add_evolutions(bad)
        except h.Error: continue
        raise AssertionError('accepted')


def main():
    templates = [t for _, t in h.ROWS]
    have = sorted({(s, f) for s, f, _ in templates})
    for s, f, k in templates:
        have += [(s, f)] * (k + 1 - have.count((s, f)))
    table = game_table(have)
    out = h.add_rows(table)
    old, new = h.parse(table), h.parse(out)
    assert len(new) == len(old) + len(h.ROWS) and out.endswith(table)
    assert [read(table, p) for p in old] == [read(out, p) for p in new[:len(old)]]
    for p, ((s, f), _) in zip(new[len(old):], h.ROWS):
        r = read(out, p)
        assert (r[0], r.get(2, 0), r[3], r[4], r[5], r[6], r[7]) == (s, f, 10, 30, 30, 2, 13), r
        assert r[14][4:8] == b'area' and not any(i in r for i in h.BAND)
    for bad in (out, game_table(have[1:])):  # (added already; a row to copy is missing)
        try: h.add_rows(bad)
        except h.Error: continue
        raise AssertionError('accepted')
    evolutions()
    print('sv_hisui_forms: ok')


if __name__ == '__main__':
    main()

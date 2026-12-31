# tools/zaimport/ClothingTable.cs, the clothing cheat's table, from the player's own game files: for each dress-up item
# its id, its model (the colours of one model share it: "one colour of each"), the colours its name has (the game's own
# colour labels, read in English) and the hash a save wears it by (FNV-1a of modelLabel with the game's basis; so the
# piece being worn is never taken away). Run again for a new game version.
# usage: python -B tools/za/sv_clothing_table.py <libooz.so> <romfs.bin | extracted/romfs> tools/zaimport/ClothingTable.cs
import re, struct, sys
import trinity

SCHEMA, DATA = 0x59b565a2f199608d, 0xce1bb4368482849b  # DressupItemData(Array): its .bfbs and its table
# In the launcher's order (runtime/ui/launcher/domain/clothing_model.h); one more bit: patterns, themes and the rest.
COLOURS = ['White', 'Black', 'Red', 'Yellow', 'Green', 'Blue', 'Orange', 'Navy', 'Purple', 'Pink', 'Gray', 'Beige',
           'Olive', 'Brown']
OTHER = 1 << len(COLOURS)


def u(f, d, p): return struct.unpack_from('<' + f, d, p)[0]
def ref(d, p): return p + u('I', d, p)


def slot(d, t, i):
    vt = t - u('i', d, t)
    o = u('H', d, vt + 4 + 2 * i) if 4 + 2 * i < u('H', d, vt) else 0
    return t + o if o else None


def string(d, p):
    q = ref(d, p)
    return d[q + 4:q + 4 + u('I', d, q)].decode('utf8')


def vector(d, p):
    q = ref(d, p)
    return [q + 4 + 4 * i for i in range(u('I', d, q))]


def field_ids(schema):
    """name -> slot of DressupItemData's fields, by the schema the game ships beside the table"""
    for e in vector(schema, slot(schema, ref(schema, 0), 0)):
        obj = ref(schema, e)
        if string(schema, slot(schema, obj, 0)).endswith('DressupItemData'):
            fields = [ref(schema, f) for f in vector(schema, slot(schema, obj, 1))]
            return {string(schema, slot(schema, f, 0)): u('H', schema, q) if (q := slot(schema, f, 2)) else 0 for f in fields}
    raise SystemExit('error: no DressupItemData in the schema')


def labels(d):
    """a message file's labels (.tbl, "AHTB"), in the order of its texts"""
    out, o = [], 8
    for _ in range(u('I', d, 4)):
        n = u('H', d, o + 8)
        out.append(d[o + 10:o + 10 + n - 1].decode('latin1'))
        o += 10 + n
    return out


def texts(d):
    """a message file's texts (.dat): UTF-16 under a rolling XOR"""
    base, out, key = u('I', d, 0xC), [], 0x7C89
    for i in range(u('H', d, 2)):
        off, n = struct.unpack_from('<IH', d, base + 4 + 8 * i)
        k, s = key, []
        for j in range(n):
            s.append(chr(u('H', d, base + off + 2 * j) ^ k))
            k = ((k << 3) | (k >> 13)) & 0xffff
        key = (key + 0x2983) & 0xffff
        out.append(''.join(s).rstrip('\0'))
    return out


def colour_bits(name):
    """"Black / Yellow" is both; "Checkered Gray" is gray; "Black / Gold" black and other; no name, other"""
    bits = 0
    for part in name.split('/'):
        found = [c for c in COLOURS if re.search(r'\b%s\b' % c, part)]
        for c in found:
            bits |= 1 << COLOURS.index(c)
        if part.strip() and not found:
            bits |= OTHER
    return bits or OTHER


def worn_hash(label):
    h = 0xcbf29ce484222645
    for c in label.encode():
        h = ((h ^ c) * 0x100000001b3) & (2 ** 64 - 1)
    return h


def main():
    ooz, romfs, out = sys.argv[1:]
    oodle = trinity.Oodle(ooz)
    want, table, dats, names = {SCHEMA: None, DATA: None}, None, [], None
    for _, h, d in trinity.pack_files(romfs, oodle, max_size=4 << 20):
        if h in want:
            want[h] = d
        elif d[:4] == b'AHTB' and table is None and b'dressup_item_color_00' in d:
            table = labels(d)
        elif d[:2] == b'\x01\x00' and names is None and len(d) < 1 << 20:
            dats.append(d)
        if table and names is None:
            at = table.index('dressup_item_color_00')
            for dat in dats:  # (the English one, among every file that could be a text file)
                try:
                    if abs(u('H', dat, 2) - len(table)) <= 1 and (t := texts(dat))[at:at + 2] == ['White', 'Black']:
                        names = dict(zip(table, t))
                        break
                except (struct.error, IndexError, ValueError):
                    pass
            dats = []
        if names and all(want.values()): break
    schema, d = want[SCHEMA], want[DATA]
    if not (schema and d and names): raise SystemExit('error: the dress-up table was not found (another game version?)')
    f = field_ids(schema)
    rows = []
    for e in vector(d, slot(d, ref(d, 0), 0)):
        t = ref(d, e)
        cat = u('b', d, p) if (p := slot(d, t, f['dressup'])) else 0
        rows.append((u('i', d, slot(d, t, f['dressup_itemid'])), cat, string(d, slot(d, t, f['name'])),
                     string(d, slot(d, t, f['modelLabel'])),
                     colour_bits(names.get(string(d, p), '') if (p := slot(d, t, f['subname'])) else '')))
    models = {}
    lines = []
    for item, cat, name, label, colours in sorted(rows):
        model = models.setdefault((cat, name), len(models))
        lines.append('        new(%d, %d, 0x%04X, 0x%016XUL),' % (item, model, colours, worn_hash(label)))
    with open(out, 'w', newline='\n') as fp:
        fp.write('// Made by tools/za/sv_clothing_table.py from Scarlet / Violet 4.0.0: do not edit.\n'
                 'public static class ClothingTable\n{\n'
                 '    public readonly record struct Item(ushort Id, ushort Model, ushort Colours, ulong Worn);\n\n'
                 '    public static readonly Item[] Items =\n    {\n' + '\n'.join(lines) + '\n    };\n}\n')
    print('%d items, %d models' % (len(lines), len(models)))


if __name__ == '__main__':
    main()

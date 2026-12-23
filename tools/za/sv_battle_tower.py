"""Pokémon Scarlet / Violet: Battle Tower teams for the academy's tournament, made from the player's own files.

The tournament (script scene sub_012) draws its opponents from a weighted list of trainer ids; the trainers themselves
are rows of world/data/trainer/trdata/trdata_array.bin (FlatBuffers; the schema is the .bfbs next to it in the game's
packs). Made here (runtime/services/fs.c layers DIR/romfs while the option is on): that table with the same values, only
stored so that a Pokémon can be replaced in place, and tower.bin: the sets of a text file in Pokémon Showdown's format,
in four tiers. runtime/hle/sv_battle_tower.c draws the opponents' teams from them while a tournament runs. Species,
form, ability, item, move and nature names are the game's own English ones, checked against its tables before a byte is
written. The start screen runs it as zaprompts --battle-tower (tools/za/prompt_textures.py).

usage: python tools/za/sv_battle_tower.py --ooz <libooz.so> [--romfs extracted/romfs.bin] [--teams tools/tower/pool.txt]
           [--out cache/battle_tower/violet]
"""
import argparse, ctypes, mmap, os, re, shutil, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TRDATA = 'world/data/trainer/trdata/trdata_array.bin'
MSG = 'message/dat/English/common/%s.dat'
FILES = {'trdata': TRDATA, 'personal': 'avalon/data/personal_array.bin', 'waza': 'avalon/data/waza_array.bin',
         'species': MSG % 'monsname', 'moves': MSG % 'wazaname', 'items': MSG % 'itemname',
         'abilities': MSG % 'tokusei'}
# What a trainer says in battle names a Pokémon of the team the game gave them ("It's your time to shine, Toxapex!"):
# the lines below, in both files and every text language. While a tournament runs the runtime writes them with the drawn
# team's (the last one, the one that Terastallizes: when these are said). A value is the Pokémon the line names, or
# another line of the same character's to say in its place: where theirs names a move or a type as well.
LANGS = ('JPN', 'JPN_KANJI', 'English', 'French', 'Italian', 'German', 'Spanish', 'Korean', 'Simp_Chinese', 'Trad_Chinese')
TALK = {'script/btl_talk': {'msg_btl_talk_' + k: v if v[0].isupper() else 'msg_btl_talk_' + v for k, v in {
    'pepper_03_02': 'Mabosstiff', 'taimu_01_02': 'Garganacl', 'mimoza_01_02': 'Toxapex', 'sawaro_01_02': 'Hatterene',
    'chairperson_02_03': 'Glimmora', 'chairperson_03_02': 'Glimmora', 'club_pepper_01_02': 'Mabosstiff',
    'club_mimoza_01_02': 'Toxapex', 'club_sawaro_01_02': 'Hatterene', 'club_chairperson_01_02': 'Kingambit',
    'pepper_02_03': 'pepper_03_02', 'pepper_02_04': 'pepper_03_03', 'club_pepper_01_03': 'pepper_03_03',
    'botan_01_04': 'botan_01_01', 'botan_02_03': 'botan_01_01', 'club_botan_01_01': 'botan_02_01',
    'club_botan_01_03': 'botan_01_01', 'club_taimu_01_02': 'taimu_01_02', 'club_taimu_01_03': 'taimu_01_03',
    'club_rehoru_01_03': 'rehoru_01_03', 'club_mimoza_01_03': 'mimoza_01_03', 'club_sawaro_01_03': 'sawaro_01_03',
    'club_zinia_01_03': 'zinia_02_03', 'club_seizi_01_03': 'seizi_01_03', 'club_clavel_01_kusa_03': 'clavel_02_kusa_03',
    'club_clavel_01_hono_03': 'clavel_02_hono_03', 'club_clavel_01_mizu_03': 'clavel_02_mizu_03',
    'club_e4_dragon_01_03': 'e4_dragon_01_04'}.items()},
    'common/trmsg': {'TRID_PEPPER_03_TRMSG_FIGHT_LOSE': 'Mabosstiff', 'TRID_PEPPER_SCHOOLWARS_TRMSG_FIGHT_LOSE': 'Mabosstiff'}}
FILES |= {f'{l}/{k}': f'message/dat/{l}/{k}.dat' for l in LANGS for k in (*TALK, 'common/monsname')
          if (l, k) != ('English', 'common/monsname')}  # (that one is 'species')
FILES |= {f'{k}.tbl': f'message/dat/English/{k}.tbl' for k in TALK}  # (the lines' labels: the same in every language)

# Whom the tournament can field (sub_012): its own list, Clavell's and Nemona's rows by the player's starter, and the
# stronger rows it puts in their place as the story of the two DLCs goes on. The last kind are the Blueberry club's
# battles too - why the runtime changes these rows only while a tournament runs, and puts them back.
ROSTER = """pepper_03 botan_02 kihada_02 taimu_01 rehoru_01 mimoza_01 sawaro_01 zinia_02 seizi_01 e4_dragon_02 chairperson_03
clavel_02_hono clavel_02_kusa clavel_02_mizu rival_08_hono rival_08_kusa rival_08_mizu rival_schoolwars_hono
rival_schoolwars_kusa rival_schoolwars_mizu pepper_schoolwars botan_schoolwars su2_bukatu_claver_honoo
su2_bukatu_claver_kusa su2_bukatu_claver_mizu su2_bukatu_nemo_honoo su2_bukatu_nemo_kusa su2_bukatu_nemo_mizu
su2_bukatu_kihada su2_bukatu_time su2_bukatu_rehool su2_bukatu_mimoza su2_bukatu_sawaro su2_bukatu_zinia
su2_bukatu_seizi su2_bukatu_doragon su2_bukatu_omodaka su2_bukatu_pepa su2_bukatu_botan""".split()

# ---- the table: (name, kind) in field order; a kind is a struct format, 'str', or a nested table's fields
PARAMS = [(n, '<i') for n in ('hp', 'atk', 'def', 'spa', 'spd', 'spe')]
WAZA = [('id', '<H'), ('pointUp', '<b')]
POKE = [('devId', '<H'), ('form', '<h'), ('sex', '<i'), ('item', '<i'), ('level', '<i'), ('ball', '<i'),
        ('wazaType', '<i'), ('waza1', WAZA), ('waza2', WAZA), ('waza3', WAZA), ('waza4', WAZA), ('gem', '<i'),
        ('nature', '<i'), ('ability', '<i'), ('talentType', '<i'), ('iv', PARAMS), ('talentVnum', '<b'),
        ('ev', PARAMS), ('rare', '<i'), ('scaleType', '<i'), ('scale', '<h')]
TRAINER = ([('trid', 'str'), ('nameLabel', 'str'), ('type', 'str'), ('isStrong', '<B'), ('battleType', '<i'),
            ('dataType', '<i'), ('money', '<b'), ('changeGem', '<B')] + [(f'poke{i}', POKE) for i in range(1, 7)] +
           [(n, '<B') for n in ('aiBasic', 'aiHigh', 'aiExpert', 'aiDouble', 'aiRaid', 'aiWeak', 'aiItem', 'aiChange')] +
           [(n, 'str') for n in ('popNormal1', 'popNormal2', 'popPinch1', 'popPinch2')])
NATURES = ['', 'Hardy', 'Lonely', 'Brave', 'Adamant', 'Naughty', 'Bold', 'Docile', 'Relaxed', 'Impish', 'Lax', 'Timid',
           'Hasty', 'Serious', 'Jolly', 'Naive', 'Modest', 'Mild', 'Quiet', 'Bashful', 'Rash', 'Calm', 'Gentle',
           'Sassy', 'Careful', 'Quirky']
TERA = {'Normal': 2, 'Fighting': 3, 'Flying': 4, 'Poison': 5, 'Ground': 6, 'Rock': 7, 'Bug': 8, 'Ghost': 9, 'Steel': 10,
        'Fire': 11, 'Water': 12, 'Grass': 13, 'Electric': 14, 'Psychic': 15, 'Ice': 16, 'Dragon': 17, 'Dark': 18,
        'Fairy': 19, 'Stellar': 101}
TIERS = ['UU', 'OU', 'Ubers', 'AG']
LEVEL = 100
VERSION = 6  # of what is written, the pool too: DIR/.made (runtime/hle/sv_battle_tower.h has the same: made again when it differs)
STATS = {'hp': 'hp', 'atk': 'atk', 'def': 'def', 'spa': 'spa', 'spd': 'spd', 'spe': 'spe'}


class Error(Exception): pass


# ---- FlatBuffers. A field that isn't stored is left out of the dict, so decode(encode(x)) == x shows nothing was lost.
def _u32(d, p): return struct.unpack_from('<I', d, p)[0]


def fb_table(d, p):
    vt = p - struct.unpack_from('<i', d, p)[0]
    n = (struct.unpack_from('<H', d, vt)[0] - 4) // 2
    return [(p + o) if (o := struct.unpack_from('<H', d, vt + 4 + 2 * i)[0]) else None for i in range(n)]


def fb_rows(d):
    """the positions of the rows of a file whose root table has one vector of tables"""
    root = fb_table(d, _u32(d, 0))[0]
    v = root + _u32(d, root)
    return [v + 4 + 4 * i + _u32(d, v + 4 + 4 * i) for i in range(_u32(d, v))]


def read_table(d, p, fields):
    slots = fb_table(d, p)
    if len(slots) > len(fields): raise Error(f'{len(slots)} fields, {len(fields)} known: another game version?')
    out = {}
    for (name, kind), at in zip(fields, slots):
        if at is None: continue
        if isinstance(kind, list): out[name] = read_table(d, at + _u32(d, at), kind)
        elif kind == 'str':
            s = at + _u32(d, at)
            out[name] = bytes(d[s + 4:s + 4 + _u32(d, s)]).decode()
        else: out[name], = struct.unpack_from(kind, d, at)
    return out


def decode(d): return [read_table(d, p, TRAINER) for p in fb_rows(d)]


def _align(b, n): b += bytes(-len(b) % n)


def _put_table(b, row, fields):
    """appends the table (its vtable first, what it refers to after it) -> its position"""
    used = [i for i, (n, _) in enumerate(fields) if n in row]
    nslots = used[-1] + 1 if used else 0
    size = lambda k: struct.calcsize(k) if isinstance(k, str) and k != 'str' else 4
    at, o = {}, 4
    for i in sorted(used, key=lambda i: -size(fields[i][1])):  # largest first: each is aligned
        at[i], o = o, o + size(fields[i][1])
    _align(b, 2)
    vt = len(b)
    b += struct.pack('<HH', 4 + 2 * nslots, o) + b''.join(struct.pack('<H', at.get(i, 0)) for i in range(nslots))
    _align(b, 4)
    t = len(b)
    b += struct.pack('<i', t - vt) + bytes(o - 4)
    for i in used:
        name, kind = fields[i]
        p = t + at[i]
        if isinstance(kind, list):
            if kind is POKE: _align(b, 8)
            ref = _put_table(b, row[name], kind)
        elif kind == 'str':
            _align(b, 4)
            s, ref = row[name].encode(), len(b)
            b += struct.pack('<I', len(s)) + s + b'\0'
        else:
            struct.pack_into(kind, b, p, row[name])
            continue
        struct.pack_into('<I', b, p, ref - p)
    return t


def encode(rows):
    b = bytearray(4)
    b += struct.pack('<HHHH', 6, 8, 4, 0)  # the root's vtable (and padding), then the root: one vector
    struct.pack_into('<I', b, 0, len(b))
    b += struct.pack('<iI', 8, 4) + struct.pack('<I', len(rows)) + bytes(4 * len(rows))
    v = len(b) - 4 * len(rows)
    for i, r in enumerate(rows):
        t = _put_table(b, r, TRAINER)
        struct.pack_into('<I', b, v + 4 * i, t - (v + 4 * i))
    _align(b, 4)
    return bytes(b)


# ---- the game's names and Pokémon
def key(s): return re.sub(r'[^a-z0-9]', '', s.lower().replace('é', 'e').replace('’', "'").replace('♀', 'f').replace('♂', 'm'))


class Game:
    def __init__(s, files):
        sys.path.insert(0, HERE)
        import sv_zukan_units as msg
        s.names, s.ids = {}, {}
        for kind in ('species', 'moves', 'items', 'abilities'):
            s.names[kind] = [msg.text(cs) for cs, _ in msg.decode(files[kind])]
            s.ids[kind] = {}
            for i, n in enumerate(s.names[kind]):
                if i and key(n): s.ids[kind].setdefault(key(n), i)
        d = files['personal']
        s.pokemon = {}  # (species, form) -> (in the game, its abilities: first, second, hidden)
        for p in fb_rows(d):
            t = fb_table(d, p)
            num = lambda i, f: struct.unpack_from(f, d, t[i])[0] if i < len(t) and t[i] else 0
            sp, form = struct.unpack_from('<HH', d, t[0])
            s.pokemon[sp, form] = bool(num(1, '<B')), [num(i, '<H') for i in (7, 8, 9)]
        d = files['waza']
        s.usable = set()
        for p in fb_rows(d):
            t = fb_table(d, p)
            if len(t) > 1 and t[0] and t[1] and d[t[1]]: s.usable.add(struct.unpack_from('<H', d, t[0])[0])

    def find(s, kind, name):
        i = s.ids[kind].get(key(name))
        if i is None: raise Error(f'{name!r} is not one of the game\'s {kind}')
        return i


# ---- Pokémon Showdown's text
def _spread(text, top):
    out = {}
    for part in text.split('/'):
        m = re.fullmatch(r'\s*(\d+)\s+(\w+)\s*', part)
        if not m or m[2].lower() not in STATS: raise Error(f'cannot read {part.strip()!r}')
        if int(m[1]) > top: raise Error(f'{part.strip()!r} is over {top}')
        out[m[2].lower()] = int(m[1])
    return out


def parse_set(game, lines, level):
    """one Pokémon's lines -> a PokeDataBattle row"""
    m = re.fullmatch(r'(.+?)(?:\s+\((M|F)\))?(?:\s+@\s+(.+?))?\s*', lines[0])
    name = m[1]
    nick = re.fullmatch(r'.+\((.+)\)', name)  # "Nickname (Species)": a trainer's Pokémon has no nickname here
    species = game.find('species', nick[1] if nick else name)
    p = {'devId': species, 'level': level, 'wazaType': 1, 'talentType': 2, 'rare': 1, 'nature': 1}
    if m[2]: p['sex'] = 1 if m[2] == 'M' else 2
    if m[3]: p['item'] = game.find('items', m[3])
    form, ability, moves = 0, None, []
    iv, ev = dict.fromkeys(STATS, 31), {}
    for ln in lines[1:]:
        k, _, val = ln.partition(':')
        k, val = k.strip().lower(), val.strip()
        if ln.startswith('-'): moves.append(game.find('moves', ln[1:].strip()))
        elif ln.endswith(' Nature'):
            n = ln[:-7].strip().capitalize()
            if n not in NATURES[1:]: raise Error(f'unknown nature {n!r}')
            p['nature'] = NATURES.index(n)
        elif k == 'ability': ability = game.find('abilities', val)
        elif k == 'form' and val.isdigit(): form = int(val)
        elif k == 'level' and val.isdigit(): p['level'] = int(val)
        elif k == 'shiny': p['rare'] = 2 if val.lower() == 'yes' else 1
        elif k == 'tera type':
            if val.capitalize() not in TERA: raise Error(f'unknown Tera Type {val!r}')
            p['gem'] = TERA[val.capitalize()]
        elif k == 'evs': ev = _spread(val, 252)
        elif k == 'ivs': iv.update(_spread(val, 31))
        elif k in ('happiness', 'gigantamax', 'hidden power', 'dynamax level'): pass
        else: raise Error(f'cannot read the line {ln!r}')
    here, abilities = game.pokemon.get((species, form), (False, []))
    if not here: raise Error(f'form {form} is not in the game')
    if ability is not None:
        # (by name: Calyrex's two As One are different abilities)
        ability = next((a for a in abilities if key(game.names['abilities'][a]) == key(game.names['abilities'][ability])), ability)
        if ability not in abilities:
            raise Error('its abilities are ' + ', '.join(dict.fromkeys(game.names['abilities'][a] for a in abilities)))
        p['ability'] = 2 + abilities.index(ability)
    if not 1 <= p['level'] <= 100: raise Error(f'level {p["level"]}')
    if not 1 <= len(moves) <= 4 or len(set(moves)) != len(moves): raise Error('needs 1 to 4 different moves')
    for w in moves:
        if w not in game.usable: raise Error(f'{game.names["moves"][w]} cannot be used in this game')
    if sum(ev.values()) > 510: raise Error(f'{sum(ev.values())} EVs: at most 510')
    if form: p['form'] = form
    for i in range(4): p[f'waza{i + 1}'] = {'id': moves[i]} if i < len(moves) else {}
    p['iv'] = {k: v for k, v in iv.items() if v}
    p['ev'] = {k: v for k, v in ev.items() if v}
    return p


def parse_tiers(game, text, level=LEVEL):
    """-> [the sets of each of TIERS]; every error in the file at once"""
    tiers, cur, block, errors = {t: [] for t in TIERS}, None, [], []

    def flush():
        if not block: return
        ln, lines = block[0][0], [t for _, t in block]
        block.clear()
        if cur is None: errors.append(f'line {ln}: {lines[0]}: before the first "=== {TIERS[0]} ==="')
        elif cur in tiers:
            try: tiers[cur].append(parse_set(game, lines, level))
            except Error as e: errors.append(f'line {ln}: {lines[0]}: {e}')
    for i, ln in enumerate(text.splitlines(), 1):
        ln = ln.strip().lstrip('\ufeff')
        if ln.startswith('#'): continue
        m = re.fullmatch(r'===\s*\[?(.*?)\]?\s*===', ln)
        if m:
            flush()
            cur = next((t for t in TIERS if t.lower() == m[1].lower()), m[1])
            if cur not in tiers: errors.append(f'line {i}: {cur!r} is not one of {", ".join(TIERS)}')
        elif ln: block.append((i, ln))
        else: flush()
    flush()
    for t, sets in tiers.items():
        if errors: break
        # (each team: six species, six items)
        items = [p.get('item') for p in sets]
        if len({p['devId'] for p in sets}) < 6: errors.append(f'{t} needs at least 6 species')
        elif len({i for i in items if i}) + items.count(None) < 6: errors.append(f'{t} needs at least 6 different items')
    if errors: raise Error('\n'.join(errors))
    return list(tiers.values())


def prepare(rows, also=None):
    """makes the tournament's rows (and, for testing, those `also` matches) ones the runtime can copy sets over; every
    value stays the game's own -> their ids"""
    by = {r.get('trid'): r for r in rows}
    ids = ROSTER + [t for t in by if t and also and re.match(also, t) and t not in ROSTER]
    missing = [t for t in ids if t not in by]
    if missing: raise Error(f'trainers not in the game: {", ".join(missing)}')
    for t in ids:
        for i in range(1, 7): by[t][f'poke{i}'] = full(by[t].get(f'poke{i}', {}), POKE)
        by[t].setdefault('changeGem', 0)
    return ids


# ---- the teams the runtime draws while the game runs (runtime/hle/sv_battle_tower.c), in the game's own copy of the
# table. A Pokémon stored with every field present is always the same size and refers only to itself: any set of the
# pool can be copied over any such Pokémon.
def full(row, fields):
    """the row with every field stored (0 / an empty table where it has none)"""
    return {n: full(row.get(n, {}), k) if isinstance(k, list) else row.get(n, 0) for n, k in fields}


def blob(p):
    """-> (the bytes, where the table starts in them); at a multiple of 8 in the file, as _put_table is told"""
    b = bytearray()
    t = _put_table(b, full(p, POKE), POKE)
    _align(b, 8)
    return bytes(b), t


def slots(data, ids):
    """{trainer id: (the six Pokémon's blob positions in the table's file, changeGem's)}"""
    out, (_, t) = {}, blob({})
    for p in fb_rows(data):
        f = fb_table(data, p)
        if not f or f[0] is None: continue
        s = f[0] + _u32(data, f[0])
        name = bytes(data[s + 4:s + 4 + _u32(data, s)]).decode()
        if name in ids: out[name] = [q + _u32(data, q) - t for q in f[8:14]], f[7]
    return out


def tower_file(data, tiers, ids, species):
    """'SVTOWER4'; u32: table size, blob size, the sets of each tier (4), trainers, names; u16 x4: where a blob has its
    species, item, Tera Type, shininess; the sets' blobs, tier by tier; per trainer its id (48 bytes), its six positions, its
    changeGem's position (u32); the species' names by their number (24 bytes each: what the F1 menu shows)"""
    blobs = [blob(p)[0] for sets in tiers for p in sets]
    size, t = len(blobs[0]), blob({})[1]
    f = fb_table(blobs[0], t)
    where = [f[[n for n, _ in POKE].index(k)] for k in ('devId', 'item', 'gem', 'rare')]
    at = slots(data, set(ids))
    out = (b'SVTOWER4' + struct.pack('<8I4H', len(data), size, *map(len, tiers), len(at), len(species), *where) +
           b''.join(blobs))
    for n, (q, gem) in at.items():
        for a in q:  # each really is a blob: the same but for its values
            if a % 8 or fb_table(data, a + t) != [a + x for x in f]: raise Error(f'{n}: unexpected layout')
        if len(n.encode()) > 47: raise Error(f'{n}: a long id')
        out += n.encode().ljust(48, b'\0') + struct.pack('<7I', *q, gem)
    return out + b''.join(n.encode()[:23].decode(errors='ignore').encode().ljust(24, b'\0') for n in species)


# ---- what they say
NAME = 16  # a name's room in a talk file, in UTF-16 units with the 0 ending (the longest is 12)


def labels(tbl):
    """a message file's .tbl -> its lines' labels: 'AHTB', u32 count, then u64 hash, u16 length, the name with its 0"""
    if tbl[:4] != b'AHTB': raise Error('unexpected message labels')
    out, p = [], 8
    for _ in range(_u32(tbl, 4)):
        n, = struct.unpack_from('<H', tbl, p + 8)
        out.append(tbl[p + 10:p + 10 + n].rstrip(b'\0').decode())
        p += 10 + n
    return out


def talk_file(dat, names, english, labs, swaps):
    """-> (the message file, the same text but with room for any name in the lines of `swaps`; what the runtime needs to
    write them: 'SVTALK1', u32: the message file's size, names, lines, units; the names (NAME units each); per line u32
    x7: its number, its text's position and length as they are, its room, where its new text starts in the units, the
    lengths before the name and after it (0: no name in it); the units)"""
    import sv_zukan_units as msg
    lines, at = msg.decode(dat), {l: i for i, l in enumerate(labs)}
    if len(labs) == len(lines) + 1 and labs[-1].endswith('_max'): labs = labs[:-1]  # (the game's end mark)
    if len(labs) != len(lines): raise Error('a message file and its labels differ')
    new = {}
    for label, to in swaps.items():
        i = at[label]
        name = swaps.get(to, to) if to in at else to  # (the other line may name one too)
        cs = lines[at.get(to, i)][0]
        pre, suf = cs, []
        if name not in at:
            n = names[english.index(name)]
            where = [k for k in range(len(cs)) if cs[k:k + len(n)] == n]
            if not where and to not in at: continue  # (this language's doesn't name it: nothing to change)
            if len(where) != 1: raise Error(f'{label}: {name} is in it {len(where)} times')
            pre, suf = cs[:where[0]], cs[where[0] + len(n):]
        elif to in swaps: raise Error(f'{label}: {to} changes too')
        new[i] = pre, suf
    # (the text after the 0 ending is never read: room for the longest)
    room = {i: max(len(lines[i][0]), len(p) + len(s) + (NAME - 1 if s else 0)) for i, (p, s) in new.items()}
    b = bytearray(msg.encode([(cs + [0] * (room.get(i, len(cs)) - len(cs)), f) for i, (cs, f) in enumerate(lines)]))
    recs, units = b'', []
    for i, (pre, suf) in sorted(new.items()):
        e = 0x14 + 8 * i
        struct.pack_into('<H', b, e + 4, len(lines[i][0]))
        recs += struct.pack('<7I', i, 0x10 + _u32(b, e), len(lines[i][0]), room[i], len(units), len(pre), len(suf))
        units += pre + suf
    if msg.decode(bytes(b)) != lines: raise Error('a message file reads back differently')
    if max(map(len, names)) >= NAME: raise Error('a long name')
    return bytes(b), (b'SVTALK1\0' + struct.pack('<4I', len(b), len(names), len(new), len(units)) +
                      b''.join(struct.pack(f'<{NAME}H', *n, *[0] * (NAME - len(n))) for n in names) + recs +
                      struct.pack(f'<{len(units)}H', *units))


def talk(files):
    """-> {path under the output folder: bytes}"""
    import sv_zukan_units as msg
    out, names = {}, {l: [[c for c in cs if c] for cs, _ in msg.decode(files.get(f'{l}/common/monsname', files['species']))]
                  for l in LANGS}
    english = [msg.text(n) for n in names['English']]
    for k, swaps in TALK.items():
        labs = labels(files[k + '.tbl'])
        for l in LANGS:
            dat, rec = talk_file(files[f'{l}/{k}'], names[l], english, labs, swaps)
            out[f'romfs/message/dat/{l}/{k}.dat'], out[f'talk/{l}/{k}.bin'] = dat, rec
    return out


def make(files, text, also=None):
    """FILES' contents, the sets' text -> {path under the output folder: bytes}"""
    game, rows = Game(files), decode(files['trdata'])
    if decode(encode(rows)) != rows: raise Error('the trainer table does not survive a rewrite')
    tiers = parse_tiers(game, text)
    ids = prepare(rows, also)
    data = encode(rows)
    if decode(data) != rows: raise Error('the new trainer table reads back differently')
    return {'romfs/' + TRDATA: data, 'tower.bin': tower_file(data, tiers, ids, game.names['species']),
            **talk(files), 'teams.txt': text.encode()}  # (a copy to start one's own from)


def write(out, made):
    """made whole, then swapped in: the runtime never sees half of it"""
    out = out.rstrip('/\\')
    shutil.rmtree(out + '.new', ignore_errors=True)
    for rel, data in {**made, '.made': str(VERSION).encode()}.items():
        path = os.path.join(out + '.new', *rel.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f: f.write(data)
    shutil.rmtree(out, ignore_errors=True)
    os.replace(out + '.new', out)


# ---- the game's packs (tools/za/prompt_textures.py, on its own: that one needs numpy, Pillow and fontTools)
def fnv1a64(s):
    h = 0xCBF29CE484222645
    for c in s.encode(): h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def open_packs(romfs):
    if os.path.isdir(romfs): romfs = os.path.join(romfs, 'arc', 'data.trpfs')
    with open(romfs, 'rb') as f: img = memoryview(mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ))
    if romfs.endswith('.trpfs'): return img
    h = struct.unpack_from('<10Q', img, 0)
    fm, o = img[h[7]:h[7] + h[8]], 0
    while o + 0x20 <= len(fm):
        _, _, off, size, _, nl = struct.unpack_from('<IIQQII', fm, o)
        if bytes(fm[o + 0x20:o + 0x20 + nl]) == b'data.trpfs': return img[h[9] + off:h[9] + off + size]
        o += 0x20 + ((nl + 3) & ~3)
    raise Error(f'{romfs}: no data.trpfs in it')


def ooz_unpack(ooz):
    lib = ctypes.CDLL(os.path.abspath(ooz))
    lib.ooz_decompress.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t]

    def unpack(_, size, raw):
        if size == len(raw): return raw
        buf = ctypes.create_string_buffer(size + 64)
        if lib.ooz_decompress(raw, len(raw), buf, size) != size: raise Error('a file of the game cannot be decompressed')
        return buf.raw[:size]
    return unpack


def extract(m, unpack, paths=FILES):
    """{name: path} -> {name: bytes} (unpack: (compression, size, raw) -> bytes, prompt_textures.py's or ooz_unpack's)"""
    u64 = lambda p: struct.unpack_from('<Q', m, p)[0]
    vec = lambda p: (_u32(m, p + _u32(m, p)), p + _u32(m, p) + 4)
    want, out = {fnv1a64(p): n for n, p in paths.items()}, {}
    at = u64(8)
    n, packs = vec(fb_table(m, at + _u32(m, at))[1])
    for i in range(n):
        at = u64(packs + 8 * i)
        t = fb_table(m, at + _u32(m, at))
        nh, hp = vec(t[0])
        for j, h in enumerate(struct.unpack_from(f'<{nh}Q', m, hp)):
            if h not in want: continue
            e = vec(t[1])[1] + 4 * j
            f = fb_table(m, e + _u32(m, e))
            size, (dn, dp) = u64(f[3]), vec(f[4])
            comp = m[f[1]] if f[1] else 0xFF
            out[want.pop(h)] = bytes(unpack(comp, size, bytes(m[dp:dp + dn])))
        if not want: return out
    raise Error(f'not in the game files: {", ".join(want.values())}')


def main():
    ap = argparse.ArgumentParser(description='Battle Tower teams for the academy tournament')
    ap.add_argument('--romfs', default='extracted/romfs.bin')
    ap.add_argument('--ooz', required=True)
    ap.add_argument('--teams', default=os.path.join(HERE, '..', 'tower', 'pool.txt'))
    ap.add_argument('--also', metavar='REGEX', help='for testing: trainers outside the tournament too, by id (area: the '
                    'ones met on the road)')
    ap.add_argument('--out', default='cache/battle_tower/violet')
    a = ap.parse_args()
    files = extract(open_packs(a.romfs), ooz_unpack(a.ooz))
    with open(a.teams, encoding='utf-8') as f: made = make(files, f.read(), a.also)
    write(a.out, made)
    print(a.out)


if __name__ == '__main__':
    try: main()
    except Error as e: sys.exit(f'error: {e}')

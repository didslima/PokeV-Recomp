"""tools/za/sv_battle_tower.py without the game's files: the trainer table's rewrite, Pokémon Showdown's text, the tiers."""
import os, struct, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'za'))
import sv_battle_tower as bt


def fails(fn, *text):
    try: fn()
    except bt.Error as e:
        for t in text: assert t in str(e), (t, str(e))
        return
    raise AssertionError(f'accepted; expected {text}')


g = object.__new__(bt.Game)
g.names = {'species': ['', 'Garchomp', 'Mr. Mime', 'Flabébé', 'Missing'] + [f'Mon{i}' for i in range(5, 20)],
           'moves': ['', 'Earthquake', 'U-turn', 'Return', 'Fire Fang'], 'items': ['', 'Life Orb', '???', "King's Rock"],
           'abilities': ['', 'Sand Veil', 'Rough Skin']}
g.ids = {k: {bt.key(n): i for i, n in reversed(list(enumerate(v))) if i and bt.key(n)} for k, v in g.names.items()}
g.usable = {1, 2, 4}
g.pokemon = {(i, 0): (True, [1, 1, 2]) for i in range(1, 20)}
g.pokemon[4, 0] = (False, [0, 0, 0])
g.pokemon[1, 1] = (True, [1, 1, 1])

SET = '''Chompy (Garchomp) (M) @ Life Orb
Ability: Rough Skin
Level: 50
Shiny: Yes
Tera Type: Steel
EVs: 252 Atk / 4 Def / 252 Spe
Jolly Nature
IVs: 0 SpA
- Earthquake
- U-turn'''
fill = lambda t: f'=== {t} ===\n' + '\n\n'.join(f'Mon{i}\n- U-turn' for i in range(5, 11)) + '\n\n'
one = lambda x, level=100: bt.parse_set(g, x.split('\n'), level)
tiers = bt.parse_tiers(g, fill('uu') + SET + '\n\n# note\nFlabebe\n- Fire Fang\n\n' + fill('OU') + fill('[Ubers]') + fill('ag'))
assert [len(t) for t in tiers] == [8, 6, 6, 6]
p, q = tiers[0][6:]
assert (p['devId'], p['item'], p['sex'], p['level'], p['rare'], p['gem'], p['nature'], p['ability']) == (1, 1, 1, 50, 2, 10, 14, 4)
assert p['ev'] == {'atk': 252, 'def': 4, 'spe': 252} and p['iv'] == {'hp': 31, 'atk': 31, 'def': 31, 'spd': 31, 'spe': 31}
assert p['waza1'] == {'id': 1} and p['waza2'] == {'id': 2} and p['waza3'] == {} and p['wazaType'] == 1 and p['talentType'] == 2
assert q['devId'] == 3 and q['level'] == 100 and 'item' not in q
# two abilities of one name: the Pokémon's own
g.names['abilities'] += ['As One', 'As One']
g.ids['abilities']['asone'] = 3
g.pokemon[2, 0] = (True, [4, 4, 4])
assert one('Mr. Mime\nAbility: As One\n- U-turn')['ability'] == 2

bad = lambda x: lambda: bt.parse_tiers(g, '=== UU ===\n' + x)
fails(bad(SET.replace('Rough Skin', 'Levitate')), 'line 2', 'Levitate')
fails(bad(SET + '\nForm: 1'), 'its abilities are Sand Veil')
fails(bad(SET + '\nForm: 9'), 'form 9 is not in the game')
fails(bad('Missing\n- Earthquake'), 'not in the game')
fails(bad('Garchomp\n- Return'), 'cannot be used')
fails(bad('Garchomp'), '1 to 4 different moves')
fails(bad('Garchomp\n- U-turn\n- U-turn'), 'different moves')
fails(bad(SET.replace('4 Def', '252 Def')), '756 EVs')
fails(bad(SET.replace('252 Atk', '253 Atk')), 'over 252')
fails(bad(SET.replace('Level: 50', 'Level: 101')), 'level 101')
fails(bad('Garchmop\n- U-turn\n\nGarchomp\n- Splish'), 'line 2', 'Garchmop', 'line 5', 'Splish')  # all at once
fails(lambda: bt.parse_tiers(g, 'Garchomp\n- U-turn'), 'before the first')
fails(bad('=== RU ==='), "'RU' is not one of UU, OU, Ubers, AG")
fails(lambda: bt.parse_tiers(g, fill('UU') + fill('OU') + fill('AG')), 'Ubers needs at least 6 species')
fails(lambda: bt.parse_tiers(g, fill('OU') + fill('Ubers') + fill('AG') + fill('UU').replace('\n-', ' @ Life Orb\n-')), 'UU needs at least 6 different items')

# the table: what isn't stored stays so, stored zeros and empty tables too
trainer = lambda i, t: {'trid': t, 'nameLabel': f'NAME_{i}', 'type': '', 'money': i % 100, 'battleType': i % 2, 'aiBasic': 1,
                        'changeGem': 0, **{f'poke{k}': {'devId': k, 'level': i, 'waza1': {'id': 1}, 'waza2': {}} for k in range(1, 7)},
                        'popPinch2': 'é' * (i % 5)}
rows = [trainer(i, t) for i, t in enumerate(bt.ROSTER + ['rival', 'bystander'])] + [{}]
d = bt.encode(rows)
assert bt.decode(d) == rows and bt.encode(bt.decode(d)) == d


def aligned(p, fields):  # every scalar and offset at a multiple of its size, as the game's reader takes it
    for (n, k), at in zip(fields, bt.fb_table(d, p)):
        if at is None: continue
        assert at % (struct.calcsize(k) if isinstance(k, str) and k != 'str' else 4) == 0, (n, at)
        if isinstance(k, list): aligned(at + struct.unpack_from('<I', d, at)[0], k)


for q in bt.fb_rows(d): aligned(q, bt.TRAINER)
try: bt.decode(bt.encode([{'trid': 'x'}])[:-1] and d[:40])
except (struct.error, IndexError, bt.Error): pass
else: raise AssertionError('a cut file was read')

# the runtime's file, and the table it goes with: the same values as the game's, for everyone
big = [{'devId': i, 'item': 1 + i % 12, 'gem': 5, 'level': 80} for i in range(5, 20)]
a, before = bt.decode(d), bt.decode(d)
ids = bt.prepare(a)
assert ids == bt.ROSTER and len(set(ids)) == 39
norm = lambda x: {**x, 'changeGem': x.get('changeGem', 0), **{f'poke{i}': bt.full(x[f'poke{i}'], bt.POKE) for i in range(1, 7)}}
assert all(x == (norm(y) if y.get('trid') in ids else y) for x, y in zip(a, before))
d = bytearray(bt.encode(a))
assert bt.decode(d) == a
names = ['', 'Ab', 'é' * 12]  # (24 bytes: cut before a half letter)
f = bt.tower_file(d, [big, big[:6], big[:7], big[:8]], ids, names)
total, size, t0, t1, t2, t3, trainers, nnames, o_dev, o_item, o_gem, o_rare = struct.unpack_from('<8I4H', f, 8)
sets = t0 + t1 + t2 + t3
assert f[:8] == b'SVTOWER4' and (total, t0, t1, t2, t3, trainers, nnames) == (len(d), 15, 6, 7, 8, 39, 3)
assert len(f) == 48 + size * sets + trainers * 76 + 24 * 3
assert [f[-72 + 24 * i:][:24].rstrip(b'\0').decode() for i in range(3)] == ['', 'Ab', 'é' * 11]
for n in range(trainers):
    e = 48 + size * sets + 76 * n
    name, (*at, gem) = f[e:e + 48].rstrip(b'\0').decode(), struct.unpack_from('<7I', f, e + 48)
    for i, q in enumerate(at): d[q:q + size] = f[48 + size * i:48 + size * (i + 1)]
    d[gem] = 1
    assert name in ids
got = {x.get('trid'): x for x in bt.decode(d)}
for n in bt.ROSTER:
    assert [got[n][f'poke{i + 1}'] for i in range(6)] == [bt.full(x, bt.POKE) for x in big[:6]] and got[n]['changeGem'] == 1
assert got['bystander'] == before[-2]
assert bt.prepare(bt.decode(bt.encode(before)), 'by') == bt.ROSTER + ['bystander']
fails(lambda: bt.prepare(bt.decode(bt.encode(before[:5]))), 'not in the game')
with tempfile.TemporaryDirectory() as o:
    for made in ({'a/b': b'1', 'c': b'2'}, {'c': b'3'}): bt.write(o + '/x/', made)  # (whole: nothing of the one before)
    assert sorted(os.listdir(o + '/x')) == ['.made', 'c'] and os.listdir(o) == ['x']
    assert open(o + '/x/.made').read() == str(bt.VERSION)
# what they say: the file reads the same, with room; a line of another's, one with a name, both
import sv_zukan_units as msg
enc = lambda ls: msg.encode([([ord(c) for c in x] + [0], i) for i, x in enumerate(ls)])
u16 = lambda x: [ord(c) for c in x]
dat = enc(['Hi', 'Go, Ab!', 'Attack, Ab, with Cut!', 'Take this!', 'Ab and Ab'])
labs = ['l0', 'l1', 'l2', 'l3', 'l4']
tbl = b'AHTB' + struct.pack('<I', 5) + b''.join(struct.pack('<QH', i, 3) + x.encode() + b'\0' for i, x in enumerate(labs))
assert bt.labels(tbl) == labs
new, rec = bt.talk_file(dat, [[], u16('Ab')], ['', 'Ab'], labs, {'l1': 'Ab', 'l2': 'l3', 'l0': 'l1'})
assert msg.decode(new) == msg.decode(dat) and len(new) > len(dat) and rec[:8] == b'SVTALK1\0'
assert struct.unpack_from('<4I', rec, 8) == (len(new), 2, 3, 8 + 8 + 11 - 4)
fails(lambda: bt.talk_file(dat, [[], u16('Ab')], ['', 'Ab'], labs, {'l4': 'Ab'}), '2 times')
assert bt.talk_file(dat, [[], u16('Ab')], ['', 'Ab'], labs, {'l3': 'Ab'})[0] == dat  # (doesn't name it: left as it is)
fails(lambda: bt.talk_file(dat, [[], u16('Ab')], ['', 'Ab'], labs[1:], {}), 'differ')
assert bt.talk_file(dat, [[], u16('Ab')], ['', 'Ab'], labs + ['l_max'], {})[0]
h = open(os.path.join(HERE, '..', 'runtime', 'hle', 'sv_battle_tower.h')).read()
assert f'#define TOWER_VERSION {bt.VERSION} ' in h
print('ok')

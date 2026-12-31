"""zaimport --pokemon (tools/zaimport/PokemonEditEngine.cs): listing, checking and editing the Pokémon of a Scarlet /
Violet save, driven through its command line on saves made here (no game data needed).
REQUIRE_DOTNET=1 (CI): fails, never skips, without the .NET SDK."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

# Makes <out>/violet and <out>/scarlet: Pokémon PKHeX itself generates from the game's encounters (so they are legal),
# two in the party and four in the boxes, plus an egg.
FIXTURE = r'''
using System.Buffers.Binary;
using System.Reflection;
using PKHeX.Core;

static SCBlock MakeBlock(uint key, SCTypeCode type, byte[] data)
{
    int head = type == SCTypeCode.Object ? 9 : 5;
    byte[] buf = new byte[head + data.Length];
    BinaryPrimitives.WriteUInt32LittleEndian(buf, key);
    buf[4] = (byte)type;
    if (head == 9) BinaryPrimitives.WriteInt32LittleEndian(buf.AsSpan(5), data.Length);
    data.CopyTo(buf, head);
    var rng = new SCXorShift32(key);
    for (int i = 4; i < buf.Length; i++) buf[i] ^= rng.Next();
    int off = 0;
    return SCBlock.ReadFromOffset(buf, ref off);
}

static PK9 Make(SAV9SV sav, ushort species, byte level)
{
    var blank = new PK9 { Species = species, CurrentLevel = level };
    foreach (var enc in EncounterMovesetGenerator.GenerateEncounters(blank, sav, ReadOnlyMemory<ushort>.Empty, sav.Version))
    {
        if (enc.IsEgg || enc.LevelMin > level) continue;
        if (enc.ConvertToPKM(sav) is not PK9 pk || pk.Species != species) continue;
        // (generated at random: never with a value the tests are about to set, or that edit would change nothing)
        for (int i = 0; i < 100 && (pk.IsShiny || pk.Nature is Nature.Adamant or Nature.Jolly || pk.TeraTypeOriginal == MoveType.Fire); i++)
            pk = (PK9)enc.ConvertToPKM(sav);
        if (pk.IsShiny || pk.Nature is Nature.Adamant or Nature.Jolly || !new LegalityAnalysis(pk).Valid) continue;
        pk.ResetPartyStats();
        pk.RefreshChecksum();
        return pk;
    }
    throw new Exception($"no legal encounter for species {species}");
}

foreach (var (name, ver) in new[] { ("violet", GameVersion.VL), ("scarlet", GameVersion.SL) })
{
    var sizes = new Dictionary<uint, int>
    {
        [0x21C9BD44u] = 0xBB80, [0xE3E89BD1u] = 0x68, [0x3AA1A9ADu] = 6 * 0x158 + 8, [0x0D66012Cu] = 32 * 30 * 0x158,
        [0x19722C89u] = 0x600, [0x4F35D0DDu] = 4, [0x0DEAAEBDu] = 0x20 * 2048, [0xF5D7C0E2u] = 0x18 * 2048,
        [0xEDAFF794u] = 4, [0xCAAC8800u] = 0x20000, [0x100B93DAu] = 0x20000, [0x0C62D416u] = 0x20000,
    };
    var seen = new HashSet<uint>();
    var blocks = new List<SCBlock>();
    foreach (var f in typeof(SaveBlockAccessor9SV).GetFields(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static))
    {
        if (f.FieldType != typeof(uint)) continue;
        uint key = (uint)f.GetValue(null)!;
        if (!seen.Add(key)) continue;
        var data = new byte[sizes.GetValueOrDefault(key, 0x2000)];
        blocks.Add(MakeBlock(key, key == 0x4F35D0DDu ? SCTypeCode.UInt32 : SCTypeCode.Object, data));
    }
    blocks.Sort((a, b) => a.Key.CompareTo(b.Key));
    var sav = new SAV9SV(SwishCrypto.Encrypt(blocks)) { Version = ver, OT = "Tester", TID16 = 1234, SID16 = 4321 };
    sav.Accessor.GetBlock(0xE3E89BD1u).Data[0x07] = 2;  // (English)
    void Set(PK9 pk, int box, int slot)
    {
        if (box < 0) sav.SetPartySlotAtIndex(pk, slot, EntityImportSettings.Verbatim);
        else sav.SetBoxSlotAtIndex(pk, box, slot, EntityImportSettings.Verbatim);
    }
    var hurt = Make(sav, 906, 5);    // Sprigatito
    hurt.Stat_HPCurrent = 1;
    Set(hurt, -1, 0);
    Set(Make(sav, 25, 20), -1, 1);   // Pikachu
    Set(Make(sav, 915, 10), 0, 0);   // Lechonk
    Set(Make(sav, 25, 20), 0, 7);
    Set(Make(sav, 1017, 20), 3, 29); // Ogerpon
    Set(Make(sav, 921, 10), 31, 29); // Pawmi
    var egg = Make(sav, 915, 10);
    egg.IsEgg = true;
    egg.RefreshChecksum();
    Set(egg, 1, 0);
    File.WriteAllBytes(Path.Combine(args[0], name), sav.Write().ToArray());
    // <name>_new: a game just started, before the academy: no enrollment date (a block PKHeX's own reader asks for)
    var full = SwishCrypto.Decrypt(sav.Write().ToArray());
    File.WriteAllBytes(Path.Combine(args[0], name + "_new"), SwishCrypto.Encrypt(full.Where(b => b.Key != 0xC7409C89u).ToList()).ToArray());
    // <name>_mod: a wild Pawmi of a level no place of the game has, as a mod of the wild Pokémon leaves it
    var wild = EncounterMovesetGenerator.GenerateEncounters(new PK9 { Species = 921, CurrentLevel = 20 }, sav, ReadOnlyMemory<ushort>.Empty, ver)
        .OfType<EncounterSlot9>().First();
    var odd = (PK9)wild.ConvertToPKM(sav);
    odd.MetLevel = odd.ObedienceLevel = 77;
    odd.CurrentLevel = 77;
    odd.ResetPartyStats();
    odd.RefreshChecksum();
    Set(odd, 0, 0);
    File.WriteAllBytes(Path.Combine(args[0], name + "_mod"), sav.Write().ToArray());
}
'''

PROJECT = '''<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Exe</OutputType>
<TargetFramework>net10.0</TargetFramework><ImplicitUsings>enable</ImplicitUsings><Nullable>enable</Nullable></PropertyGroup>
<ItemGroup><Reference Include="PKHeX.Core"><HintPath>{}</HintPath></Reference></ItemGroup></Project>'''


class Tool:
    def __init__(self, dll, tmp): self.dll, self.tmp = dll, tmp

    def run(self, *a, ok=True):
        r = subprocess.run(['dotnet', str(self.dll), '--pokemon', *map(str, a)], capture_output=True)
        out = json.loads(r.stdout.decode('utf-8'))  # (one JSON object whatever happens)
        assert out['ok'] == ok and (r.returncode == 0) == ok, (a, out if len(r.stdout) < 3000 else r.returncode)
        return out

    def list(self, save, game): return {(m['box'], m['slot']): m for m in self.run('--save', save, '--game', game, '--list')['pokemon']}

    def edits(self, items):
        p = self.tmp / 'edits.json'
        p.write_text(json.dumps(items, ensure_ascii=False), encoding='utf-8')
        return p

    def edit(self, save, game, items, mode='--apply', ok=True):
        return self.run('--save', save, '--game', game, mode, self.edits({'edits': items}), ok=ok)


def edit_of(mon, **values): return {'box': mon['box'], 'slot': mon['slot'], 'fingerprint': mon['fingerprint'], 'set': values}


def check_game(t, src, game):
    save = t.tmp / f'{game}_work'

    def fresh():
        shutil.copyfile(src, save)
        return t.list(save, game)
    mons = fresh()
    orig = src.read_bytes()
    assert save.read_bytes() == orig, 'listing wrote to the save'
    assert sorted(mons) == [(-1, 0), (-1, 1), (0, 0), (0, 7), (1, 0), (3, 29), (31, 29)]
    assert all(m['legal'] and not m['issues'] for m in mons.values() if not m['egg']), mons
    other = 'scarlet' if game == 'violet' else 'violet'
    assert 'slot was selected' in t.run('--save', save, '--game', other, '--list', ok=False)['error']

    # types, in the catalog's numbers: Pikachu Electric, Sprigatito Grass, Ogerpon Grass and, with a mask, the mask's too
    names = {t['id']: t['name'] for t in t.run('--catalog')['types']}
    assert [[names[k] for k in mons[at]['types']] for at in ((0, 7), (-1, 0), (3, 29))] == [['Electric'], ['Grass'], ['Grass']]
    # authoritative species+form baseStats in [HP, Atk, Def, SpA, SpD, Spe] order
    assert mons[(0, 7)]['baseStats'] == [35, 55, 40, 50, 50, 90], mons[(0, 7)]['baseStats']
    assert mons[(-1, 0)]['baseStats'] == [40, 61, 54, 45, 45, 65], mons[(-1, 0)]['baseStats']
    assert mons[(3, 29)]['baseStats'] == [80, 120, 84, 60, 96, 110], mons[(3, 29)]['baseStats']

    # what it can learn: moves on the list leave it legal, others don't, and a higher level only adds to it
    pika = mons[(0, 7)]
    can = pika['legalMoves']
    known = [m['id'] for m in t.run('--catalog')['moves']]
    assert set(filter(None, pika['moves'])) <= set(can) <= set(known) and 85 in can
    assert all(set(filter(None, m['moves'])) <= set(m['legalMoves']) for m in mons.values() if not m['egg'])
    cannot = [k for k in known if k not in can]
    for moves, legal in ((can[:4], True), (can[-4:], True), (can[len(can) // 2:][:4], True), ([can[0], cannot[0]], False), ([cannot[-1]], False)):
        got = t.edit(save, game, [edit_of(pika, moves=moves)], '--check')['pokemon'][0]
        assert got['legal'] == legal, (moves, got['issues'])
    assert set(can) <= set(t.edit(save, game, [edit_of(pika, level=100)], '--check')['pokemon'][0]['legalMoves'])

    # a legal edit of every kind at once, in the party and in a box: --check says what --apply then does
    want = dict(nickname='Zé', level=50, statNature=3, evs=[4, 252, 0, 0, 0, 252], teraType=9, shiny=False, heldItem=236,
                moves=[85, 98, 86])  # (Light Ball; Thunderbolt from its TM, Quick Attack, Thunder Wave)
    for at in ((-1, 1), (0, 7)):
        mons = fresh()
        e = [edit_of(mons[at], **want)]
        dry = t.edit(save, game, e, '--check')
        assert dry['written'] is False and dry['changed'] == 1 and save.read_bytes() == orig, '--check wrote to the save'
        done = t.edit(save, game, e)
        assert done['written'] is True and done['pokemon'] == dry['pokemon']
        after = t.list(save, game)
        m = after.pop(at)
        assert m == done['pokemon'][0]
        for k, v in want.items(): assert m[k] == (v + [0] if k == 'moves' else v), (k, m[k])
        assert m['nicknamed'] and m['nature'] == mons[at]['nature'] and m['stats'] != mons[at]['stats']
        assert m['legal'], m['issues']
        mons.pop(at)
        assert after == mons, 'another Pokémon changed'
        # the edit above again: nothing to do, nothing written
        before = save.read_bytes()
        assert t.edit(save, game, [edit_of(m, **want)]) == dict(ok=True, written=False, changed=0, pokemon=[m])
        assert save.read_bytes() == before

    # a hurt party Pokémon given the values it already has stays hurt: only a real change recomputes its stats
    mons = fresh()
    keep = {k: mons[-1, 0][k] for k in ('level', 'nature', 'statNature', 'abilitySlot', 'ivs', 'evs', 'moves', 'heldItem',
                                        'teraType', 'shiny', 'ball', 'nickname')}
    assert t.edit(save, game, [edit_of(mons[-1, 0], **keep)])['changed'] == 0 and save.read_bytes() == orig

    # several at once; the rest of the values
    mons = fresh()
    r = t.edit(save, game, [edit_of(mons[0, 0], shiny=True, ivs=[31, 30, 29, 28, 27, 26], ball=11, abilitySlot=2),
                            edit_of(mons[31, 29], nature=13), edit_of(mons[-1, 0], level=100)])
    a, b, c = r['pokemon']
    assert r['changed'] == 3, [(m['name'], m['nature'], m['level']) for m in (*mons.values(), *r['pokemon'])]
    assert a['shiny'] and a['ivs'] == [31, 30, 29, 28, 27, 26] and a['ball'] == 11
    assert a['abilitySlot'] == 2 and a['ability'] == a['abilities'][2]['id']
    assert b['nature'] == b['statNature'] == 13, 'without a mint the two natures go together'
    assert c['level'] == 100 and c['stats'][0] > mons[-1, 0]['stats'][0]
    # and back to not shiny; "" = the species' own name
    m = t.edit(save, game, [edit_of(a, shiny=False, nickname='')])['pokemon'][0]
    assert not m['shiny'] and not m['nicknamed'] and m['nickname'] == 'Lechonk'

    # neutral natures: Serious has a mint; the others have none and are the Pokémon's own nature, as the editor sends them
    # (runtime/ui/pokemon_data.h, nature_by_birth)
    mons = fresh()
    own = mons[0, 7]['nature']
    for neutral in (0, 6, 12, 18, 24):
        values = dict(nature=own if neutral == 12 else neutral, statNature=neutral)
        n = t.edit(save, game, [edit_of(mons[0, 7], **values)], '--check')['pokemon'][0]
        assert n['legal'] and n['statNature'] == neutral, (neutral, n['issues'])

    # a held item that is the form
    mons = fresh()
    og = t.edit(save, game, [edit_of(mons[3, 29], heldItem=2407)], '--check')['pokemon'][0]  # (Wellspring / a mask)
    assert og['form'] != 0 and og['heldItem'] == 2407, og
    assert not og['teraEditable']

    # an illegal but storable value is told, not refused
    m = t.edit(save, game, [edit_of(mons[0, 0], moves=[295])], '--check')['pokemon'][0]  # (Luster Purge)
    assert not m['legal'] and m['issues']

    # removing: a box slot is emptied, the party closes up and keeps a battler; nobody else changes
    def gone(mon, ok=True):
        return t.run('--save', save, '--game', game, '--remove',
                     t.edits({'edits': [{k: mon[k] for k in ('box', 'slot', 'fingerprint')}]}), ok=ok)
    mons = fresh()
    assert gone(mons[0, 7])['written'] is True
    after = t.list(save, game)
    mons.pop((0, 7))
    assert after == mons, 'removing from a box changed something else'
    # several box slots at once: all of them or none, and the party one at a time
    def several(*picked, ok=True):
        return t.run('--save', save, '--game', game, '--remove',
                     t.edits({'edits': [{k: m[k] for k in ('box', 'slot', 'fingerprint')} for m in picked]}), ok=ok)
    mons = fresh()
    a, b = [m for k, m in sorted(mons.items()) if k[0] >= 0 and not m['locked']][:2]
    untouched = save.read_bytes()
    assert 'twice' in several(a, a, ok=False)['error']
    assert 'has changed' in several(a, dict(b, fingerprint='0' * 16), ok=False)['error']
    assert 'one at a time' in several(mons[-1, 0], a, ok=False)['error']
    assert save.read_bytes() == untouched
    assert several(a, b)['changed'] == 2
    mons.pop((a['box'], a['slot']))
    mons.pop((b['box'], b['slot']))
    assert t.list(save, game) == mons, 'removing two changed something else'
    mons = fresh()
    second = mons[-1, 1]
    gone(mons[-1, 0])
    after = t.list(save, game)
    assert (-1, 1) not in after and after[-1, 0]['fingerprint'] == second['fingerprint'], 'the party did not close up'
    before = save.read_bytes()
    assert 'can battle' in gone(after[-1, 0], ok=False)['error']
    assert 'has changed' in gone(dict(after[0, 0], fingerprint='0' * 16), ok=False)['error']
    assert save.read_bytes() == before
    mons = fresh()

    # refused, and the save left alone: all of the edits or none
    good, pika = edit_of(mons[0, 0], level=20), mons[0, 7]
    for bad, why in ((dict(level=0), 'level'), (dict(level=101), 'level'), (dict(evs=[252, 252, 252, 0, 0, 0]), '510'),
                     (dict(evs=[253, 0, 0, 0, 0, 0]), 'EV'), (dict(ivs=[32, 0, 0, 0, 0, 0]), 'IV'), (dict(ivs=[1, 2]), 'six'),
                     (dict(moves=[]), 'at least one'), (dict(moves=[33, 33]), 'twice'), (dict(moves=[9999]), "doesn't exist"),
                     (dict(moves=[-1]), "doesn't exist"), (dict(moves=[1, 2, 3, 4, 5]), 'four'), (dict(nature=25), 'nature'),
                     (dict(statNature=-1), 'statNature'), (dict(abilitySlot=3), 'abilitySlot'), (dict(teraType=18), 'Tera'),
                     (dict(heldItem=632), "can't be held"), (dict(heldItem=70000), "can't be held"), (dict(ball=0), 'ball'),
                     (dict(ball=200), 'ball'), (dict(nickname='ABCDEFGHIJKLM'), '12'), (dict(nickname='a\nb'), 'characters'),
                     (dict(nickname='   '), 'characters')):
        err = t.edit(save, game, [good, edit_of(pika, **bad)], ok=False)['error']
        assert why in err and 'edit 2' in err, (bad, err)
    for items, why in (([edit_of(mons[1, 0], level=5)], 'eggs'), ([edit_of(dict(pika, slot=8), level=5)], 'empty'),
                       ([edit_of(dict(pika, box=32), level=5)], 'no such slot'), ([edit_of(dict(pika, box=-1, slot=2), level=5)], 'no such slot'),
                       ([edit_of(dict(pika, fingerprint='0' * 16), level=5)], 'has changed'), ([good, good], 'twice'),
                       ([edit_of(mons[3, 29], teraType=1)], "can't change"),
                       ([], 'no edits'), ([dict(box=0, slot=7)], 'needed')):
        err = t.edit(save, game, items, ok=False)['error']
        assert why in err, (items, err)
    assert 'valid' in t.edit(save, game, [edit_of(pika, levle=5)], ok=False)['error'], 'a misspelt field must be refused'
    assert save.read_bytes() == orig, 'a refused edit changed the save'
    assert [p.name for p in t.tmp.iterdir() if '.tmp.' in p.name] == []
    print(f'ok   {game}: list, check, apply, refusals')


def main():
    if not shutil.which('dotnet'):
        if os.environ.get('REQUIRE_DOTNET') == '1': raise SystemExit('FAIL: dotnet is required here (REQUIRE_DOTNET=1)')
        print('SKIP: dotnet not available for the Pokémon editor tests')
        return
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        shutil.copytree(ROOT / 'tools/zaimport', tmp / 'src', ignore=shutil.ignore_patterns('bin', 'obj'))
        subprocess.run(['dotnet', 'build', str(tmp / 'src'), '-c', 'Release', '-o', str(tmp / 'zi'), '-v', 'quiet'], check=True)
        (tmp / 'fx').mkdir()
        (tmp / 'fx/Program.cs').write_text(FIXTURE, encoding='utf-8')
        (tmp / 'fx/fx.csproj').write_text(PROJECT.format(tmp / 'zi/PKHeX.Core.dll'), encoding='utf-8')
        (tmp / 'saves').mkdir()
        subprocess.run(['dotnet', 'run', '--project', str(tmp / 'fx'), '-v', 'quiet', '--', str(tmp / 'saves')], check=True)
        t = Tool(tmp / 'zi/zaimport.dll', tmp)

        cat = t.run('--catalog')
        names = {k: {e['id']: e['name'] for e in cat[k]} for k in ('species', 'moves', 'items', 'abilities', 'natures', 'types', 'balls')}
        assert names['species'][25] == 'Pikachu' and names['moves'][85] == 'Thunderbolt' and names['items'][236] == 'Light Ball'
        assert names['items'][328] == 'TM001 Take Down' and names['items'][2160].startswith('TM100 '), 'a TM says its move'
        assert names['natures'][3] == 'Adamant' and names['types'][99] == 'Stellar' and names['balls'][11] == 'Luxury Ball'
        assert len(names['types']) == 19 and len(names['natures']) == 25
        category = {m['name']: m['category'] for m in cat['moves']}  # 0 status, 1 physical, 2 special
        assert set(category.values()) == {0, 1, 2}
        for name, want in {'Growl': 0, 'Will-O-Wisp': 0, 'Tackle': 1, 'Thunder Punch': 1, 'Body Press': 1, 'Surf': 2, 'Psyshock': 2}.items():
            assert category[name] == want, name
        assert t.run('--catalog', '--lang', 'es')['natures'][3]['name'] == 'Firme'
        assert 'language' in t.run('--catalog', '--lang', 'xx', ok=False)['error']
        print('ok   catalog')

        for game in ('violet', 'scarlet'): check_game(t, tmp / 'saves' / game, game)
        for game in ('violet', 'scarlet'):  # not in the original game: told apart from a value made illegal
            mons = t.list(tmp / 'saves' / f'{game}_mod', game)
            odd = mons.pop((0, 0))
            assert not odd['legal'] and odd['unknownOrigin'] and odd['metLevel'] == 77 and odd['metPlace'], odd
            assert not any(m['unknownOrigin'] for m in mons.values())
            m = t.edit(tmp / 'saves' / f'{game}_mod', game, [edit_of(mons[0, 7], moves=[295])], '--check')['pokemon'][0]
            assert not m['legal'] and not m['unknownOrigin'], m
        print('ok   unknown origin')
        for game in ('violet', 'scarlet'):  # a new game's save: read, and written back with nothing added to it
            save, whole = tmp / 'saves' / f'{game}_new', tmp / 'saves' / game
            size = save.stat().st_size
            mons = t.list(save, game)
            assert size < whole.stat().st_size and len(mons) == 7
            done = t.edit(save, game, [edit_of(mons[0, 7], level=42)])
            assert done['written'] and save.stat().st_size == size and t.list(save, game)[0, 7]['level'] == 42
        print('ok   new game')

        junk = tmp / 'junk'
        junk.write_bytes(os.urandom(4096))
        for a in (('--save', junk, '--list'), ('--save', tmp / 'missing', '--list'), ('--list',), (), ('--nope',),
                  ('--save', junk, '--list', '--check', junk)):
            assert t.run(*a, ok=False)['error']
        (tmp / 'bad.json').write_text('{"edits": [')
        assert 'valid' in t.run('--save', tmp / 'saves/violet', '--apply', tmp / 'bad.json', ok=False)['error']
        print('ok   bad input')
    print('test_pokemon_editor: OK')


if __name__ == '__main__':
    main()

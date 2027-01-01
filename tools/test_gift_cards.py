"""zaimport --gift (tools/zaimport/GiftEngine.cs): wonder cards and Pokémon files (.pk*) into a Scarlet / Violet save, through its command line, on
saves and cards made here (no game data needed).
REQUIRE_DOTNET=1 (CI): fails, never skips, without the .NET SDK."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import test_pokemon_editor as editor

ROOT = Path(__file__).resolve().parent.parent

# the editor test's saves, and the cards: a Pokemon, a key item with other items, and one of a kind that is refused
CARDS = r'''
static void Card(string path, Action<WC9> fill)
{
    var wc = new WC9();
    fill(wc);
    File.WriteAllBytes(path, wc.Data.ToArray());
}
static void Item(WC9 wc, int i, int id, int quantity)
{
    BinaryPrimitives.WriteUInt16LittleEndian(wc.Data[(0x18 + 4 * i)..], (ushort)id);
    BinaryPrimitives.WriteUInt16LittleEndian(wc.Data[(0x1A + 4 * i)..], (ushort)quantity);
}
Card(Path.Combine(args[0], "pokemon.wc9"), wc =>
{
    wc.CardType = WC9.GiftType.Pokemon; wc.CardID = 1; wc.Species = 1004; wc.Level = 75;
});
Card(Path.Combine(args[0], "items.wc9"), wc =>
{
    wc.CardType = WC9.GiftType.Item; wc.CardID = 2; Item(wc, 0, 2550, 1); Item(wc, 1, 4, 4); Item(wc, 2, 4, 3);
});
Card(Path.Combine(args[0], "clothing.wc9"), wc => { wc.CardType = WC9.GiftType.Clothing; wc.CardID = 3; });

// Pokemon files: a legal .pk9 of another trainer, Sword / Shield ones (one whose species isn't in Scarlet / Violet)
var other = new SAV9SV { Version = GameVersion.VL, OT = "Other", TID16 = 9, SID16 = 9, Language = 2 };
var traded = Make(other, 915, 10);
File.WriteAllBytes(Path.Combine(args[0], "legal.pk9"), traded.Data.ToArray());
var sealedUp = new byte[0x158];
traded.WriteEncryptedDataParty(sealedUp);
File.WriteAllBytes(Path.Combine(args[0], "encrypted.PK9"), sealedUp);
void Old(string file, ushort species)
{
    var pk = new PK8 { Species = species, CurrentLevel = 30, Move1 = 84, OriginalTrainerName = "Red", Language = 2, HeldItem = 1 };
    pk.ClearNickname();
    pk.RefreshChecksum();
    File.WriteAllBytes(Path.Combine(args[0], file), pk.Data.ToArray());
}
Old("pikachu.pk8", 25);
Old("caterpie.pk8", 10);
var caterpie = new PK9 { Species = 10, CurrentLevel = 5 };
caterpie.RefreshChecksum();
File.WriteAllBytes(Path.Combine(args[0], "caterpie.pk9"), caterpie.Data.ToArray());
'''


def main():
    if not shutil.which('dotnet'):
        if os.environ.get('REQUIRE_DOTNET') == '1': raise SystemExit('FAIL: dotnet is required here (REQUIRE_DOTNET=1)')
        print('SKIP: dotnet not available for the wonder card tests')
        return
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        shutil.copytree(ROOT / 'tools/zaimport', tmp / 'src', ignore=shutil.ignore_patterns('bin', 'obj'))
        subprocess.run(['dotnet', 'build', str(tmp / 'src'), '-c', 'Release', '-o', str(tmp / 'zi'), '-v', 'quiet'], check=True)
        fixture = editor.FIXTURE.replace('foreach (var (name, ver) in', CARDS + 'foreach (var (name, ver) in', 1)
        (tmp / 'fx').mkdir()
        (tmp / 'fx/Program.cs').write_text(fixture, encoding='utf-8')
        (tmp / 'fx/fx.csproj').write_text(editor.PROJECT.format(tmp / 'zi/PKHeX.Core.dll'), encoding='utf-8')
        (tmp / 'out').mkdir()
        subprocess.run(['dotnet', 'run', '--project', str(tmp / 'fx'), '-v', 'quiet', '--', str(tmp / 'out')], check=True)

        def run(mode, save, *cards, game='violet', ok=True, party=False):
            r = subprocess.run(['dotnet', str(tmp / 'zi/zaimport.dll'), '--gift', '--save', str(save), '--game', game, mode,
                                *(['--party'] if party else []), *[str(tmp / 'out' / c) for c in cards]],
                               capture_output=True)
            out = json.loads(r.stdout.decode('utf-8'))
            assert out['ok'] == ok and (r.returncode == 0) == ok, out
            return out

        def mons(save):
            return editor.Tool(tmp / 'zi/zaimport.dll', tmp).list(save, 'violet')

        save = tmp / 'save'
        orig = (tmp / 'out/violet').read_bytes()
        save.write_bytes(orig)
        before = mons(save)

        dry = run('--check', save, 'pokemon.wc9', 'items.wc9')
        assert dry['written'] is False and save.read_bytes() == orig, '--check wrote to the save'
        done = run('--apply', save, 'pokemon.wc9', 'items.wc9')
        assert done['written'] is True
        mon, items = done['gifts']
        assert (mon['kind'], mon['species'], mon['level']) == ('pokemon', 1004, 75)
        assert mon['dexCaughtBefore'] is False and mon['dexCaughtAfter'] is True, 'not registered in the Pokédex'
        assert [(i['id'], i['added']) for i in items['items']] == [(2550, 1), (4, 4), (4, 3)]
        after = mons(save)
        at = (mon['box'], mon['slot'])
        assert at not in before and after.pop(at)['species'] == 1004 and after == before, 'another Pokémon changed'
        print('ok   a Pokémon (in the Pokédex) and items')

        # again: the Pokédex already has it, the key item stays at one, the balls add up
        mon, items = run('--apply', save, 'pokemon.wc9', 'items.wc9')['gifts']
        assert mon['dexCaughtBefore'] is True and (mon['box'], mon['slot']) != at
        assert [i['added'] for i in items['items']] == [0, 4, 3]
        print('ok   a second time')

        # Pokémon files (issue 314)
        save.write_bytes(orig)
        files = ('legal.pk9', 'encrypted.PK9', 'pikachu.pk8')
        dry = run('--check', save, *files)
        assert dry['written'] is False and save.read_bytes() == orig
        legal, enc, old = run('--apply', save, *files)['gifts']
        assert (legal['species'], legal['legal'], legal['issues'], legal['from']) == (915, True, [], ''), legal
        assert (enc['species'], enc['legal']) == (915, True)
        assert (old['species'], old['from'], old['legal'], old['itemRemoved']) == (25, 'pk8', False, True), old
        assert old['issues'], 'no reason given for an illegal one'
        after = mons(save)
        for g in (legal, enc, old):
            assert g['box'] >= 0 and after.pop((g['box'], g['slot']))['species'] == g['species']
        assert after == before
        print('ok   .pk9 and an older .pk* into the boxes')

        # the party: two in it in the test save, so four more and the fifth to a box
        save.write_bytes(orig)
        got = run('--apply', save, *(['legal.pk9'] * 4 + ['pokemon.wc9']), party=True)['gifts']
        assert [(g['box'], g['slot']) for g in got[:4]] == [(-1, 2), (-1, 3), (-1, 4), (-1, 5)], got
        assert got[4]['box'] >= 0
        after = mons(save)
        assert all(after[(-1, i)]['species'] == 915 for i in range(2, 6)) and after[(-1, 0)] == before[(-1, 0)]
        print('ok   into the party, then the boxes')

        save.write_bytes(orig)
        (tmp / 'out/junk.pk9').write_bytes(b'x' * 0x158)
        (tmp / 'out/short.pk9').write_bytes(b'x' * 10)
        for name, why in (('caterpie.pk8', "isn't in Scarlet / Violet"), ('caterpie.pk9', "isn't in Scarlet / Violet"),
                          ('junk.pk9', 'not a Pokémon file'), ('short.pk9', 'not a Pokémon file')):
            error = run('--apply', save, 'legal.pk9', name, ok=False)['error']
            assert why in error and name in error, (name, error)
        assert save.read_bytes() == orig, 'a refused file changed the save'
        print('ok   refused files')

        save.write_bytes(orig)
        (tmp / 'out/junk.wc9').write_bytes(b'x' * 100)
        for cards, why in ((['pokemon.wc9', 'clothing.wc9'], 'only Pokémon and item'), (['junk.wc9'], 'not a Scarlet'),
                           (['missing.wc9'], 'not found'), ([], 'no wonder card')):
            assert why in run('--apply', save, *cards, ok=False)['error'], cards
        assert 'slot was selected' in run('--apply', save, 'pokemon.wc9', game='scarlet', ok=False)['error']
        assert save.read_bytes() == orig, 'a refused card changed the save'
        print('ok   refusals')
    print('test_gift_cards: OK')


if __name__ == '__main__':
    main()

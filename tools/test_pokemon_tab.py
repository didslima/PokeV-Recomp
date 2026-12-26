"""The start screen's Pokémon page: runtime/ui/pokemon_data.h (what zaimport --pokemon answers, the edits sent back)
compiled and run, and how the page is wired (backup, lock, one job at a time). No .NET, SDL or ImGui needed."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

MON = dict(box=0, slot=3, fingerprint='ab12', species=25, form=0, name='Pikachu', nickname='Zé "P"\\', nicknamed=True, egg=False,
           level=20, gender=0, shiny=False, nature=1, statNature=1, ability=9, abilitySlot=0,
           abilities=[dict(slot=0, id=9), dict(slot=1, id=9), dict(slot=2, id=31)], ivs=[1, 2, 3, 4, 5, 6], evs=[0] * 6,
           stats=[50, 40, 30, 20, 10, 60], moves=[84, 98, 0, 0], heldItem=0, teraType=12, teraOriginal=12, teraEditable=True,
           ball=4, trainer='レッド', trainerId=1, maxNickname=12, locked=False, legal=False, issues=['a', 'b'],
           types=[12], legalMoves=[33, 84, 98], unknownOrigin=True, metLevel=54, metPlace='Área Zero')

CPP = r'''
#include "ui/pokemon_data.h"
#undef NDEBUG
#include <assert.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <iostream>
static std::string slurp(const char *p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static bool parses(const std::string &s) { pk::Json j; return pk::json_parse(s, j); }
int main(int, char **a) {
    pk::Json j;
    assert(pk::json_parse(slurp(a[1]), j));
    pk::Save s;
    assert(pk::read_save(j, s) && s.boxes == 32 && s.mons.size() == 1);
    const pk::Mon *m = s.at(0, 3);
    assert(m && !s.at(0, 4) && !s.at(-1, 3) && m->species == 25 && m->v.nickname == "Z\xC3\xA9 \"P\"\\" && !m->legal);
    assert(m->issues.size() == 2 && m->abilities[2] == 31 && m->v.ivs[5] == 6 && m->stats[0] == 50 && m->tera_editable);
    assert(m->unknown_origin && m->met_level == 54 && m->met_place == "\xC3\x81rea Zero");
    assert(m->types.size() == 1 && m->types[0] == 12 && !m->has_base_stats);
    assert(m->can_learn(98) && !m->can_learn(99));
    // optional baseStats parsing (when emitted by current zaimport)
    {
        pk::Json j2;
        assert(pk::json_parse(
            "{\"box\":-1,\"slot\":0,\"fingerprint\":\"ff00\",\"species\":25,\"form\":0,\"name\":\"Pikachu\",\"nickname\":\"Pikachu\","
            "\"nicknamed\":false,\"egg\":false,\"level\":50,\"gender\":0,\"shiny\":false,\"nature\":12,\"statNature\":12,"
            "\"ability\":9,\"abilitySlot\":0,\"abilities\":[],\"ivs\":[31,31,31,31,31,31],\"evs\":[101,53,3,0,0,0],"
            "\"stats\":[123,82,61,70,70,110],\"baseStats\":[35,55,40,50,50,90],\"moves\":[85,0,0,0],\"heldItem\":0,"
            "\"teraType\":12,\"teraOriginal\":12,\"teraEditable\":true,\"ball\":4,\"trainer\":\"Red\",\"trainerId\":1,"
            "\"maxNickname\":12,\"locked\":false,\"legal\":true,\"issues\":[],\"types\":[12],\"legalMoves\":[85]}", j2));
        pk::Mon m2;
        assert(pk::read_mon(j2, m2) && m2.has_base_stats);
        assert(m2.base_stats[0] == 35 && m2.base_stats[1] == 55 && m2.base_stats[2] == 40 &&
               m2.base_stats[3] == 50 && m2.base_stats[4] == 50 && m2.base_stats[5] == 90);
        // Non-multiple-of-4 existing EVs preserved on untouched edits
        pk::Values v2 = m2.v;
        v2.level = 51;
        assert(pk::edit_json(m2, v2).find("\"evs\"") == std::string::npos);
    }
    // searching: accents and case don't matter; the edited and the saved values both count
    assert(pk::fold("Flab\xC3\xA9" "b\xC3\xA9 \xC3\x89") == "flabebe e" && pk::fold("\xC3") == "\xC3" && pk::fold("\xC3\xB1\xC3\x91\xC3\xBC\xC3\x87") == "nnuc");
    {
        pk::Find f;
        assert(!f.on() && pk::found(f, *m, NULL, NULL));
        pk::Values e = m->v;
        pk::Mon ok = *m, egg = *m, legal = *m;
        e.shiny = true, e.nickname = "Bolt", ok.legal = legal.legal = true, egg.egg = true;
        f.text = "pika"; assert(f.on() && pk::found(f, *m, NULL, NULL) && !pk::found(f, egg, NULL, NULL));
        f.text = "ze"; assert(pk::found(f, *m, NULL, NULL));
        f.text = "bolt"; assert(!pk::found(f, *m, NULL, NULL) && pk::found(f, *m, &e, NULL));
        f = pk::Find(), f.shiny = true; assert(!pk::found(f, *m, NULL, NULL) && pk::found(f, *m, &e, NULL));
        f = pk::Find(), f.illegal = true;
        assert(pk::found(f, *m, NULL, NULL) && pk::found(f, *m, &e, &ok) && !pk::found(f, legal, NULL, NULL) && pk::found(f, legal, &e, m) && !pk::found(f, egg, NULL, NULL));
    }
    // the catalog: moves in alphabetical order, with their type and PP
    pk::Catalog c;
    std::string nat;
    for (int i = 0; i < 25; i++) nat += std::string(i ? "," : "") + "{\"id\":" + std::to_string(i) + ",\"name\":\"n\"}";
    assert(pk::json_parse("{\"ok\":true,\"moves\":[{\"id\":5,\"name\":\"Surf\",\"type\":10,\"pp\":15,\"category\":2},{\"id\":9,\"name\":\"Acid\",\"type\":3,\"pp\":30}],"
                          "\"items\":[{\"id\":1,\"name\":\"Orb\"}],\"natures\":[" + nat + "]}", j) && pk::read_catalog(j, c));
    assert(c.moves[0].id == 9 && c.moves[1].id == 5 && c.moves[1].type == 10 && c.moves[1].pp == 15 && c.moves[1].category == 2 && c.moves[0].category == -1 && c.items[0].type == -1);
    // natures: Modest 15 (+SpA -Atk), Adamant 3 (+Atk -SpA), Jolly 13 (+Spe -SpA), Bold 5 (+Def -Atk), Serious 12
    assert(pk::nature_label({15, "Modest"}) == "Modest (+SpA/-Atk)" && pk::nature_label({13, "Jolly"}) == "Jolly (+Spe/-SpA)");
    assert(pk::nature_label({12, "Serious"}) == "Serious" && pk::nature_up(12) == 0 && pk::nature_up(-1) == 0);
    {   // the list: by what goes up, then by what goes down, each in the game's order; the neutral ones last, all five
        std::vector<int> ids;
        for (const auto &n : pk::nature_choices(c.natures)) ids.push_back(n.id);
        for (size_t i = 1; i < ids.size(); i++) {
            const int a = pk::nature_up(ids[i - 1]), b = pk::nature_up(ids[i]);
            assert(!b || (a && (a < b || (a == b && pk::nature_down(ids[i - 1]) < pk::nature_down(ids[i])))));
        }
        assert(ids.size() == 25 && pk::nature_up(ids[0]) == 1 && pk::nature_down(ids[0]) == 2);
        assert(std::count(ids.begin(), ids.end(), 12) == 1 && std::count(ids.begin(), ids.end(), 0) == 1);
        // a mint keeps the nature by birth; a neutral one has none but Serious, so the Pokémon takes it itself
        assert(pk::nature_by_birth(3, 15) == 15 && pk::nature_by_birth(12, 15) == 15 && pk::nature_by_birth(0, 15) == 0 && pk::nature_by_birth(0, 0) == 0);
        const auto az = pk::by_name({{1, "Water"}, {2, "Bug"}, {3, "Fire"}});
        assert(az[0].id == 2 && az[1].id == 3 && az[2].id == 1);
    }
    assert(pk::nature_click(15, 3, true) == 12 && pk::nature_click(15, 1, false) == 12);  // (its own halves: neutral)
    assert(pk::nature_click(15, 1, true) == 3 && pk::nature_click(3, 3, true) == 15);     // (the other half: swapped)
    assert(pk::nature_click(15, 2, true) == 5 && pk::nature_click(12, 3, true) == 15 && pk::nature_click(12, 1, true) == 3);
    for (int n = 0; n < 25; n++)
        for (int st = 1; st < 6; st++) {
            int a = pk::nature_click(n, st, true), b = pk::nature_click(n, st, false);
            assert(a == 12 ? pk::nature_up(n) == st : pk::nature_up(a) == st && pk::nature_down(a) && pk::nature_down(a) != st);
            assert(b == 12 ? pk::nature_down(n) == st : pk::nature_down(b) == st && pk::nature_up(b) && pk::nature_up(b) != st);
        }
    int ev[6] = {0, 252, 252, 10, 0, 0}, full[6] = {252, 252, 252, 0, 0, 0};
    assert(pk::ev_cap(ev, 3) == 6 && pk::ev_cap(ev, 1) == 248 && pk::ev_cap(full, 4) == 0);
    ev[2] = 0;
    assert(pk::ev_cap(ev, 0) == 248 && pk::ev_cap(ev, 1) == 252);
    // Smogon EV slider (0..63 -> 0..252, step 4 EVs, max effective budget 127 units = 508 EVs, non-destructive on non-mult-of-4)
    assert(pk::ev_to_slider(-5) == 0 && pk::ev_to_slider(0) == 0 && pk::ev_to_slider(3) == 0 && pk::ev_to_slider(4) == 1);
    assert(pk::ev_to_slider(128) == 32 && pk::ev_to_slider(252) == 63 && pk::ev_to_slider(999) == 63);
    assert(pk::slider_to_ev(-1) == 0 && pk::slider_to_ev(0) == 0 && pk::slider_to_ev(1) == 4 && pk::slider_to_ev(32) == 128 && pk::slider_to_ev(63) == 252 && pk::slider_to_ev(99) == 252);
    {
        int s_ev[6] = {0, 0, 0, 0, 0, 0};
        assert(pk::ev_remaining_effective(s_ev) == 508 && pk::ev_is_valid(s_ev) && !pk::ev_has_non_multiple_of_4(s_ev));
        assert(pk::ev_apply_slider_step(s_ev, 0, 63) && s_ev[0] == 252 && pk::ev_remaining_effective(s_ev) == 256);
        assert(pk::ev_apply_slider_step(s_ev, 1, 63) && s_ev[1] == 252 && pk::ev_remaining_effective(s_ev) == 4);
        assert(pk::ev_apply_slider_step(s_ev, 5, 63) && s_ev[5] == 4 && pk::ev_total(s_ev) == 508 && pk::ev_remaining_effective(s_ev) == 0);
        // Budget exhausted at 127 units (508 EVs): cannot add any step to another stat
        assert(pk::ev_slider_max_step(s_ev, 2) == 0 && !pk::ev_apply_slider_step(s_ev, 2, 1) && s_ev[2] == 0);
        assert(pk::ev_is_valid(s_ev) && pk::ev_total(s_ev) == 508);
    }
    {
        // Existing non-multiple-of-4 EV values are never silently rounded when untouched or when editing other stats
        int nm4[6] = {101, 53, 3, 0, 0, 0};
        assert(pk::ev_has_non_multiple_of_4(nm4) && pk::ev_is_valid(nm4) && pk::ev_total(nm4) == 157);
        assert(!pk::ev_apply_slider_step(nm4, 0, pk::ev_to_slider(101)) && nm4[0] == 101);
        assert(pk::ev_apply_slider_step(nm4, 3, 10) && nm4[3] == 40 && nm4[0] == 101 && nm4[1] == 53 && nm4[2] == 3);
        assert(pk::ev_apply_slider_step(nm4, 0, 26) && nm4[0] == 104 && nm4[1] == 53 && nm4[2] == 3);
        // Near-budget non-multiple-of-4: total 507 cannot accept +4 on an empty stat (would be 511 > 510)
        int edge[6] = {252, 252, 3, 0, 0, 0};
        assert(pk::ev_slider_max_step(edge, 3) == 0 && !pk::ev_apply_slider_step(edge, 3, 1) && edge[3] == 0);
        assert(pk::ev_slider_max_step(edge, 2) == 1 && pk::ev_apply_slider_step(edge, 2, 1) && edge[2] == 4 && pk::ev_total(edge) == 508);
        // HP (stat 0) is unaffected by nature clicks
        assert(pk::nature_click(15, 0, true) == 15 && pk::nature_click(15, 0, false) == 15);
    }
    // every truncation of the answer is refused, never read past its end
    std::string t = slurp(a[1]);
    while (!t.empty() && t.back() != '}') t.pop_back();
    for (size_t n = 0; n < t.size(); n++) assert(!parses(t.substr(0, n)));
    for (const char *bad : {"", "{", "[1,]", "{\"a\"}", "{\"a\":1,}", "tru", "1 2", "\"\\x\"", "\"\\ud800\"", "[1 2]", "-", "\"a\nb\""}) assert(!parses(bad));
    assert(!parses(std::string(5000, '[')));  // (deep nesting: refused, not a stack overflow)
    assert(pk::json_parse("\"\\u00e9\\ud83d\\ude00\"", j) && j.str == "\xC3\xA9\xF0\x9F\x98\x80");
    assert(pk::json_parse(" {\"a\": [-1, 2.5e1, true, null]} ", j) && j["a"].items[0].i() == -1 && j["a"].items[1].i() == 25 && j["a"].items[2].b() && j["b"].i(7) == 7);
    // the edits, for Python to read back
    pk::Values v = m->v;
    std::cout << pk::edit_json(*m, v) << "\n";
    v.nickname = "\"\\\t\xC3\xA7", v.level = 50, v.shiny = true, v.evs[1] = 252, v.moves[2] = 85, v.item = 236, v.tera = 99, v.ball = 1, v.ability_slot = 2;
    std::cout << pk::edit_json(*m, v) << "\n";
    v = m->v, v.nature = 3;  // (another nature, the stats' one kept: said, or the helper would move both)
    std::cout << pk::edit_json(*m, v) << "\n";
    return 0;
}
'''


def test_data():
    cxx = os.environ.get('CXX') or shutil.which('clang++') or shutil.which('g++')
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / 't.cpp').write_text(CPP, encoding='utf-8')
        listing = dict(ok=True, game='violet', boxes=32, slotsPerBox=30, boxNames=[f'Box {i}' for i in range(32)], pokemon=[MON])
        (td / 'list.json').write_text(json.dumps(listing, ensure_ascii=False) + '\n', encoding='utf-8')
        exe = td / ('t.exe' if os.name == 'nt' else 't')
        subprocess.run([cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', f'-I{ROOT / "runtime"}', str(td / 't.cpp'), '-o', str(exe)], check=True)
        out = subprocess.run([str(exe), str(td / 'list.json')], check=True, capture_output=True).stdout.decode('utf-8')
        none, many, nature = [json.loads(line) for line in out.splitlines()]
    at = dict(box=0, slot=3, fingerprint='ab12')
    assert none == dict(at, set={})
    assert many == dict(at, set=dict(nickname='"\\\tç', level=50, shiny=True, evs=[0, 252, 0, 0, 0, 0], moves=[84, 98, 85, 0],
                                     heldItem=236, teraType=99, ball=1, abilitySlot=2))
    assert nature == dict(at, set=dict(nature=3, statNature=1))
    # every name the page sends is one the helper knows
    engine = (ROOT / 'tools/zaimport/PokemonEditEngine.cs').read_text(encoding='utf-8')
    edit_set = engine[engine.index('class EditSet'):engine.index('class Edit\n')]
    for k in [*many['set'], *nature['set'], 'ivs']: assert f' {k[0].upper()}{k[1:]} {{ get;' in edit_set, k
    print('ok   pokemon_data.h: answers read, edits written')


def test_wiring():
    tab = (ROOT / 'runtime/ui/pokemon_tab.h').read_text(encoding='utf-8')
    run = tab[tab.index('static void *pk_thread'):tab.index('static bool pk_start')]
    steps = ['save_lock_edit(', 'SAVE_LOCK_BUSY', 'cheat_backup_save(', '"--apply"', 'save_lock_release(']
    assert sorted(steps, key=run.index) == steps, 'lock, backup, write, unlock: in that order'
    ui = (ROOT / 'runtime/ui/launcher.mm').read_text(encoding='utf-8')
    assert 'pokemon_page(dl, bar);' in ui and ui.index('#include "pokemon_tab.h"') > ui.index('static uint64_t party_icon(')
    # Redesigned native PokemonWorkflow: lock -> backup -> --apply (and never kills Apply mid-write)
    pwf = (ROOT / 'runtime/ui/launcher/app/pokemon_workflow.cpp').read_text(encoding='utf-8')
    apply_sec = pwf[pwf.index('if (kind == PokemonJobKind::Apply)'):pwf.index('void PokemonWorkflow::poll()')]
    assert 'deps_.create_backup' in apply_sec and '"--apply"' in apply_sec and 'deps_.with_save_edit_lock' in apply_sec
    pview = (ROOT / 'runtime/ui/launcher/views/pokemon_view.cpp').read_text(encoding='utf-8')
    assert '##pk_save' in pview and '##pk_undo' in pview and '##pk_f_shiny' in pview and '##pk_f_illegal' in pview
    print('ok   the page (legacy & redesigned): locked and backed up before it writes')


def test_ids():
    # two controls with one ImGui id: neither works right, and ImGui puts a red message over the page (the HP EVs' field
    # and the "Clear" button were both ##ev0)
    tab = (ROOT / 'runtime/ui/pokemon_tab.h').read_text(encoding='utf-8')
    editor = tab[tab.index('static void pk_editor('):tab.index('static void pokemon_page(')]
    ids = re.findall(r'(?:button|toggle|pk_text|pk_number|BeginChild)\("(##\w+)"', editor)
    ids += re.findall(r'pk_pick\(dl, "(\w+)"', editor)
    for fmt in re.findall(r'snprintf\(id, sizeof id, "([^"]*%d)"', editor): ids += [fmt % k for k in range(6)]
    assert len(ids) > 25 and '##ev0' in ids, 'the ids are found'
    page = tab[tab.index('static void pokemon_page('):]
    ids += re.findall(r'(?:button|pk_chip|pk_text)\((?:dl, )?"(##\w+)"', page) + re.findall(r'pk_pick\(dl, "(\w+)"', page)
    assert '##find_shiny' in ids and '##box_prev' in ids
    twice = {i for i in ids if ids.count(i) > 1}
    assert not twice, f'ids used twice: {twice}'
    print('ok   the page: every control has an id of its own')


if __name__ == '__main__':
    test_data()
    test_wiring()
    test_ids()
    print('test_pokemon_tab: OK')

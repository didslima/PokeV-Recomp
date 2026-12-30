// tools/test_sv_save_edit.py: the start screen's two save editors as they are (CheatWorkflow and PokemonWorkflow, through
// edit_save_in_place, save_lock.c and sv_opposite_save.c), on saves on the disk. Only the helper program is made up here: it
// does to the file what zaimport does, which is to put a changed save in its place.
#include "launcher/app/cheat_workflow.h"
#include "launcher/app/notifications.h"
#include "launcher/app/pokemon_workflow.h"
#include "launcher/infra/job_runner.h"
#include "launcher/infra/save_edit.h"
#include "save_lock.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
namespace fs = std::filesystem;
using namespace launcher;

extern "C" {
void t_slot(const char *s);
void t_edited(const char *root);
void t_trainer(uint32_t id);
void t_write(const char *path, int number, bool caught);
void t_capture(const char *dir, int number);
bool t_caught_after_start(const char *dir);
void log_err(const char *, ...) {}
}

namespace launcher { std::string sanitize_zaimport_error(const std::string &s) { return s; } }  // (zaimport_client.cpp's: it starts processes)

static std::string bytes(const std::string &p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

struct Helper final : IZaImportClient {
    int number = 5000, checks = 0, writes = 0;
    bool caught = true, fail = false, strange = false;  // strange: it wrote the save, and what it says can't be read
    uint32_t swap = 0;  // another program puts another adventure's save there meanwhile
    std::string busy_root;
    bool available() const override { return true; }
    int write(const std::string &main_path) {
        // a game started now must be refused, or wait: the save is locked for as long as it is being changed
        SaveLock l;
        assert(save_lock_edit(busy_root.c_str(), &l) == SAVE_LOCK_BUSY);
        if (fail) return 1;
        if (swap) t_trainer(swap);
        t_write((main_path + ".tmp").c_str(), ++number, caught), fs::rename(main_path + ".tmp", main_path), writes++;
        if (swap) t_trainer(0xabcd1234);
        return 0;
    }
    ZaImportCallResult query_cheat(const std::string &, const std::string &, const std::string &, const std::string &) override {
        return {0, "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0", ""};
    }
    ZaImportCallResult mutate_cheats(const std::string &main_path, const std::string &, const std::vector<std::pair<std::string, int>> &,
                                     const std::string &, const std::string &) override {
        return write(main_path) ? ZaImportCallResult{1, "error: refused", ""} : ZaImportCallResult{0, "applied: ok", ""};
    }
    ZaImportCallResult run_pokemon(const std::vector<std::string> &args, const std::string &) override {
        auto has = [&](const char *f) { for (auto &a : args) if (a == f) return true; return false; };
        if (has("--catalog")) {
            std::string nats;
            for (int i = 0; i < 25; i++) nats += (i ? "," : "") + std::string("{\"id\":") + std::to_string(i) + ",\"name\":\"N\"}";
            return {0, "", "{\"ok\":true,\"species\":[{\"id\":906,\"name\":\"S\"}],\"moves\":[{\"id\":33,\"name\":\"T\",\"type\":0,\"category\":1,\"pp\":35}],"
                           "\"items\":[{\"id\":0,\"name\":\"None\"}],\"abilities\":[{\"id\":65,\"name\":\"O\"}],\"natures\":[" + nats +
                           "],\"types\":[{\"id\":11,\"name\":\"G\"}],\"balls\":[{\"id\":4,\"name\":\"P\"}]}"};
        }
        const std::string mons = "\"pokemon\":[{\"box\":-1,\"slot\":0,\"species\":906,\"form\":0,\"gender\":0,\"maxNickname\":12,\"fingerprint\":\"f\","
            "\"name\":\"S\",\"trainer\":\"A\",\"egg\":false,\"locked\":false,\"legal\":true,\"teraEditable\":true,\"abilities\":[{\"slot\":0,\"id\":65},"
            "{\"slot\":1,\"id\":65},{\"slot\":2,\"id\":65}],\"issues\":[],\"legalMoves\":[33],\"types\":[11],\"nickname\":\"S\",\"level\":10,\"nature\":0,"
            "\"statNature\":0,\"abilitySlot\":0,\"heldItem\":0,\"teraType\":11,\"ball\":4,\"shiny\":false,\"ivs\":[10,10,10,10,10,10],"
            "\"evs\":[0,0,0,0,0,0],\"moves\":[33,0,0,0],\"stats\":[30,20,18,16,16,22]}]}";
        if (has("--list")) return {0, "", "{\"ok\":true,\"boxes\":1,\"slotsPerBox\":30,\"boxNames\":[\"B\"]," + mons};
        if (has("--check")) checks++;
        else if (write(args[1])) return {1, "", "{\"ok\":false,\"error\":\"refused\"}"};
        else if (strange) return {0, "", "{broken"};
        return {0, "", "{\"ok\":true," + mons};
    }
};

struct StartScreen {  // as launcher.mm sets the two up (tools/test_sv_save_edit.py holds it to that)
    JobRunner jobs;
    NotificationCenter toasts;
    Helper helper;
    std::string root, backup;
    uint64_t clock = 0;
    std::unique_ptr<CheatWorkflow> cheats;
    std::unique_ptr<PokemonWorkflow> pokemon;
    std::string dir() const { return root + "/save_0"; }
    std::string main() const { return dir() + "/main"; }

    explicit StartScreen(const std::string &r) : root(r) {
        helper.busy_root = root;
        fs::create_directories(dir());
        auto back_up = [this](GameSlot, std::string &out) {
            static int n;
            out = backup = root + "/backup-" + std::to_string(n++);
            fs::copy(dir(), out);
            return true;
        };
        CheatWorkflowDeps c;
        c.resolve_save_root = [this](GameSlot) { return root; };
        c.file_exists = [](const std::string &p) { return fs::is_regular_file(p); };
        c.with_save_edit_lock = edit_save_in_place;
        c.create_backup = back_up;
        cheats = std::make_unique<CheatWorkflow>(jobs, helper, toasts, std::move(c));
        PokemonWorkflowDeps p;
        p.resolve_save_root = [this](GameSlot) { return root; };
        p.save_key = [this](GameSlot) { std::string b = bytes(main()); return b.empty() ? b : std::to_string(std::hash<std::string>()(b)); };
        p.ui_lang_code = [] { return std::string("en"); };
        p.now_ms = [this] { return clock; };
        p.localized_stat_name = [](int) { return std::string("s"); };
        p.with_save_edit_lock = edit_save_in_place;
        p.create_backup = back_up;
        pokemon = std::make_unique<PokemonWorkflow>(jobs, helper, toasts, std::move(p));
    }
    void turn() { clock += 10000, pokemon->poll(), jobs.wait(PokemonWorkflow::kJobKey), pokemon->poll(), jobs.wait(PokemonWorkflow::kJobKey), pokemon->poll(); }
    bool edit(bool with_pokemon) {  // from the click to the file
        t_edited(root.c_str());
        bool ok = edit_(with_pokemon);
        return t_edited(nullptr), ok;
    }
    bool edit_(bool with_pokemon) {
        if (!with_pokemon) {
            if (!cheats->apply_cheats(GameSlot::Violet, {{"rare_candy", 10}})) return false;
            jobs.wait(CheatWorkflow::kApplyJobKey);
            return !cheats->snapshot().last_failed[slot_index(GameSlot::Violet)];
        }
        turn(), pokemon->retry_load(), turn();
        const pk::Mon *m = pokemon->state().save.at(-1, 0);
        assert(pokemon->state().loaded && m);
        pk::Values v = m->v;
        v.level = 50;
        pokemon->set_edit({-1, 0}, v), turn();
        assert(pokemon->apply_edits()), jobs.wait(PokemonWorkflow::kJobKey), pokemon->poll();
        bool ok = !pokemon->state().status_error && pokemon->state().error.empty();
        return pokemon->undo_all(), ok;
    }
    bool known() const { return t_caught_after_start(dir().c_str()); }
    std::string list() const { return bytes(dir() + "/opposite_legendary.txt"); }
};

int main(int, char **argv) {
    const std::string base = argv[1];
    int n = 0;
    for (const char *slot : {"scarlet", "violet"}) for (bool mons : {false, true}) {
        t_slot(slot);
        StartScreen s(base + "/" + std::to_string(n++));
        // caught and saved, the game closed, the save edited: caught, and after more edits; the backup is of before, whole
        t_capture(s.dir().c_str(), 1);
        const std::string before = bytes(s.main()), list = s.list();
        assert(s.known() && s.edit(mons) && s.helper.writes == 1 && bytes(s.main()) != before && s.known());
        assert(bytes(s.backup + "/main") == before && bytes(s.backup + "/opposite_legendary.txt") == list);
        assert(s.edit(mons) && s.edit(!mons) && s.helper.writes == 3 && s.known());
        assert(s.helper.checks > 0);  // (the editor's checks write nothing)
        // ... the backup put back (its folder, as a restore does): caught there too, and once edited again
        fs::remove_all(s.dir()), fs::copy(s.backup, s.dir()), assert(s.known() && s.edit(mons) && s.known());
        // ... a backup of before the capture: not caught, nor by an edit
        fs::remove_all(s.dir()), fs::create_directories(s.dir()), t_write(s.main().c_str(), 1, false);
        assert(!s.known() && s.edit(mons) && !s.known() && s.list().empty());
        // never marked, though it has such a Pokémon: an edit doesn't mark it
        t_write(s.main().c_str(), 40, true), assert(!s.known() && s.edit(mons) && !s.known() && s.list().empty());
        // the list is there, of another save than the one that is edited: not that one's, and the first is still known
        t_capture(s.dir().c_str(), 50);
        const std::string marked = bytes(s.main()), its = s.list();
        t_write(s.main().c_str(), 60, true), assert(s.edit(mons) && !s.known() && s.list() == its);
        std::ofstream(s.main(), std::ios::binary) << marked, assert(s.known());
        // the edit is refused by the helper: all as it was
        s.helper.fail = true, assert(!s.edit(mons) && bytes(s.main()) == marked && s.list() == its && s.known()), s.helper.fail = false;
        // the save was written, the answer can't be read: it is the edited save all the same
        if (mons) s.helper.strange = true, assert(!s.edit(true) && bytes(s.main()) != marked && s.known()), s.helper.strange = false;
        // another adventure's save came there meanwhile: it gets nothing
        s.helper.swap = 0x777, s.edit(mons), assert(!s.known()), s.helper.swap = 0;
        // a game runs on the save: nothing is changed
        t_capture(s.dir().c_str(), 70);
        const std::string now = bytes(s.main());
        assert(save_lock_game(s.root.c_str(), 0) == SAVE_LOCK_OK && !s.edit(mons) && bytes(s.main()) == now && s.known()), save_lock_game_release();
        // the other game's folder has nothing of this one's
        StartScreen other(base + "/" + std::to_string(n++));
        t_write(other.main().c_str(), 80, true), assert(s.edit(mons) && other.edit(mons) && s.known() && !other.known() && other.list().empty());
    }
    std::puts("test_sv_save_edit: OK");
}

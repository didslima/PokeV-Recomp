"""runtime/save_lock.c: a game holds its save folder shared, an editor needs it exclusively, and the lock goes away with
its process even when that is killed. Also: every place of the start screen that rewrites a save asks for it."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent


class Proc:
    def __init__(self, exe, *args):
        self.p = subprocess.Popen([str(exe), *map(str, args)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def said(self): return self.p.stdout.readline().strip()

    def end(self, kill=False):
        if kill: self.p.kill()
        else: self.p.stdin.close()
        self.p.wait(timeout=20)
        self.p.stdout.close()


def test_lock():
    cc = os.environ.get('CC') or shutil.which('clang') or shutil.which('gcc') or 'cc'
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        exe = td / ('t.exe' if os.name == 'nt' else 't')
        subprocess.run([cc, '-std=gnu11', '-Wall', '-Werror', f'-I{ROOT / "runtime"}', str(ROOT / 'runtime/save_lock.c'),
                        str(ROOT / 'tools/test_edit_lock.c'), '-o', str(exe)], check=True)
        a, b = td / 'save', td / 'save' / 'scarlet'
        b.mkdir(parents=True)

        def once(*args):
            p = Proc(exe, *args)
            r = p.said()
            p.end()
            return r

        assert once('edit', a) == 'ok'
        assert once('edit', a) == 'ok', 'a leftover .lock file must not count'
        g1, g2 = Proc(exe, 'game', a), Proc(exe, 'game', a)
        assert g1.said() == 'ok' and g2.said() == 'ok', 'two copies of the game share a save folder'
        assert once('edit', a) == 'busy'
        assert once('edit', b) == 'ok', 'Scarlet is not locked by Violet'
        g1.end()
        assert once('edit', a) == 'busy', 'the second copy still runs'
        g2.end(kill=True)
        assert once('edit', a) == 'ok', 'a killed game must not leave the save locked'
        e = Proc(exe, 'edit', a)
        assert e.said() == 'ok'
        assert once('edit', a) == 'busy' and once('game', a) == 'busy'
        g = Proc(exe, 'game', a, 10000)  # (starts during an edit: waits for it)
        time.sleep(0.3)
        e.end()
        assert g.said() == 'ok'
        g.end()
        m = Proc(exe, 'move', a, b)
        assert m.said() == 'ok'
        assert once('edit', a) == 'ok' and once('edit', b) == 'busy'
        m.end()
        # F1 -> Quit to Start Screen -> Play again: save_lock_game_release() unlocks the save while the launcher stays
        # alive, and a subsequent boot genuinely re-acquires the OS lock (both same-process and cross-process).
        rel = Proc(exe, 'release', a, b)
        assert rel.said() == 'ok busy', 'game lock must block editor before teardown'
        assert once('edit', a) == 'busy'
        rel.p.stdin.write('\n')
        rel.p.stdin.flush()
        assert rel.said() == 'ok', 'same-process editor must unlock immediately after save_lock_game_release()'
        assert once('edit', a) == 'ok', 'cross-process editor must also unlock after save_lock_game_release()'
        # Second boot on same root (a) must genuinely re-acquire the OS lock
        rel.p.stdin.write('\n')
        rel.p.stdin.flush()
        assert rel.said() == 'ok busy', 're-acquired game lock must block same-process editor again'
        assert once('edit', a) == 'busy', 're-acquired game lock must block cross-process editor again'
        # Release and boot second slot (b) -> a is free, b is locked
        rel.p.stdin.write('\n')
        rel.p.stdin.flush()
        assert rel.said() == 'ok'
        assert once('edit', a) == 'ok' and once('edit', b) == 'busy'
        rel.end()
        assert once('edit', b) == 'ok'
        assert once('edit', td / 'missing') == 'none'
    print('ok   save_lock between processes')


def test_wiring():
    ui = (ROOT / 'runtime/ui/launcher.mm').read_text(encoding='utf-8')

    def body(start):
        i = ui.index(start)
        return ui[i:ui.index('\n}\n', i)]
    for fn, first_change in (('static void import_save() {', 'plat_remove_tree('),
                             ('static void save_restore(', 'save_set_aside('),
                             ('static bool cheats_apply(', 'cheat_backup_save(')):
        b = body(fn)
        assert 'SaveEditGuard guard(' in b and 'guard.busy()' in b, fn
        assert b.index('guard.busy()') < b.index(first_change), f'{fn}: changes the save before asking for the lock'
    main = (ROOT / 'runtime/main.c').read_text(encoding='utf-8')
    assert main.index('fs_set_save_root(game_identity_save_root') < main.index('save_lock_game(') < main.index('loader_load(exefs)')
    td_start = main.index('static void teardown(')
    td_body = main[td_start:main.index('\n}\n', td_start)]
    assert 'save_lock_game_release();' in td_body, 'teardown() must release the game save lock on F1 -> Quit to Start Screen'
    assert td_body.index('kernel_stop_threads(') < td_body.index('__start_resets') < td_body.index('save_lock_game_release();')
    assert 'teardown(kind == RT_REBOOT_TITLE);' in main, 'only RT_REBOOT_TITLE should release the game save lock'

    # Redesigned native workflows must also acquire the exclusive save edit lock before mutating saves.
    save_wf = (ROOT / 'runtime/ui/launcher/app/save_workflow.cpp').read_text(encoding='utf-8')
    assert 'ScopedEditLock lock(' in save_wf, 'SaveWorkflow must hold ScopedEditLock'
    rest_fn = save_wf[save_wf.index('SaveWorkflow::start_restore('):]
    assert rest_fn.index('ScopedEditLock lock(') < rest_fn.index('fs::weakly_canonical'), \
        'SaveWorkflow::start_restore must acquire ScopedEditLock before validating/copying'
    cheat_wf = (ROOT / 'runtime/ui/launcher/app/cheat_workflow.cpp').read_text(encoding='utf-8')
    assert 'deps_.with_save_edit_lock' in cheat_wf, 'CheatWorkflow must acquire save edit lock'
    pk_wf = (ROOT / 'runtime/ui/launcher/app/pokemon_workflow.cpp').read_text(encoding='utf-8')
    assert 'deps_.with_save_edit_lock' in pk_wf, 'PokemonWorkflow must acquire save edit lock'
    print('ok   every save rewrite of the start screen (legacy & redesigned workflows) asks for the lock')


if __name__ == '__main__':
    test_lock()
    test_wiring()
    print('test_edit_lock: OK')

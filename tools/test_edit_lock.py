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
    print('ok   every save rewrite of the start screen asks for the lock')


if __name__ == '__main__':
    test_lock()
    test_wiring()
    print('test_edit_lock: OK')

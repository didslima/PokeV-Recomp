#!/usr/bin/env python3
"""The start screen's save editors, and what is known of a save beside the game's own data (runtime/hle/sv_opposite_save.c: that the
other game's legendary was caught in it). An edited save has another hash, by which it is known: test_sv_save_edit.cpp runs
both editors' own code on saves made by the test. Linux. usage: python tools/test_sv_save_edit.py"""
import os, re, shutil, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RT, UI = ROOT / 'runtime', ROOT / 'runtime/ui'


def test_editors():
    flags = ['-D_GNU_SOURCE', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG', *os.environ.get('TEST_CFLAGS', '').split()]
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        # (the module's own "../hle.h" and "../rt.h", as test_sv_opposite_save.py has them)
        (td / 'hle').mkdir()
        for f in ('sv_opposite_save.c', 'sv_opposite_save.h', 'sv_save_format.h'): shutil.copy(RT / 'hle' / f, td / 'hle')
        (td / 'rt.h').write_text('#pragma once\n#include <stdint.h>\nvoid rt_log(const char *fmt, ...);\n#define LOG(...) rt_log(__VA_ARGS__)\n')
        shutil.copy(RT / 'save_lock.h', td)
        (td / 'hle.h').write_text('#pragma once\n#define RT_ON_RESET(fn) void fn(void); void fn(void)\n')
        objs = []
        for src, inc in ((ROOT / 'tools/test_sv_save_edit.c', td), (td / 'hle/sv_opposite_save.c', td), (RT / 'save_lock.c', RT)):
            objs.append(str(td / (src.stem + '.c.o')))
            subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu11', *flags, '-Wno-unused-function', '-I', str(inc), '-c', str(src), '-o', objs[-1]], check=True)
        cpp = [ROOT / 'tools/test_sv_save_edit.cpp', *(UI / 'launcher' / f for f in (
            'app/cheat_workflow.cpp', 'app/pokemon_workflow.cpp', 'app/notifications.cpp', 'domain/cheats_model.cpp',
            'infra/job_runner.cpp', 'infra/save_edit.cpp'))]
        exe = td / 'test'
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-pthread', *flags, '-I', str(UI), '-I', str(RT),
                        *map(str, cpp), *objs, '-o', str(exe)], check=True)
        subprocess.run([str(exe), str(td / 'saves')], check=True)


def test_wiring():
    """Every place of the start screen that has the helper write a save does it with the record carried over."""
    ui = (UI / 'launcher.mm').read_text(encoding='utf-8')
    tab = (UI / 'pokemon_tab.h').read_text(encoding='utf-8')
    for deps in ('cdeps', 'pdeps'):
        i = ui.index(f'{deps}.with_save_edit_lock = ')
        assert 'return launcher::edit_save_in_place(save_root, out_busy, body);' in ui[i:ui.index('};', i)], deps
    # the old start screen's two: carried from before the helper is started, and the lock is still held when it is written down
    i = ui.index('static bool cheats_apply(')
    fn = ui[i:ui.index('\n}\n', i)]
    assert fn.index('SaveEditGuard guard(') < fn.index('SaveRecordCarry carry(') < fn.index('plat_spawn(')
    carry = 'std::unique_ptr<launcher::SaveRecordCarry> carry(j.kind == PKJ_APPLY ? new launcher::SaveRecordCarry(sr + "/save_0") : nullptr);'
    end = tab.index('        } else if (go) j.error', tab.index(carry))  # (the block it lives in)
    assert end < tab.index('save_lock_release(&l);')
    assert tab.index('save_lock_edit(') < tab.index(carry) < tab.index('j.ok = pk_run(sr, {"--save", main_path, "--game", j.slot, "--lang", j.lang, j.kind')
    # nobody else: a new one belongs in the list above
    writers = {f.relative_to(UI).as_posix() for f in UI.rglob('*') if f.suffix in ('.mm', '.cpp', '.h')
               and re.search(r'"--(apply|remove)"', f.read_text(encoding='utf-8'))}
    assert writers == {'launcher.mm', 'pokemon_tab.h', 'launcher/app/pokemon_workflow.cpp', 'launcher/infra/zaimport_client.cpp'}, writers


if __name__ == '__main__':
    test_editors()
    test_wiring()

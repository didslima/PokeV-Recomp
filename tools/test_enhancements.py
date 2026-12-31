#!/usr/bin/env python3
"""The Enhancements page's choice reaches the game: gameplay_profiles.ini -> the runtime's switches (tools/test_enhancements.cpp),
which are the ones the runtime asks about, and boot() reads them before the game's code runs. No game files needed.

    python3 tools/test_enhancements.py
"""
import os, re, shlex, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
read = lambda p: (ROOT / p).read_text(encoding='utf-8')

# every switch of the page is one the runtime asks about, and the other way round
page = set(re.findall(r'"(LARECOMP_\w+)"', read('runtime/ui/launcher/domain/enhancements.cpp')))
asked = set(re.findall(r'\b(?:rt_enhancement_on|on)\("(LARECOMP_\w+)"\)', read('runtime/hle/sv_cross_version.c') + read('runtime/hle/sv_opposite_legendary.c') + read('runtime/hle/sv_starter_raids.c') + read('runtime/hle/sv_hisui_forms.c')))
asked |= set(re.findall(r'"(LARECOMP_\w+)"', read('runtime/hle/sv_encounters_list.c')))
assert page == asked and len(page) == 10, page ^ asked
boot = read('runtime/main.c').split('static void boot(')[1]
assert 0 < boot.index('rt_enhancements_load(gid->slot)') < boot.index('gamelib_load(')

cc, cxx = shlex.split(os.environ.get('CC', 'clang')), shlex.split(os.environ.get('CXX', 'clang++'))
with tempfile.TemporaryDirectory(prefix='enhancements-') as tmp:
    exe, obj, data = os.path.join(tmp, 'test.exe'), os.path.join(tmp, 'c.o'), os.path.join(tmp, 'data')
    os.mkdir(data)
    flags = ['-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG', *shlex.split(os.environ.get('TEST_CFLAGS', ''))]
    subprocess.run([*cc, '-std=gnu11', *flags, '-c', 'runtime/hle/enhancements.c', '-o', obj], cwd=ROOT, check=True)
    subprocess.run([*cxx, '-std=c++17', *flags, 'tools/test_enhancements.cpp', 'runtime/ui/launcher/domain/enhancements.cpp',
                    'runtime/ui/launcher/domain/gameplay_profile.cpp', obj, '-o', exe], cwd=ROOT, check=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
    subprocess.run([exe, data], check=True, env=env, timeout=30)

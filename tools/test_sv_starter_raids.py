#!/usr/bin/env python3
"""runtime/hle/sv_starter_raids.c, on saves made by the test (test_sv_starter_raids.c): the event's tables, the save's own event
kept and back, and a save left alone when anything is wrong. No game data. Linux.
usage: python tools/test_sv_starter_raids.py"""
import os, shutil, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HLE = os.path.join(HERE, '..', 'runtime', 'hle')
with tempfile.TemporaryDirectory() as tmp:
    os.makedirs(os.path.join(tmp, 'hle'))
    for f in ('sv_starter_raids.c', 'sv_save_format.h', 'enhancements.h', 'sv_tera_raid_shiny.h'): shutil.copy(os.path.join(HLE, f), os.path.join(tmp, 'hle', f))
    open(os.path.join(tmp, 'rt.h'), 'w').write('#pragma once\n#include <stdint.h>\nextern uint64_t g_program_id;\nvoid rt_log(const char *fmt, ...);\n#define LOG(...) rt_log(__VA_ARGS__)\n')
    open(os.path.join(tmp, 'hle.h'), 'w').write('#pragma once\n#include <stdint.h>\n')
    exe = os.path.join(tmp, 'test')
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu11', '-D_GNU_SOURCE', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG', '-I', tmp,
                    os.path.join(HERE, 'test_sv_starter_raids.c'), os.path.join(tmp, 'hle', 'sv_starter_raids.c'), '-o', exe,
                    *os.environ.get('TEST_CFLAGS', '').split()], check=True)
    subprocess.run([exe], check=True, cwd=tmp)

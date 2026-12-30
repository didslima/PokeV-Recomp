#!/usr/bin/env python3
"""runtime/hle/sv_opposite_save.c, on saves made by the test: whose the list is, when it is written, and what is left of it when
something goes wrong (test_sv_opposite_save.c). No game data. Linux: it stops processes half-way and fills files up.
usage: python tools/test_sv_opposite_save.py"""
import os, shutil, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HLE = os.path.join(HERE, '..', 'runtime', 'hle')
with tempfile.TemporaryDirectory() as tmp:
    os.makedirs(os.path.join(tmp, 'hle'))
    for f in ('sv_opposite_save.c', 'sv_opposite_save.h', 'sv_save_format.h'): shutil.copy(os.path.join(HLE, f), os.path.join(tmp, 'hle', f))
    open(os.path.join(tmp, 'rt.h'), 'w').write('#pragma once\n#include <stdint.h>\nvoid rt_log(const char *fmt, ...);\n#define LOG(...) rt_log(__VA_ARGS__)\n')
    open(os.path.join(tmp, 'hle.h'), 'w').write('#pragma once\n#define RT_ON_RESET(fn) void fn(void); void fn(void)\n')
    exe = os.path.join(tmp, 'test')
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu11', '-D_GNU_SOURCE', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG', '-I', tmp,
                    os.path.join(HERE, 'test_sv_opposite_save.c'), os.path.join(tmp, 'hle', 'sv_opposite_save.c'), '-o', exe, '-lpthread',
                    *os.environ.get('TEST_CFLAGS', '').split()], check=True)
    subprocess.run([exe], check=True, cwd=tmp)

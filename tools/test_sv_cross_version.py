#!/usr/bin/env python3
"""runtime/hle/sv_cross_version.c on fake Lua structures, with the host's C compiler, through the hook it is called from
(sv_move_arrival.c): who is told the other game's version, that nobody else is, and the other game's person let in and moved aside.

    python3 tools/test_sv_cross_version.py
"""
import os, shutil, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HLE = os.path.join(HERE, '..', 'runtime', 'hle')

RT_H = r'''#pragma once
#include <stdint.h>
#include <stdbool.h>
void rt_log(const char *fmt, ...);
#define LOG(...) rt_log(__VA_ARGS__)
'''
HLE_H = '''#pragma once
#define RT_ON_RESET(fn) void fn(void); void fn(void)
'''


def main():
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, 'hle'))
        for f in ('sv_cross_version.c', 'sv_move_arrival.c', 'enhancements.c', 'enhancements.h'):
            shutil.copy(os.path.join(HLE, f), os.path.join(tmp, 'hle', f))
        open(os.path.join(tmp, 'rt.h'), 'w').write(RT_H)
        open(os.path.join(tmp, 'hle.h'), 'w').write(HLE_H)
        exe = os.path.join(tmp, 'test')
        subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu11', '-D_GNU_SOURCE', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG', '-I', tmp,
                        os.path.join(HERE, 'test_sv_cross_version.c'), os.path.join(tmp, 'hle', 'sv_cross_version.c'),
                        os.path.join(tmp, 'hle', 'sv_move_arrival.c'), os.path.join(tmp, 'hle', 'enhancements.c'), '-o', exe, '-lpthread', *os.environ.get('TEST_CFLAGS', '').split()], check=True)
        env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
        subprocess.run([exe], check=True, env=env)


if __name__ == '__main__':
    main()

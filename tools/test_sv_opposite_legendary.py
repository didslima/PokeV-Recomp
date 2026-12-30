#!/usr/bin/env python3
"""runtime/hle/sv_opposite_legendary.c on fake Lua structures, with the host's C compiler: when the scene's species is
changed, when the scene is opened again, who hears another state or version, and that nothing is while it is off, before
this game's own is caught, or where anything isn't as expected.

    python3 tools/test_sv_opposite_legendary.py
"""
import os, re, shutil, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HLE = os.path.join(HERE, '..', 'runtime', 'hle')

RT_H = r'''#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
void rt_log(const char *fmt, ...);
#define LOG(...) rt_log(__VA_ARGS__)
'''
HLE_H = '''#pragma once
#define RT_ON_RESET(fn) void fn(void); void fn(void)
'''


def scene(low):  # (a stand-in for the game's file: its size and where the species are, nothing else of it)
    d = bytearray((i * 7 + 3) & 0xFF for i in range(5644))
    d[152:154] = d[2094:2096] = bytes((low, 3))
    return bytes(d)


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data: h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def main():
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, 'hle'))
        src = open(os.path.join(HLE, 'sv_opposite_legendary.c'), encoding='utf-8').read()
        src, n = re.subn(r'SCENE_FNV\[2\] = \{[^}]*\}', 'SCENE_FNV[2] = {%#xull, %#xull}' % (fnv(scene(0xE6)), fnv(scene(0xE7))), src)
        assert n == 1
        open(os.path.join(tmp, 'hle', 'sv_opposite_legendary.c'), 'w', encoding='utf-8').write(src)
        for f in ('sv_cross_version.c', 'sv_move_arrival.c', 'enhancements.c', 'enhancements.h', 'sv_opposite_legendary.h'): shutil.copy(os.path.join(HLE, f), os.path.join(tmp, 'hle', f))
        open(os.path.join(tmp, 'rt.h'), 'w').write(RT_H)
        open(os.path.join(tmp, 'hle.h'), 'w').write(HLE_H)
        exe = os.path.join(tmp, 'test')
        subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu11', '-D_GNU_SOURCE', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-UNDEBUG', '-I', tmp,
                        os.path.join(HERE, 'test_sv_opposite_legendary.c'),
                        *(os.path.join(tmp, 'hle', f) for f in ('sv_opposite_legendary.c', 'sv_cross_version.c', 'sv_move_arrival.c', 'enhancements.c')),
                        '-o', exe, '-lpthread', *os.environ.get('TEST_CFLAGS', '').split()], check=True)
        env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
        subprocess.run([exe], check=True, env=env, cwd=tmp)


if __name__ == '__main__':
    main()

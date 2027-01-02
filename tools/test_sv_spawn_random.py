#!/usr/bin/env python3
"""Builds and runs tools/test_sv_spawn_random.c (CI): the randomizer of wild Pokémon (runtime/hle/sv_spawn_random.c) on
made-up rows, and checks that the game still calls it. No game files. CC defaults to clang (as the build).
    python3 tools/test_sv_spawn_random.py
"""
import os, shlex, shutil, subprocess, tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def main():
    with open(os.path.join(ROOT, 'runtime', 'hle', 'framepace.c'), encoding='utf-8') as f:
        src = f.read()
    # (after the unified encounters: it shuffles what they unlock)
    assert src.index('    rt_sv_encounters_frame(g_game_frame);') < src.index('    rt_sv_spawn_random_frame(g_game_frame);')
    cc = shlex.split(os.environ.get('CC', 'clang' if shutil.which('clang') else 'cc'))
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, 'cache', 'spawn_random'))
        exe = os.path.join(d, 'test_sv_spawn_random')
        subprocess.run(cc + ['-std=gnu11', '-D_GNU_SOURCE', '-O2', '-UNDEBUG', '-Wall', '-Wno-unused-function',
                             '-I', os.path.join(ROOT, 'runtime'), os.path.join(ROOT, 'tools', 'test_sv_spawn_random.c'),
                             '-o', exe], check=True)
        env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
        subprocess.run([exe], cwd=d, env=env, check=True)


if __name__ == '__main__':
    main()

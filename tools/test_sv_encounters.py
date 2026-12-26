#!/usr/bin/env python3
"""Builds and runs tools/test_sv_encounters.c (CI): the unified encounters (runtime/hle/sv_encounters.c and its
list: LARECOMP_SV_VERSION_EXCLUSIVES, _PARADOX_PAST, _PARADOX_FUTURE) on made-up encounter tables, and checks that the
game still calls them. CC defaults to clang (as the build). Linux only (it maps memory at the game's addresses).
    python3 tools/test_sv_encounters.py
"""
import os, re, shlex, shutil, subprocess, tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def wired():
    """The engine is called from one place: once a frame, before anything there can return early (a merge that loses it
    would leave a switch that does nothing, and the test below as green as ever)."""
    def text(*p):
        with open(os.path.join(ROOT, *p), encoding='utf-8') as f:
            return f.read()
    body = re.search(r'^void rt_sv_lua_call\(uint64_t L\) \{\n(.*?)^\}', text('runtime', 'hle', 'framepace.c'), re.S | re.M)[1]
    before, called, _ = body.partition('    rt_sv_encounters_frame(g_game_frame);')
    assert called, 'framepace.c rt_sv_lua_call: no rt_sv_encounters_frame'
    assert re.findall(r'.*\breturn\b.*', before) == ['    if (frame == g_game_frame) return;'], before
    assert 'rt_sv_lua_call(' in text('tools', 'sv_patches.py'), 'sv_patches.py: the scripts no longer call rt_sv_lua_call'


def main():
    wired()
    cc = shlex.split(os.environ.get('CC', 'clang' if shutil.which('clang') else 'cc'))
    with tempfile.TemporaryDirectory() as d:
        exe = os.path.join(d, 'test_sv_encounters')
        subprocess.run(cc + ['-std=gnu11', '-D_GNU_SOURCE', '-O2', '-UNDEBUG', '-Wall', '-I', os.path.join(ROOT, 'runtime'),
                             os.path.join(ROOT, 'tools', 'test_sv_encounters.c'), '-o', exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == '__main__':
    main()

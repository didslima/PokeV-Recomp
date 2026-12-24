#!/usr/bin/env python3
"""The controller the game reads (runtime/hle/input.c) when controllers come, go and change, also behind the start
screen's back (issue #181: sticks dead, buttons fine). SDL's virtual gamepads; no game files; needs SDL3."""
import os
from pathlib import Path
import platform
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
arch = 'aarch64' if platform.machine() in ('arm64', 'aarch64') else 'x86_64'
flags = []
for p in (ROOT / f'build/linux/{arch}/deps', ROOT / 'build/deps-linux', ROOT / 'build/deps', ROOT / 'build/deps-win',
          Path('/opt/homebrew/opt/sdl3'), Path('/usr/local/opt/sdl3')):
    if (p / 'include/SDL3').is_dir():
        flags = [f'-I{p / "include"}', f'-L{p / "lib"}'] + ([] if os.name == 'nt' else [f'-Wl,-rpath,{p / "lib"}'])
        break
env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / ('t.exe' if os.name == 'nt' else 't')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Iruntime', 'tools/test_controller_change.c',
                   'runtime/hle/fast_forward.c', 'runtime/hle/bindings.c', '-o', str(exe)] + flags + ['-lSDL3', '-lm', '-lpthread'],
                   cwd=ROOT, check=True)
    subprocess.run([str(exe)], check=True, env=env)

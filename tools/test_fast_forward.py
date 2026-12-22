#!/usr/bin/env python3
"""Fast forward (runtime/hle/fast_forward.c) and its bindings (runtime/hle/bindings.c). No game files; needs SDL3."""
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
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / ('t.exe' if os.name == 'nt' else 't')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Iruntime', 'tools/test_fast_forward.c',
                   'runtime/hle/fast_forward.c', 'runtime/hle/bindings.c', '-o', str(exe)] + flags + ['-lSDL3', '-lm'],
                   cwd=ROOT, check=True)
    subprocess.run([str(exe)], check=True)

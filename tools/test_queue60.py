"""The 60 fps display queue (runtime/nvn/queue60.c) against simulated displays (tools/test_queue60.c): how long images wait
for their vsync, how many vsyncs repeat one, and the game's speed."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('queue60-test.exe' if os.name == 'nt' else 'queue60-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', '-Wall', '-Werror', 'runtime/nvn/queue60.c', 'tools/test_queue60.c', '-lm',
                    '-o', str(exe)], cwd=ROOT, check=True)
    n = int(subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout)
    failed = 0
    for i in range(n):
        r = subprocess.run([str(exe), str(i)], capture_output=True, text=True)
        print(r.stdout, end='')
        failed += r.returncode != 0
    print(f'{n - failed} of {n} queue cases passed')
    sys.exit(1 if failed else 0)

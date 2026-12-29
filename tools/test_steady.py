"""The even frame rate's steps (runtime/nvn/steady.c) against simulated places (tools/test_steady.c)."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('steady-test.exe' if os.name == 'nt' else 'steady-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', '-Wall', '-Werror', 'runtime/nvn/steady.c', 'tools/test_steady.c', '-lm',
                    '-o', str(exe)], cwd=ROOT, check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)

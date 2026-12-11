"""The stuck-game watch's decision (runtime/nvn/hang_watch.h, used by vulkan/device.c hang_watch) against simulated
frames (tools/test_hang_watch.c): a stalled game is said stuck once and again when frames return, a minimized window
never is, and nothing is said once the game is quitting (rq_stopping), also on real threads."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('hang-watch-test.exe' if os.name == 'nt' else 'hang-watch-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', '-Wall', '-Iruntime', 'tools/test_hang_watch.c', '-pthread', '-o', str(exe)],
                   cwd=ROOT, check=True)
    sys.exit(subprocess.run([str(exe)], timeout=300).returncode)

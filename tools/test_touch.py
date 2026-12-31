"""The on-screen controls' logic (runtime/touch_pad.c, tools/test_touch.c): fingers to buttons and sticks, the menu
button, hiding for a controller, and that no control covers another at phone and tablet shapes. No game. Build: any C
compiler ($CC; clang, gcc or MSYS2's gcc)."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
cc = shlex.split(os.environ.get('CC', '')) or [shutil.which('clang') and 'clang' or 'cc']
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / ('touch-test.exe' if sys.platform == 'win32' else 'touch-test')
    subprocess.run(cc + ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Iruntime', 'runtime/touch_pad.c',
                         'tools/test_touch.c', '-o', str(exe), '-pthread', '-lm'], cwd=ROOT, check=True)
    sys.exit(subprocess.run([str(exe)], cwd=ROOT).returncode)

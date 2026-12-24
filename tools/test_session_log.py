"""The log files' rule (runtime/session_log.c, tools/test_session_log.c): sessions are moved, never overwritten; how many
stay and how large they get; a session's own size limit."""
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
    exe = Path(d) / ('session-log-test.exe' if sys.platform == 'win32' else 'session-log-test')
    subprocess.run(cc + ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-D_FILE_OFFSET_BITS=64', '-Iruntime', 'runtime/session_log.c',
                         'tools/test_session_log.c', '-o', str(exe), '-pthread'], cwd=ROOT, check=True)
    data = Path(d) / 'data'
    data.mkdir()
    if subprocess.run([str(exe), str(data)], cwd=ROOT).returncode:
        sys.exit(1)
print('test_session_log.py: ok')

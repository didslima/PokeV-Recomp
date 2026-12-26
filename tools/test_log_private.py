"""What the logs hide (runtime/log_private.h, tools/test_log_private.c): public addresses, room codes and invites, the
system's user name; and that a line longer than the buffer is hidden too, not written as it is. And that nothing in the
files that log paths writes to stderr past it."""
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
    exe = Path(d) / ('log-private.exe' if sys.platform == 'win32' else 'log-private')
    subprocess.run(cc + ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Iruntime', 'tools/test_log_private.c', '-o', str(exe)],
                   cwd=ROOT, check=True)
    if subprocess.run([str(exe)]).returncode:
        sys.exit(1)
    log = Path(d) / 'long.log'  # past log_errv's buffers: the raw line, and one that only grows past them once hidden
    for text in ('[linkplay] ' + 'x' * 5000 + ' 8.8.8.8\n', '[linkplay]' + ' 8.8.8.8' * 250 + '\n'):
        log.write_bytes(text.encode())
        out = subprocess.run([str(exe), str(log)], stderr=subprocess.PIPE, check=True).stderr.decode().replace('\r\n', '\n')  # (Windows' text mode)
        assert out == text.replace('8.8.8.8', '<public address>'), out[-200:]
for f in ('ui/launcher.mm', 'ui/updater.cpp', 'paths.c', 'crash_explain.c', 'build_cache.cpp', 'platform/posix_log.h'):
    assert 'fprintf(stderr' not in (ROOT / 'runtime' / f).read_text(encoding='utf-8'), f'{f}: log with log_err (log_private.h)'
for d in ('runtime/ui/launcher', 'runtime/ui/design'):
    for p in sorted((ROOT / d).rglob('*')):
        if p.suffix in ('.c', '.cc', '.cpp', '.mm', '.h'):
            assert 'fprintf(stderr' not in p.read_text(encoding='utf-8'), f'{p.relative_to(ROOT)}: log with log_err (log_private.h)'
print('test_log_private.py: ok')

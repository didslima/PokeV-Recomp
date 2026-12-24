"""The GPU trace (issue #157): its decisions and text (tools/test_gpu_trace.c), and that checkpoints are only recorded by
the recorder thread - from the translating thread they raced with it, and the trace itself hung the game."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
users = {p.name for p in (ROOT / 'runtime/nvn/vulkan').glob('*.c') if 'vk_checkpoint(' in p.read_text(encoding='utf-8')}
if users != {'device.c', 'record.c'}:
    sys.exit(f'FAIL vk_checkpoint is used outside the recorder: {sorted(users)}')
cc = shlex.split(os.environ.get('CC', '')) or [shutil.which('clang') and 'clang' or 'cc']
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / ('gpu-trace-test.exe' if sys.platform == 'win32' else 'gpu-trace-test')
    subprocess.run(cc + ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Iruntime', 'runtime/nvn/vulkan/gpu_trace_core.c',
                         'tools/test_gpu_trace.c', '-o', str(exe)], cwd=ROOT, check=True)
    if subprocess.run([str(exe)], cwd=ROOT).returncode:
        sys.exit(1)
print('test_gpu_trace.py: ok')

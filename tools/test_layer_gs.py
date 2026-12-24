"""Layered drawing without shaderOutputLayer (issue #157): the vertex shader rewritten and the geometry shader after it
(runtime/nvn/vulkan/layer_gs.c, tools/test_layer_gs.c)."""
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
    exe = Path(d) / ('layer-gs-test.exe' if sys.platform == 'win32' else 'layer-gs-test')
    subprocess.run(cc + ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Iruntime', 'runtime/nvn/vulkan/layer_gs.c',
                         'tools/test_layer_gs.c', '-o', str(exe)], cwd=ROOT, check=True)
    if subprocess.run([str(exe)], cwd=ROOT).returncode:
        sys.exit(1)
print('test_layer_gs.py: ok')

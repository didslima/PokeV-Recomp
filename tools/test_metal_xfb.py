"""Transform feedback through the shader translator and, on a Mac, a real Metal device (tools/test_metal_xfb.c, issue
#270), with Metal's API checks on; both forms of the translated branches."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
MAC = sys.platform == 'darwin'
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('metal-xfb-test.exe' if os.name == 'nt' else 'metal-xfb-test')
    lang = ['-x', 'objective-c', '-fobjc-arc'] if MAC else []
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', '-Wall'] + lang + ['tools/test_metal_xfb.c', '-x', 'c', 'runtime/nvn/maxwell/translate.c'] +
                   (['-framework', 'Metal', '-framework', 'Foundation', '-framework', 'CoreGraphics'] if MAC else []) +
                   ['-lm', '-o', str(exe)], cwd=ROOT, check=True)
    failed = 0
    for flat in '1', '0':
        r = subprocess.run([str(exe)], capture_output=True, text=True,
                           env=dict(os.environ, LARECOMP_SHADER_FLAT=flat, MTL_DEBUG_LAYER='1'))
        print(r.stdout, end='')
        if r.returncode:
            print(f'exit status {r.returncode}\n{r.stderr}')
            failed += 1
    sys.exit(1 if failed else 0)

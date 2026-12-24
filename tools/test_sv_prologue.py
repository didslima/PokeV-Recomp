"""Skipping the prologue: runtime/hle/sv_prologue.c on a save made by the test (or, given a save folder, on that one)."""
import os
import pathlib
import subprocess
import sys
import tempfile

TOOLS = pathlib.Path(__file__).resolve().parent
HLE = TOOLS.parent / 'runtime' / 'hle'

with tempfile.TemporaryDirectory() as d:
    src = (HLE / 'sv_prologue.c').read_text(encoding='utf-8')
    for h in ('#include "../hle.h"\n', '#include "../rt.h"\n', '#include "../settings.h"\n'):
        assert h in src
        src = src.replace(h, '')
    pathlib.Path(d, 'sv_prologue_under_test.c').write_text(src, encoding='utf-8')
    exe = os.path.join(d, 't')
    subprocess.run([os.environ.get('CC', 'cc'), '-O1', '-g', '-UNDEBUG', '-D_GNU_SOURCE', '-Wall', '-I', d, '-I', str(HLE),
                    str(TOOLS / 'test_sv_prologue.c'), '-o', exe], check=True)
    subprocess.run([exe] + [os.path.abspath(a) for a in sys.argv[1:]], cwd=d, check=True)
print('sv prologue: ok')

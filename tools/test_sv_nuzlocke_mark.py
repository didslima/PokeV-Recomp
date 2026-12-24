"""The Nuzlocke mode's mark: when it shows and where (runtime/hle/sv_nuzlocke_mark.c, .h), its picture (runtime/ui/nuzlocke_mark_image.h),
and that it is no part of the rules. The option's reading and writing: test_settings.py."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('mark-test.exe' if os.name == 'nt' else 'mark-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-O1', '-UNDEBUG', '-Wall', '-Iruntime',
                   'tools/test_sv_nuzlocke_mark.c', '-lm', '-o', str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], check=True)

# the picture: a square, the whole drawing in it with nothing cut and no margin left, holes and soft edges kept
text = (ROOT / 'runtime/ui/nuzlocke_mark_image.h').read_text(encoding='utf-8')
n = int(re.search(r'#define NUZLOCKE_MARK_SIZE (\d+)', text)[1])
px = [int(v) for v in re.findall(r'\d+', text[text.index('= {'):])]
assert n == 128 and len(px) == n * n and max(px) == 255
rows, cols = [max(px[y * n:y * n + n]) for y in range(n)], [max(px[x::n]) for x in range(n)]
assert min(rows[0], rows[-1], *cols[1:3], *cols[-3:-1]) > 0, 'a margin is left'
assert px[0] == px[n - 1] == px[-1] == px[-n] == 0 and px.count(0) > len(px) // 3, 'the background is not transparent'
assert px[n // 2 * n + n // 2] == 255 and any(0 < v < 255 for v in px)

# only seen: the rules know nothing of it, and it writes to nothing of the game's
rules = (ROOT / 'runtime/hle/sv_nuzlocke.c').read_text(encoding='utf-8')
assert 'watermark' not in rules and 'nuzlocke_mark' not in rules
mark = (ROOT / 'runtime/hle/sv_nuzlocke_mark.c').read_text(encoding='utf-8')
assert not re.search(r'fopen|memcpy|lua_run|guest_call', mark)
# a line of text on the screen is never left out for a picture kept from before (the mark is up all the time)
menu = (ROOT / 'runtime/ui/menu.mm').read_text(encoding='utf-8')
assert re.search(r'if \(!open && [^\n]*!pro && !notice &&[^\n]*race_overlay_key', menu)
print('sv nuzlocke mark: ok')

"""The Boxes' Judge from the start, with numbers (runtime/hle/sv_iv_judge.c): the texts it writes and the flag. No game files
needed. The option's reading and writing: test_settings.py."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    d = Path(directory)
    src = (ROOT / 'runtime/hle/sv_iv_judge.c').read_text(encoding='utf-8')
    # (the one address read directly: a variable of the test's)
    line = '#define WORD_SET 0x70046d90c0ull'
    assert src.count(line) == 1
    (d / 'runtime/hle').mkdir(parents=True), (d / 'tools').mkdir()
    (d / 'runtime/hle/sv_iv_judge.c').write_text(src.replace(line, 'static uint64_t test_word_set;\n#define WORD_SET test_word_set //')
                                                 .replace('"../hle.h"', '"hle.h"').replace('"../rt.h"', '"rt.h"')
                                                 .replace('"../settings.h"', '"settings.h"'), encoding='utf-8')
    (d / 'tools/t.c').write_text((ROOT / 'tools/test_sv_iv_judge.c').read_text(encoding='utf-8'), encoding='utf-8')
    exe = d / ('judge-test.exe' if os.name == 'nt' else 'judge-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-O1', '-UNDEBUG', '-Wall', '-Wno-unused-function',
                   f'-I{ROOT / "runtime"}', str(d / 'tools/t.c'), '-lm', '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

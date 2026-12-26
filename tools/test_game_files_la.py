"""game_files_are_la (runtime/game_addresses.c): only files that say they are Link's Awakening's count as its own.
A missing or unreadable main.npdm does not: the Vulkan backend asks of extracted/, which Scarlet / Violet installed in
games/<slot> leave empty, and on RADV a yes gave the GPU a heap those games don't use (issue #182: a black screen).
Made-up main.npdm files in a scratch folder; no game files used."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
LA, SCARLET, VIOLET = 0x01006BB00C6F0000, 0x0100A3D008C5C000, 0x01008F6008C5E000
HARNESS = '''
#include <stdio.h>
#include "game_addresses.h"
const char *game_release_label(const char *exefs, char *out, size_t n) { (void)exefs, (void)n; return out; }  // (runtime/game_release.cpp)
int main(int argc, char **argv) { for (int i = 1; i < argc; i++) putchar(game_files_are_la(argv[i]) ? '1' : '0'); return 0; }
'''


def npdm(program_id):
    meta = bytearray(b'META'.ljust(0x80, b'\0'))
    struct.pack_into('<I', meta, 0x70, 0x80)
    return bytes(meta) + b'ACI0'.ljust(0x10, b'\0') + struct.pack('<Q', program_id)


with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)
    cases = [('la', npdm(LA), '1'), ('scarlet', npdm(SCARLET), '0'), ('violet', npdm(VIOLET), '0'),
             ('missing', None, '0'), ('truncated', npdm(LA)[:0x88], '0'), ('garbage', b'x' * 0x100, '0')]
    for name, data, _ in cases:
        if data is not None:
            (directory / name / 'exefs').mkdir(parents=True)
            (directory / name / 'exefs/main.npdm').write_bytes(data)
    (directory / 'main.c').write_text(HARNESS)
    exe = directory / ('files-la-test.exe' if os.name == 'nt' else 'files-la-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Wall', '-Iruntime', str(directory / 'main.c'),
                   'runtime/game_addresses.c', '-o', str(exe)], cwd=ROOT, check=True)
    out = subprocess.run([str(exe)] + [str(directory / name) for name, _, _ in cases], capture_output=True, text=True, check=True).stdout
    for (name, _, want), got in zip(cases, out, strict=True):
        assert got == want, f'{name}: game_files_are_la gave {got}, not {want}'
print("only Link's Awakening's own files are taken for it; missing or unreadable ones are not")

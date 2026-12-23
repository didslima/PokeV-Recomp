"""The Nuzlocke mode's death rule: runtime/hle/sv_nuzlocke.c, and its hook in tools/sv_patches.py."""
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import types

TOOLS = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import sv_patches

SITE = 0x7000e149ac

for build in sv_patches.SV_BUILDS:
    assert sv_patches.sv_patches(build)[SITE] is sv_patches._sv_nuzlocke_hp
image = bytearray(SITE - 0x7000000000 + 4)
gen = types.SimpleNamespace(base=0x7000000000, nso=types.SimpleNamespace(image=image))
struct.pack_into('<I', image, SITE - gen.base, 0x79006534)  # strh w20, [x9, #0x32]
c = sv_patches._sv_nuzlocke_hp(gen, SITE)
assert 'ST16(c->x[9] + 0x32ull, rt_sv_nuzlocke_hp(' in c and c.count('{') == c.count('}')
struct.pack_into('<I', image, SITE - gen.base, 0xd503201f)
try:
    sv_patches._sv_nuzlocke_hp(gen, SITE)
except AssertionError:
    pass
else:
    sys.exit('another instruction at the site was accepted')

# the experience's store, the same way
SITE = 0x7000df0938
for build in sv_patches.SV_BUILDS:
    assert sv_patches.sv_patches(build)[SITE] is sv_patches._sv_nuzlocke_exp
struct.pack_into('<I', image, SITE - gen.base, 0xb9000934)  # str w20, [x9, #8]
c = sv_patches._sv_nuzlocke_exp(gen, SITE)
assert 'ST32(c->x[9] + 8ull, rt_sv_nuzlocke_exp(' in c and c.count('{') == c.count('}')
struct.pack_into('<I', image, SITE - gen.base, 0xd503201f)
try:
    sv_patches._sv_nuzlocke_exp(gen, SITE)
except AssertionError:
    pass
else:
    sys.exit('another instruction at the site was accepted')

with tempfile.TemporaryDirectory() as d:
    exe = os.path.join(d, 't')
    subprocess.run([os.environ.get('CC') or shutil.which('clang') or 'cc', '-O1', '-g', '-UNDEBUG', '-Wall', '-Wno-unused-function', '-Wno-format',
                    str(TOOLS / 'test_sv_nuzlocke.c'), '-o', exe, '-lpthread'], check=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
    for mode in ('off', 'on', 'test', 'rules'):
        cwd = os.path.join(d, mode)
        os.mkdir(cwd)
        subprocess.run([exe, mode], cwd=cwd, env=env, check=True)
print('sv nuzlocke: ok')

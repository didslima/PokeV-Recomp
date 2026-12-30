#!/usr/bin/env python3
"""tools/lasgen_main.py: the C it writes with helper processes is gen.py's, byte for byte, on a made-up module (no game
files): calls, branches into another function's middle (functions split after their first scan), HLE names, several files.
Also with a helper that dies halfway: the generator goes on without them, to the same files.
Usage: python tools/test_lasgen_main.py   (needs the generator's packages, as test_jump_table.py: it FAILS without them)"""
import os, random, struct, subprocess, sys, tempfile

TOOLS = os.path.dirname(os.path.abspath(__file__))
BASE, TEXT, RO, DATA = 0x7008000000, 0x1000, 0x80000, 0xB0000
HLE = 'nnMadeUp'

# (a process of its own, as the real one: its helpers import this file again)
DYING = '''
import os, sys
sys.path.insert(0, {tools!r})
import lasgen_main
emit = lasgen_main.helper_emit
def helper_emit(functions, hle):
    if any(a > {after} for a, *_ in functions):
        os._exit(1)
    return emit(functions, hle)
if __name__ == '__main__':
    lasgen_main.helper_emit = helper_emit
    lasgen_main.main()
'''


def module():
    rnd = random.Random(5)
    starts, words = [], []
    sizes = [rnd.randrange(4, 60) for _ in range(3000)]
    for n in sizes:
        starts.append(len(words))
        words += [0] * n
    for k, (s, n) in enumerate(zip(starts, sizes)):
        for i in range(s, s + n - 1):
            r = rnd.random()
            if r < 0.08:
                words[i] = 0x94000000 | (starts[rnd.randrange(len(starts))] - i) & 0x3FFFFFF    # bl
            elif r < 0.12:
                words[i] = 0x54000001 | (rnd.randrange(s, s + n) - i & 0x7FFFF) << 5            # b.ne, in the function
            elif r < 0.13 and k:
                words[i] = 0x14000000 | (starts[k - 1] + 2 - i) & 0x3FFFFFF                     # b, into the one before
            elif r < 0.3:
                words[i] = 0xF9400000 | rnd.randrange(64) << 10 | rnd.randrange(31) << 5 | rnd.randrange(30)  # ldr
            elif r < 0.4:
                words[i] = 0x7100001F | rnd.randrange(4096) << 10 | rnd.randrange(31) << 5      # cmp
            else:
                words[i] = 0x91000000 | rnd.randrange(4096) << 10 | rnd.randrange(31) << 5 | rnd.randrange(30)  # add
        words[s + n - 1] = 0xD65F03C0                                                           # ret
    text = struct.pack(f'<{len(words)}I', *words)
    assert TEXT + len(text) < RO

    # rodata: MOD0, the symbols (a function of each, one with an HLE name), their hash's count, the names
    names = b'\0' + HLE.encode() + b'\0'
    syms = bytes(24) + b''.join(struct.pack('<IBBHQQ', 1 if k == 7 else 0, 2, 0, 1, TEXT + s * 4, 0) for k, s in enumerate(starts))
    ro = bytearray(0x40)
    where = {}
    for key, blob in (('hash', struct.pack('<II', 1, len(starts) + 1)), ('sym', syms), ('str', names)):
        where[key] = RO + len(ro)
        ro += blob + bytes(-len(blob) % 8)
    ro[:0x1C] = b'MOD0' + struct.pack('<6i', DATA - RO, 0, 0, -RO, -RO, 0)  # (no unwind table)
    data = struct.pack('<8Q', 4, where['hash'], 5, where['str'], 6, where['sym'], 0, 0)
    first = struct.pack('<II', 0, RO)  # (what an NSO begins with: where MOD0 is)
    # the text segment starts at 0 in a real module, and here: 0x1000 bytes that aren't code but nothing refers to
    segs = [(0, first + b'\x1f\x20\x03\xd5' * ((TEXT - 8) // 4) + text), (RO, bytes(ro)), (DATA, data)]
    head, body = bytearray(0x100), b''
    head[:4] = b'NSO0'
    head[0x40:0x60] = bytes(range(1, 33))
    for i, (at, blob) in enumerate(segs):
        struct.pack_into('<III', head, 0x10 + i * 0x10, 0x100 + len(body), at, len(blob))
        struct.pack_into('<I', head, 0x60 + i * 4, len(blob))
        body += blob
    return bytes(head) + body


def files(d):
    out = {}
    for f in sorted(os.listdir(d)):
        with open(os.path.join(d, f), 'rb') as h:
            out[f] = h.read()
    return out


def main():
    with tempfile.TemporaryDirectory(prefix='lasgen-') as tmp:
        nso, hle = os.path.join(tmp, 'sdk'), os.path.join(tmp, 'hle.txt')
        blob = module()
        for p in (nso, os.path.join(tmp, 'main')):  # (gen.py reads the game's build ID from the main beside it)
            with open(p, 'wb') as f:
                f.write(blob)
        with open(hle, 'w') as f:
            f.write(HLE + '\n')
        dying = os.path.join(tmp, 'dying.py')
        with open(dying, 'w') as f:
            f.write(DYING.format(tools=TOOLS, after=BASE + TEXT + 0x20000))

        def run(name, script, jobs):
            out = os.path.join(tmp, name)
            # Keep several chunks in this small synthetic module so the helper and fallback paths are exercised.
            r = subprocess.run([sys.executable, script, 'sdk', nso, hex(BASE), out, '--hle', hle, '--simd', 'c',
                                '--addr-stride', '0', '--chunk', '400'],
                               env=dict(os.environ, LARECOMP_GEN_JOBS=str(jobs), PYTHONHASHSEED='0', PYTHONDONTWRITEBYTECODE='1'),
                               capture_output=True, text=True, timeout=300)
            assert r.returncode == 0, f'{name}: exit {r.returncode}\n{r.stderr[-3000:]}'
            progress = [l for l in r.stderr.splitlines() if ': progress ' in l]
            return files(out), progress, r.stderr

        lasgen = os.path.join(TOOLS, 'lasgen_main.py')
        want, progress, _ = run('gen', os.path.join(TOOLS, 'gen.py'), 0)
        assert len(want) > 5 and any(b'hle_' + HLE.encode() in v for v in want.values())
        for name, script, jobs in (('helpers', lasgen, 3), ('none', lasgen, 0), ('dying', dying, 2)):
            got, lines, err = run(name, script, jobs)
            assert sorted(got) == sorted(want), f'{name}: {sorted(set(got) ^ set(want))}'
            for f in want:
                assert got[f] == want[f], f'{name}: {f} differs from gen.py\'s'
            assert lines == progress, f'{name}: the progress lines differ (runtime/gamebuild.c reads them)'
            assert ('helpers stopped' in err) == (name == 'dying'), f'{name}:\n{err[-2000:]}'
    print(f'ok: lasgen_main.py writes gen.py\'s {len(want)} files, with helpers, without, and when one dies')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""tools/za/sv_shiny_sparkle.py on a template of our own making (no game file): the strings it points elsewhere."""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'za'))
import sv_shiny_sparkle as s


def string(d, ref):
    at = ref + struct.unpack_from('<I', d, ref)[0]
    n = struct.unpack_from('<I', d, at)[0]
    return bytes(d[at + 4:at + 4 + n])


def fake(strings):
    d = bytearray(4 * len(strings))  # (one reference a string, then the strings)
    for i, v in enumerate(strings):
        d += bytes(-len(d) % 4)
        struct.pack_into('<I', d, 4 * i, len(d) - 4 * i)
        d += struct.pack('<I', len(v)) + v + b'\0'
    return bytes(d)


IN = [b'ef_icon_question_ParticleComponentT', b'effect/field/icon/ef_icon/ef_icon_question.ptcl',
      b'trinity_ParticleComponent', b'ef_icon_question', b'trinity_SceneObject']
NAME, PARTICLES = s.BUBBLES[0]
out = s.retarget(fake(IN), NAME, PARTICLES)
assert [string(out, 4 * i) for i in range(5)] == [b'pokevsf_ParticleComponentT', PARTICLES.encode(),
                                                  b'trinity_ParticleComponent', b'pokevsf', b'trinity_SceneObject']
for bad in (IN[1:], IN[:1] + IN[2:], [b'something else']):
    try: s.retarget(fake(bad), NAME, PARTICLES)
    except s.Error: continue
    raise AssertionError(bad)
print('test_sv_shiny_sparkle: ok')

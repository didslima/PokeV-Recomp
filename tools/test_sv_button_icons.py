"""Scarlet / Violet's button icons (tools/za/sv_button_icons.py): the names, the labels' three kinds on drawn icons, and
the hash that names them against the runtime's own (runtime/nvn/tex_hash.h). No game files; numpy and a C compiler."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/za'))
import numpy as np

import sv_button_icons as svi


def disc():  # a button with a hole for its label, 32x32
    y, x = np.mgrid[0:32, 0:32]
    c = ((y - 15.5) ** 2 + (x - 15.5) ** 2 < 14 ** 2).astype(np.float32)
    c[12:20, 14:18] = 0
    return c


class Icons(unittest.TestCase):
    def test_names(self):
        for name, want in {'icon_key_a_32px_00^s': 'a', 'icon_key_a_00^t': 'a', 'icon_key_zl_00^s': 'zl', 'icon_key_x_52px_00^t': 'x',
                           'icon_key_zlzr_52px_00^t': 'zl|zr', 'icon_key_stick_l_push_32px_00^s': 'lstick',
                           'icon_key_tenkey_updown_32px_00^s': 'up|down', 'icon_key_left_fill_00^t': 'left',
                           'grptext_title_pressbutton_00^t': 'a', 'icon_key_cap_32px_00^s': None, 'icon_key_stick_52px_00^t': None,
                           'clubroompc_clubmenu_keyicon_00^t': None, 'ymap_key_shadow_00^s': None}.items():
            self.assertEqual(svi.button_of(name), want, name)

    def test_kinds(self):
        c = disc()
        z = np.zeros_like(c)
        solid = np.maximum(c, 0)
        solid[12:20, 14:18] = 1
        self.assertEqual(svi.coverage_channel(np.stack([c, z], 2), svi.BC4), 0)
        self.assertEqual(svi.coverage_channel(np.stack([z, c], 2), svi.BC5), 1)
        self.assertIsNone(svi.coverage_channel(np.stack([1 - (solid - c), solid], 2), svi.BC5))

    def test_split_and_join_give_the_icon_back(self):
        c = disc()
        s = svi.split(c)
        self.assertTrue((s[15, 15] == (0, 1)).all())  # the label: a hole in the first, the shape whole
        self.assertTrue((s[0, 0] == (1, 0)).all())
        px = np.zeros((32, 32, 4), np.uint8)
        px[:, :, :2] = s * 255
        for ch in (0, 1):
            out = svi.join(px, ch)
            self.assertTrue((out[:, :, ch] == c * 255).all())
            self.assertTrue((out[:, :, 1 - ch] == 0).all() and (out[:, :, 3] == 255).all())

    def test_only_the_button_of_the_title(self):
        c = np.zeros((40, 100), np.float32)
        c[4:36, 40:72] = disc()
        c[12:28, 5:21] = 1; c[17:23, 10:16] = 0  # a letter with a hole
        s = svi.split(c, svi.title_button(c, lambda m: [np.argwhere(m[:, :40]), np.argwhere(m) [np.argwhere(m)[:, 1] >= 40]]))
        self.assertEqual(s[20, 12, 1], 0)
        self.assertEqual(s[19, 55, 1], 1)

    def test_hash_is_the_runtimes(self):
        with tempfile.TemporaryDirectory() as d:
            src, exe = Path(d, 't.c'), Path(d, 't.exe' if os.name == 'nt' else 't')
            src.write_text('#include <stdio.h>\n#include "tex_hash.h"\nint main(void) { static uint8_t p[5000];\n'
                           'for (int i = 0; i < 5000; i++) p[i] = (uint8_t)(i * 31 + (i >> 5));\n'
                           'int n[] = {0, 7, 64, 512, 2048, 4999};\n'
                           'for (int i = 0; i < 6; i++) printf("%016llx\\n", (unsigned long long)tex_hash_full(p, n[i])); return 0; }\n')
            subprocess.run(shlex.split(os.environ.get('CC', 'cc')) + ['-I', str(ROOT / 'runtime/nvn'), str(src), '-o', str(exe)], check=True)
            got = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.split()
        p = bytes((i * 31 + (i >> 5)) & 255 for i in range(5000))
        self.assertEqual(got, ['%016x' % svi.tex_hash_full(p[:n]) for n in (0, 7, 64, 512, 2048, 4999)])


if __name__ == '__main__':
    unittest.main()

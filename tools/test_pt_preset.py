"""Verify the Video menu preset against the command-line launcher, without game assets."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import unittest

import test_play_traced as legacy

ROOT = Path(__file__).resolve().parents[1]
# Use real manifest, header and index code. Simulate the remaining filenames
# so the test doesn't have to create a whole texture pack on CI.
HARNESS = r'''
#include "nvn/hd_read.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int sample_scan(HdSet *set, const char *path) {
    return hd_set_scan(set, path) + (!strcmp(path, "textures/hd") ? atoi(getenv("MORE")) : 0);
}
#define hd_set_scan sample_scan
#include "pt_preset.c"
Settings g_settings;
int main(int argc, char **argv) {
    g_settings.pt = (PtOptions){.look=atoi(argv[1]), .paths=1, .relief_mm=35, .paint_percent=100};
    if (getenv("CUSTOM_PT")) {
        g_settings.pt.paths = 3;
        g_settings.pt.relief_mm = 12;
        g_settings.pt.paint_percent = 60;
        g_settings.pt.rr = true;
    }
    pt_startup();
    printf("PACK=%d\n", pt_status(false)->pack);
    printf("PENDING=%d\n", pt_restart_pending());
    g_settings.pt.look = PT_OFF;
    printf("OFF_PENDING=%d\n", pt_restart_pending());
    for (int i = 2; i < argc; ++i) {
        const char *v = getenv(argv[i]);
        if (v) printf("%s=%s\n", argv[i], v);
    }
}
'''


class VideoSettings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name)
        cls.exe = cls.root / ('preset.exe' if os.name == 'nt' else 'preset')
        source = cls.root / 'preset.c'
        source.write_text(HARNESS)
        subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-Iruntime', '-pthread',
                        str(source), 'runtime/nvn/hd_read.c', '-o', str(cls.exe)], check=True, cwd=ROOT)
        args = ('--scarlet-hd', '--path-mm', '35', '--diffuse-paths', '1',
                '--surf', '--caustics', '--solar-arc', '--clouds', '.45')
        cli = legacy.TracedLaunch()
        cls.real = cli.launch(*args)
        cls.paint = cli.launch(*args, '--painted-mist')
        cls.keys = sorted(set(cls.real) | set(cls.paint) | {'LARECOMP_PAINTED_MATERIALS',
                          'LARECOMP_WORLD_PAINT_TURF_MAP', 'LARECOMP_WORLD_STEADY_LENS'})

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=self.root)
        self.addCleanup(tmp.cleanup)
        self.cwd = Path(tmp.name)
        self.hd = self.cwd / 'textures/hd'
        self.hd.mkdir(parents=True)
        self.manifest = self.hd / 'pack.txt'

    def read(self, look=2, extra=12603, **overrides):
        env = {k: v for k, v in os.environ.items() if not k.startswith(('LARECOMP_', 'SCARLET_', 'CUSTOM_PT'))}
        data = subprocess.check_output([self.exe, str(look), *self.keys], cwd=self.cwd,
                                       env=dict(env, MORE=str(extra), **overrides), text=True)
        return dict(line.split('=', 1) for line in data.splitlines())

    @staticmethod
    def png(path, size):
        path.write_bytes(b'\x89PNG\r\n\x1a\n\0\0\0\rIHDR' + struct.pack('>III', size, size, 0) + b'IEND\0\0\0\0')

    def fixture(self):
        self.manifest.write_text('hash tex_hash_full 1\n')
        self.png(self.hd / '8592a4810605abf8.png', 2048)
        for key in ('aa2371c5caa69fbb', 'f41c51fd49e28adf', '1923a0fb90f0ace4',
                    'bb5bbf459cfbad31', '5ff244a5f437da1d', '716b9e8fbc047cd8'):
            hdr = bytearray(148)
            struct.pack_into('<4sI4xII8xI', hdr, 0, b'DDS ', 124, 2048, 2048, 12)
            hdr[84:88] = b'DX10'
            fmt = 98 if key.startswith(('5ff', '716')) else 99
            struct.pack_into('<4I', hdr, 128, fmt, 3, 0, 1)
            with (self.hd / (key + '.dds')).open('wb') as f:
                f.write(hdr)
                f.truncate(5600000)

    def test_incomplete(self):
        self.assertEqual(self.read()['PACK'], '1')
        (self.hd / 'hd').mkdir()
        (self.hd / 'hd/pack.txt').touch()
        self.assertEqual(self.read()['PACK'], '2')
        self.manifest.write_text('hash tex_hash_full 2\n')
        self.assertEqual(self.read()['PACK'], '3')
        self.fixture()
        self.assertEqual(self.read(extra=12602)['PACK'], '4')
        (self.hd / '5ff244a5f437da1d.dds').write_bytes(b'DDS ')
        self.assertEqual(self.read(), {'PACK': '4', 'PENDING': '1', 'OFF_PENDING': '0'})

    def test_controls_and_optional_maps(self):
        self.fixture()
        custom = self.read(CUSTOM_PT='1')
        self.assertEqual(custom['LARECOMP_WORLD_PATHS'], '3')
        self.assertEqual(custom['LARECOMP_WORLD_PATH_MM'], '12')
        self.assertEqual(custom['LARECOMP_WORLD_PAINT'], '0.60')
        self.assertEqual(custom['LARECOMP_WORLD_RR'], '1' if os.name == 'nt' else '0')
        self.assertEqual('LARECOMP_WORLD_STEADY_LENS' in custom, os.name == 'nt')
        painted = self.hd.parent / 'painted'
        (painted / 'Maps').mkdir(parents=True)
        (painted / 'Combined120').mkdir()
        for i in range(120):
            (painted / 'Combined120' / f'{i:016x}.dds').touch()
        self.png(painted / 'Maps/badlands.png', 512)
        self.png(painted / 'Maps/earthTile.png', 2048)
        self.assertNotIn('LARECOMP_PAINTED_MATERIALS', self.read())
        self.png(painted / 'Maps/TurfLevels.png', 2048)
        self.assertNotIn('LARECOMP_PAINTED_MATERIALS', self.read(1))
        overlay = self.read()
        self.assertEqual(overlay['LARECOMP_PAINTED_MATERIALS'], 'textures/painted/Combined120')
        self.assertEqual(overlay['LARECOMP_WORLD_PAINT_TURF_MAP'], 'textures/painted/Maps/TurfLevels.png')

    def test_preset(self):
        self.fixture()
        self.assertEqual(self.read(0), {'PACK': '5', 'PENDING': '0', 'OFF_PENDING': '0'})
        ext = self.read(LARECOMP_RAY_QUERY='0')
        self.assertEqual(ext, {'PACK': '5', 'PENDING': '0', 'OFF_PENDING': '0', 'LARECOMP_RAY_QUERY': '0'})
        for look, expected in [(1, self.real), (2, self.paint)]:
            actual = self.read(look)
            actual['LARECOMP_WORLD_PATH_MM'] = str(float(actual['LARECOMP_WORLD_PATH_MM']))
            if look == 2:
                actual['LARECOMP_WORLD_PAINT'] = str(float(actual['LARECOMP_WORLD_PAINT']))
            self.assertEqual(actual, dict(expected, PACK='5', PENDING='0', OFF_PENDING='1'))


if __name__ == '__main__':
    unittest.main()

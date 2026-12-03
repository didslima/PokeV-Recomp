#!/usr/bin/env python3
"""Tests for tools/za/hd_pack.py auto-stage failure handling, progress reporting, and resume."""
import ctypes
import os
import subprocess
import sys
import tempfile
import types
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ZA_DIR = os.path.join(ROOT, 'tools', 'za')


class FakeImageObj:
    def __init__(self, w=32, h=32, data_pixel=False):
        self.width = w
        self.height = h
        self.size = (w, h)
        self._data_pixel = data_pixel

    def convert(self, _mode):
        return self

    def resize(self, sz, _flt=None):
        return FakeImageObj(sz[0], sz[1], self._data_pixel)

    def filter(self, _flt):
        return self

    def getextrema(self):
        return ((0, 255), (0, 255), (0, 255), (255, 255))

    def save(self, path):
        with open(path, 'wb') as f:
            f.write(b'PNG')


class FakeArray:
    def __init__(self, shape=(32, 32, 4), val=10.0):
        self.shape = shape
        self._val = val

    def __getitem__(self, item):
        if item == (Ellipsis, 0):
            return FakeScalar(128.0 if self._val > 100 else 50.0)
        if item == (Ellipsis, 1):
            return FakeScalar(128.0 if self._val > 100 else 60.0)
        if item == (Ellipsis, 2):
            return FakeScalar(220.0 if self._val > 100 else 70.0)
        return self

    def __sub__(self, other):
        return self

    def __add__(self, other):
        return self

    def __mul__(self, other):
        return self

    def __rmul__(self, other):
        return self

    def __setitem__(self, key, value):
        pass

    def std(self):
        return 1.0

    def astype(self, _dt):
        return self


class FakeScalar:
    def __init__(self, v):
        self._v = v

    def mean(self):
        return self._v


def make_fake_modules(textures):
    fake_np = types.ModuleType('numpy')
    fake_np.float32 = float
    fake_np.uint8 = int
    fake_np.asarray = lambda im, _dt=None: FakeArray(val=220.0 if getattr(im, '_data_pixel', False) else 10.0)
    fake_np.clip = lambda a, _lo, _hi: a

    fake_pil = types.ModuleType('PIL')
    fake_image = types.ModuleType('PIL.Image')
    fake_image.LANCZOS = 1
    fake_image.open = lambda _p: FakeImageObj()
    fake_image.fromarray = lambda _a, _m=None: FakeImageObj()
    fake_filter = types.ModuleType('PIL.ImageFilter')
    fake_filter.GaussianBlur = lambda r: r
    fake_pil.Image = fake_image
    fake_pil.ImageFilter = fake_filter

    fake_trinity = types.ModuleType('trinity')
    fake_trinity.Oodle = lambda _p: object()
    fake_trinity.all_textures = lambda _r, _o, _m=None: list(textures)

    return fake_np, fake_pil, fake_image, fake_filter, fake_trinity


class FakeTex:
    def __init__(self, name, raw, w=32, h=32, fmt=0x2006):
        self.name = name
        self.data = raw
        self.w = w
        self.h = h
        self.fmt = fmt
        self.layers = 1
        self.depth = 1
        self.bh = 0


def run_hd_pack_auto(td, textures, esrgan_script, texconv_mode='none', batch=1):
    work = os.path.join(td, 'work')
    out = os.path.join(td, 'out')
    tools = os.path.join(td, 'tools')
    esr_dir = os.path.join(tools, 'realesrgan')
    os.makedirs(esr_dir, exist_ok=True)
    os.makedirs(os.path.join(esr_dir, 'models'), exist_ok=True)
    exe = os.path.join(esr_dir, 'realesrgan-ncnn-vulkan' + ('.exe' if os.name == 'nt' else ''))
    with open(exe, 'w') as f:
        f.write(esrgan_script)
    os.chmod(exe, 0o755)
    ooz = os.path.join(td, 'ooz.so')
    with open(ooz, 'wb') as f:
        f.write(b'')
    prog = os.path.join(td, 'hd.progress')
    romfs = os.path.join(td, 'romfs.bin')
    with open(romfs, 'wb') as f:
        f.write(b'ROMFS')

    fake_np, fake_pil, fake_image, fake_filter, fake_trinity = make_fake_modules(textures)
    argv = ['hd_pack.py', 'auto', '--ooz', ooz, '--romfs', romfs, '--work', work, '--out', out,
            '--tools', tools, '--batch', str(batch), '--progress', prog]

    # Run inside a fresh namespace using hd_pack.py's source
    with open(os.path.join(ZA_DIR, 'hd_pack.py'), encoding='utf-8') as f:
        src = f.read()

    # Replace decode_top after exec? Easier: patch sys.modules and sys.argv, exec with __name__ == '__main__'
    ns = {'__name__': '__main__', '__file__': os.path.join(ZA_DIR, 'hd_pack.py')}
    old_modules = {k: sys.modules.get(k) for k in ('numpy', 'PIL', 'PIL.Image', 'PIL.ImageFilter', 'trinity')}
    sys.modules['numpy'] = fake_np
    sys.modules['PIL'] = fake_pil
    sys.modules['PIL.Image'] = fake_image
    sys.modules['PIL.ImageFilter'] = fake_filter
    sys.modules['trinity'] = fake_trinity

    def fake_decode(t):
        return FakeImageObj(t.w, t.h, data_pixel=('_data' in t.name))

    try:
        with mock.patch.object(sys, 'argv', argv):
            # Compile & exec up to __main__, or wrap subprocess if texconv_mode != 'none'
            code = compile(src, os.path.join(ZA_DIR, 'hd_pack.py'), 'exec')
            # Inject decode_top replacement by patching globals after defining functions?
            # Since __main__ runs at bottom, split before "if __name__ == '__main__':"
            body, main_part = src.split("if __name__ == '__main__':", 1)
            exec(compile(body, os.path.join(ZA_DIR, 'hd_pack.py'), 'exec'), ns)
            ns['decode_top'] = fake_decode
            if texconv_mode in ('fail', 'partial_then_fail_with_output'):
                ns['texconv'] = lambda: os.path.join(tools, 'texconv.exe')
                orig_run = subprocess.run
                call_n = {'n': 0}
                def wrapped_run(cmd, *a, **kw):
                    if cmd[0].endswith('texconv.exe'):
                        call_n['n'] += 1
                        if texconv_mode == 'partial_then_fail_with_output' and call_n['n'] == 1:
                            # First batch succeeds and writes valid .dds
                            flist = cmd[cmd.index('-flist') + 1]
                            enc_dir = cmd[cmd.index('-o') + 1]
                            for line in open(flist):
                                h = os.path.splitext(os.path.basename(line.strip()))[0]
                                with open(os.path.join(enc_dir, h + '.dds'), 'wb') as out_f:
                                    out_f.write(b'DDS ' + b'\0' * 150)
                            return subprocess.CompletedProcess(cmd, 0)
                        # Write an output file even though texconv fails!
                        flist = cmd[cmd.index('-flist') + 1]
                        enc_dir = cmd[cmd.index('-o') + 1]
                        for line in open(flist):
                            h = os.path.splitext(os.path.basename(line.strip()))[0]
                            with open(os.path.join(enc_dir, h + '.dds'), 'wb') as out_f:
                                out_f.write(b'DDS ' + b'\0' * 150)
                        return subprocess.CompletedProcess(cmd, 1)
                    return orig_run(cmd, *a, **kw)
                ns['subprocess'] = types.SimpleNamespace(run=wrapped_run, check_call=subprocess.check_call,
                                                         DEVNULL=subprocess.DEVNULL)
            exit_code = 0
            try:
                exec(compile("if True:\n" + main_part, os.path.join(ZA_DIR, 'hd_pack.py'), 'exec'), ns)
            except SystemExit as e:
                exit_code = e.code if isinstance(e.code, int) else 1
    finally:
        for k, v in old_modules.items():
            if v is None:
                sys.modules.pop(k, None)
            else:
                sys.modules[k] = v

    prog_val = open(prog).read().strip() if os.path.exists(prog) else None
    return exit_code, prog_val, out, work


class TestHdPackAuto(unittest.TestCase):
    def test_upscale_failure_stops_and_never_marks_ready(self):
        with tempfile.TemporaryDirectory() as td:
            texs = [('pack0', FakeTex('a', b'1' * 64)), ('pack0', FakeTex('b', b'2' * 64))]
            esrgan_fail = '#!/bin/sh\nexit 1\n'
            code, prog, out, _ = run_hd_pack_auto(td, texs, esrgan_fail, batch=1)
            self.assertNotEqual(code, 0)
            self.assertEqual(prog, '0 2')
            self.assertEqual(os.listdir(out), [])

    def test_encode_failure_stops_and_never_marks_ready(self):
        with tempfile.TemporaryDirectory() as td:
            texs = [('pack0', FakeTex('a', b'1' * 64)), ('pack0', FakeTex('b', b'2' * 64))]
            esrgan_ok = '#!/bin/sh\nfor f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
            code, prog, out, _ = run_hd_pack_auto(td, texs, esrgan_ok, texconv_mode='fail', batch=1)
            self.assertNotEqual(code, 0)
            self.assertEqual(prog, '0 2')
            self.assertEqual(os.listdir(out), [])

    def test_partial_failure_then_resume_completes(self):
        with tempfile.TemporaryDirectory() as td:
            texs = [('pack0', FakeTex('a', b'1' * 64)), ('pack0', FakeTex('b', b'2' * 64))]
            marker = os.path.join(td, 'count')
            # First batch succeeds, second batch fails
            esrgan_second_fails = (
                f'#!/bin/sh\n'
                f'if [ -f "{marker}" ]; then exit 1; fi\n'
                f'touch "{marker}"\n'
                f'for f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
            )
            code, prog, out, _ = run_hd_pack_auto(td, texs, esrgan_second_fails, batch=1)
            self.assertNotEqual(code, 0)
            self.assertEqual(prog, '1 2')
            self.assertEqual(len(os.listdir(out)), 1)

            # Resume with working upscaler: skips the 1st texture, finishes the 2nd
            esrgan_ok = '#!/bin/sh\nfor f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
            code2, prog2, out2, _ = run_hd_pack_auto(td, texs, esrgan_ok, batch=1)
            self.assertEqual(code2, 0)
            self.assertEqual(prog2, '2 2')
            self.assertEqual(len(os.listdir(out2)), 2)

    def test_upscale_writes_output_then_fails_does_not_stick_at_total(self):
        with tempfile.TemporaryDirectory() as td:
            texs = [('pack0', FakeTex('a', b'1' * 64)), ('pack0', FakeTex('b', b'2' * 64))]
            esrgan_write_and_fail = (
                '#!/bin/sh\n'
                'for f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
                'exit 1\n'
            )
            code, prog, out, _ = run_hd_pack_auto(td, texs, esrgan_write_and_fail, batch=2)
            self.assertNotEqual(code, 0)
            self.assertEqual(prog, '0 2')
            self.assertEqual(os.listdir(out), [])

            esrgan_ok = '#!/bin/sh\nfor f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
            code2, prog2, out2, _ = run_hd_pack_auto(td, texs, esrgan_ok, batch=2)
            self.assertEqual(code2, 0)
            self.assertEqual(prog2, '2 2')
            self.assertEqual(len(os.listdir(out2)), 2)

    def test_texconv_writes_output_then_fails_preserves_prior_batch_and_resumes(self):
        with tempfile.TemporaryDirectory() as td:
            texs = [('pack0', FakeTex('a', b'1' * 64)), ('pack0', FakeTex('b', b'2' * 64))]
            esrgan_ok = '#!/bin/sh\nfor f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
            code, prog, out, _ = run_hd_pack_auto(
                td, texs, esrgan_ok, texconv_mode='partial_then_fail_with_output', batch=1
            )
            self.assertNotEqual(code, 0)
            self.assertEqual(prog, '1 2')
            self.assertEqual(len(os.listdir(out)), 1)

            # Resume without failing texconv (fallback PNG completes the 2nd without touching the 1st .dds)
            code2, prog2, out2, _ = run_hd_pack_auto(td, texs, esrgan_ok, batch=1)
            self.assertEqual(code2, 0)
            self.assertEqual(prog2, '2 2')
            self.assertEqual(len(os.listdir(out2)), 2)
            self.assertEqual(sum(f.endswith('.dds') for f in os.listdir(out2)), 1)

    def test_launcher_checks_error_before_ready(self):
        launcher = open(os.path.join(ROOT, 'runtime', 'ui', 'launcher.mm'), encoding='utf-8').read()
        err_pos = launcher.index('} else if (g_hd_exit > 0) {')
        ready_pos = launcher.index('} else if (prog && done >= total)')
        self.assertLess(err_pos, ready_pos)
        self.assertIn('g_hd_exit > 0 || (prog && done < total)', launcher)

    def test_skipped_data_textures_counted_in_progress(self):
        with tempfile.TemporaryDirectory() as td:
            texs = [('pack0', FakeTex('a_data', b'1' * 64)), ('pack0', FakeTex('b', b'2' * 64))]
            esrgan_ok = '#!/bin/sh\nfor f in "$2"/*.png; do cp "$f" "$4/$(basename "$f")"; done\n'
            code, prog, out, work = run_hd_pack_auto(td, texs, esrgan_ok, batch=2)
            self.assertEqual(code, 0)
            self.assertEqual(prog, '2 2')
            self.assertEqual(len(os.listdir(out)), 1)
            self.assertEqual(len(open(os.path.join(work, 'skip.txt')).read().splitlines()), 1)


if __name__ == '__main__':
    unittest.main()

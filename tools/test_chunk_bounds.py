"""Unit tests for fixed-address chunking in tools/gen.py and tools/chunk_bounds.py.

Verifies:
1. chunk_bounds.save() preserves existing entries and round-trips cleanly.
2. --addr-stride cuts deterministically by address, isolates giant functions (>= --big-fn-insns)
   in their own solo file (defs == 1 for runtime/gamebuild.c cold_giant()), and never shifts later
   chunks when an earlier function's emitted C grows.
3. Saved chunk_bounds.BOUNDS (by_bounds) pins cuts by offset so changing an earlier function's C
   leaves every later chunk byte-for-byte identical.
"""
import importlib.util
import os
import shutil
import struct
import sys
import tempfile
import types
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / 'tools'
sys.path.insert(0, str(TOOLS))


def ensure_optional_stubs():
    for name in ('unicorn', 'capstone', 'lz4'):
        if name in sys.modules:
            continue
        try:
            __import__(name)
            continue
        except ImportError:
            pass
        if name == 'unicorn':
            uc = types.ModuleType('unicorn')
            uc.UC_ARCH_ARM64 = 1
            uc.UC_MODE_ARM = 0
            uc.arm64_const = types.ModuleType('unicorn.arm64_const')
            sys.modules['unicorn'] = uc
            sys.modules['unicorn.arm64_const'] = uc.arm64_const
        elif name == 'capstone':
            cs = types.ModuleType('capstone')
            sys.modules['capstone'] = cs
        elif name == 'lz4':
            lz4 = types.ModuleType('lz4')
            lz4.block = types.ModuleType('lz4.block')
            sys.modules['lz4'] = lz4
            sys.modules['lz4.block'] = lz4.block


def build_tiny_nso(path: Path, build_id_hex: str, text_words: list[int], fn_offsets: list[int]):
    """Build a minimal uncompressed NSO0 with MOD0 and function symbols."""
    text_base = 0x100
    ro_off = 0x1000
    data_off = 0x2000
    text = struct.pack('<II', 0, ro_off) + b'\x1f\x20\x03\xd5' * ((text_base - 8) // 4) + struct.pack(f'<{len(text_words)}I', *text_words)
    syms = bytes(24) + b''.join(
        struct.pack('<IBBHQQ', 0, 2, 0, 1, text_base + o, 0) for o in fn_offsets
    )
    names = b'\0'
    ro = bytearray(0x40)
    where = {}
    for key, blob in (('hash', struct.pack('<II', 1, len(fn_offsets) + 1)), ('sym', syms), ('str', names)):
        where[key] = ro_off + len(ro)
        ro += blob + bytes(-len(blob) % 8)
    ro[:0x1C] = b'MOD0' + struct.pack('<6i', data_off - ro_off, 0, 0, -ro_off, -ro_off, 0)
    data = struct.pack('<8Q', 4, where['hash'], 5, where['str'], 6, where['sym'], 0, 0)
    segs = [(0, text), (ro_off, bytes(ro)), (data_off, data)]
    hdr, body = bytearray(0x100), b''
    hdr[0:4] = b'NSO0'
    hdr[0x40:0x60] = bytes.fromhex(build_id_hex.ljust(64, '0'))
    for i, (at, blob) in enumerate(segs):
        struct.pack_into('<III', hdr, 0x10 + i * 0x10, 0x100 + len(body), at, len(blob))
        struct.pack_into('<I', hdr, 0x60 + i * 4, len(blob))
        body += blob
    path.write_bytes(bytes(hdr) + body)
    return text_base


def test_chunk_bounds_save():
    import chunk_bounds
    orig_text = (TOOLS / 'chunk_bounds.py').read_text(encoding='utf-8')
    with tempfile.TemporaryDirectory() as tmp:
        copy = Path(tmp) / 'chunk_bounds.py'
        copy.write_text(orig_text, encoding='utf-8')
        spec = importlib.util.spec_from_file_location('_cb_test', copy)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        mod.save('0123456789abcdef', 'test mod', [0x0, 0x1000, 0x2000])
        mod.save('fedcba9876543210', 'test mod 2', [0x0, 0x4000])
        spec2 = importlib.util.spec_from_file_location('_cb_test2', copy)
        mod2 = importlib.util.module_from_spec(spec2)
        spec2.loader.exec_module(mod2)
        assert mod2.BOUNDS['0123456789abcdef'] == ('test mod', (0x0, 0x1000, 0x2000))
        assert mod2.BOUNDS['fedcba9876543210'] == ('test mod 2', (0x0, 0x4000))


def test_fixed_address_chunking_no_domino():
    ensure_optional_stubs()
    import chunk_bounds
    import gen

    # Construct 5 functions across 3 address buckets (stride=0x20 = 8 instructions) plus 1 giant function
    # (>= 10 instructions when --big-fn-insns 10):
    #   fn0 @ 0x00 (4 insns)  -> bucket 0
    #   fn1 @ 0x10 (4 insns)  -> bucket 0
    #   fn2 @ 0x20 (12 insns) -> giant! solo file
    #   fn3 @ 0x50 (4 insns)  -> bucket 2
    #   fn4 @ 0x60 (4 insns)  -> bucket 3
    NOP = 0xD503201F
    RET = 0xD65F03C0
    words = (
        [NOP, NOP, NOP, RET] +           # 0x00..0x10
        [NOP, NOP, NOP, RET] +           # 0x10..0x20
        [NOP] * 11 + [RET] +             # 0x20..0x50 (12 insns -> giant)
        [NOP, NOP, NOP, RET] +           # 0x50..0x60
        [NOP, NOP, NOP, RET]             # 0x60..0x70
    )
    fn_offsets = [0x00, 0x10, 0x20, 0x50, 0x60]

    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        nso = tmp / 'sdk'
        build_id = 'aabbccdd11223344'
        text_base = build_tiny_nso(nso, build_id, words, fn_offsets)
        # Also place a dummy 'main' beside 'sdk' so gen.py's main build_id lookup succeeds.
        build_tiny_nso(tmp / 'main', '709bfd6611529864', [NOP, RET], [0])

        orig_emit = gen.Module.emit_function
        orig_argv = sys.argv
        orig_bounds = dict(chunk_bounds.BOUNDS)
        bloat_fn0 = False

        def fake_emit(self, a, end, labels, tables, hle):
            lines = orig_emit(self, a, end, labels, tables, hle)
            if bloat_fn0 and a == self.base + text_base:
                lines = lines[:-1] + ['    /* patch bloat */' for _ in range(200)] + lines[-1:]
            return lines

        try:
            gen.Module.emit_function = fake_emit

            # 1) --addr-stride 0x20 --big-fn-insns 10:
            # Expect 4 chunks: [fn0, fn1], [fn2 (giant solo)], [fn3], [fn4]
            out1 = tmp / 'out_stride_1'
            sys.argv = ['gen.py', 'sdk', str(nso), '0x7008000000', str(out1),
                        '--simd', 'c', '--addr-stride', '0x20', '--big-fn-insns', '10']
            gen.main()
            files1 = sorted(p.name for p in out1.glob('sdk_[0-9]*.c'))
            assert files1 == ['sdk_000.c', 'sdk_001.c', 'sdk_002.c', 'sdk_003.c'], files1
            # Giant function fn2 must be alone in sdk_001.c (defs == 1)
            c1 = (out1 / 'sdk_001.c').read_text()
            assert c1.count('(Cpu *c) {') == 1 and f'f_{0x7008000000 + text_base + 0x20:x}' in c1, c1
            snap1 = {f: (out1 / f).read_bytes() for f in files1}

            # Now bloat fn0 significantly: ONLY sdk_000.c may change!
            bloat_fn0 = True
            out2 = tmp / 'out_stride_2'
            sys.argv = ['gen.py', 'sdk', str(nso), '0x7008000000', str(out2),
                        '--simd', 'c', '--addr-stride', '0x20', '--big-fn-insns', '10']
            gen.main()
            files2 = sorted(p.name for p in out2.glob('sdk_[0-9]*.c'))
            assert files2 == files1
            assert (out2 / 'sdk_000.c').read_bytes() != snap1['sdk_000.c']
            for f in files1[1:]:
                assert (out2 / f).read_bytes() == snap1[f], f'Domino shift detected in {f}!'

            # 2) Saved chunk_bounds.BOUNDS (by_bounds):
            chunk_bounds.BOUNDS[build_id] = ('synthetic sdk', (text_base + 0x00, text_base + 0x20, text_base + 0x50))
            bloat_fn0 = False
            out3 = tmp / 'out_bounds_1'
            sys.argv = ['gen.py', 'sdk', str(nso), '0x7008000000', str(out3), '--simd', 'c']
            gen.main()
            bfiles = sorted(p.name for p in out3.glob('sdk_[0-9]*.c'))
            assert bfiles == ['sdk_000.c', 'sdk_001.c', 'sdk_002.c'], bfiles
            bsnap = {f: (out3 / f).read_bytes() for f in bfiles}

            bloat_fn0 = True
            out4 = tmp / 'out_bounds_2'
            sys.argv = ['gen.py', 'sdk', str(nso), '0x7008000000', str(out4), '--simd', 'c']
            gen.main()
            assert (out4 / 'sdk_000.c').read_bytes() != bsnap['sdk_000.c']
            for f in bfiles[1:]:
                assert (out4 / f).read_bytes() == bsnap[f], f'by_bounds domino shift in {f}!'
        finally:
            gen.Module.emit_function = orig_emit
            sys.argv = orig_argv
            chunk_bounds.BOUNDS.clear()
            chunk_bounds.BOUNDS.update(orig_bounds)


if __name__ == '__main__':
    test_chunk_bounds_save()
    test_fixed_address_chunking_no_domino()
    print('Fixed-address chunking, giant isolation, and chunk_bounds.py tests passed')

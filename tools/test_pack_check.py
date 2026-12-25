#!/usr/bin/env python3
"""The boot check of the game's pack file (runtime/pack_check.c, issue #176) on a made-up pack file: whole, damaged in the
ways a bad import does, and with random bytes over it (it must answer, never crash: built with the sanitizers where the
compiler has them). ROMFS=<romfs.bin>: also every pack of a real game, which must all pass."""
import os
from pathlib import Path
import random
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
rnd = random.Random(176)
P = lambda f, *a: struct.pack("<" + f, *a)


def pack(files):
    """{hashes, files}: the root offset, vtables, the tables, then the vectors and the data"""
    b = bytearray(P("I", 16) + P("HHHH", 8, 12, 4, 8) + bytes(4) + P("iII", 12, 0, 0))  # (vtable at 4, table at 16)
    hashes = sorted(rnd.getrandbits(64) for _ in files)
    struct.pack_into("<I", b, 20, len(b) - 20)
    b += P("I", len(files)) + b"".join(P("Q", h) for h in hashes)
    struct.pack_into("<I", b, 24, len(b) - 24)
    vec = len(b) + 4
    b += P("I", len(files)) + bytes(4 * len(files))
    for i, d in enumerate(files):
        b += bytes(-len(b) % 8)
        vt = len(b)
        b += P("7H", 14, 24, 0, 4, 0, 8, 16) + bytes(2)
        t = len(b)
        b += P("iB3xQII", t - vt, 3, len(d) * 3, 4, 0) + b""
        struct.pack_into("<I", b, vec + 4 * i, t - (vec + 4 * i))
        b += b""
        struct.pack_into("<I", b, t + 16, len(b) - (t + 16))
        b += P("I", len(d)) + d
    return bytes(b + bytes(-len(b) % 16))


def pack_file(n):
    out, offs = bytearray(16), []
    for _ in range(n):
        offs.append(len(out))
        out += pack([rnd.randbytes(rnd.randrange(50, 900)) for _ in range(rnd.randrange(1, 12))])
    root = len(out)
    out += P("I", 16) + P("HHHH", 8, 12, 4, 8) + bytes(4) + P("iII", 12, 8, 8 + 8 * n)
    out += P("I", n) + b"".join(P("Q", rnd.getrandbits(64)) for _ in range(n)) + P("I", n) + b"".join(P("Q", o) for o in offs)
    out[:16] = b"ONEPACK\0" + P("Q", root)
    return bytes(out), offs


def main():
    cc = shlex.split(os.environ.get("CC", "")) or [shutil.which("clang") and "clang" or "cc"]
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        exe = d / ("t.exe" if sys.platform == "win32" else "t")
        cmd = cc + ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Iruntime", "runtime/pack_check.c",
                    "tools/test_pack_check.c", "-o", str(exe)]
        if subprocess.run(cmd + ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"], cwd=ROOT, capture_output=True).returncode:
            subprocess.run(cmd, cwd=ROOT, check=True)

        def check(data, want, name, most=0, quiet=False):
            f = d / "f.bin"
            f.write_bytes(data)
            r = subprocess.run([str(exe), str(f), "0", str(len(data)), str(most)], capture_output=True, text=True)
            ok = r.returncode == 0 and r.stdout.startswith(want)
            if not ok or not quiet:
                print("ok  " if ok else "FAIL", name, "->", (r.stdout + r.stderr[-800:]).strip())
            return ok

        good, offs = pack_file(300)
        ok = [check(good, "ok 300", "whole"), check(good, "ok 64", "whole, a sample", 64),
              check(good[:len(good) // 2], "bad its list", "cut in half"),
              check(b"\0" * len(good), "bad its list", "zeros")]
        half = len(good) // 2  # issue #176: the second half is other places' data
        moved = good[:half] + good[half + 48:offs[-1]] + good[half:half + 48] + good[offs[-1]:]
        ok.append(check(moved, "bad pack", "data from other places, a sample", 64))
        b = bytearray(good)
        b[offs[7] + 4:offs[7] + 200] = rnd.randbytes(196)
        ok.append(check(bytes(b), "bad pack 7 ", "one pack's table overwritten"))
        for k in range(150):  # (any answer, no crash)
            b = bytearray(good)
            for _ in range(rnd.randrange(1, 40)):
                b[rnd.choice(offs) + rnd.randrange(64) if rnd.random() < .7 else rnd.randrange(len(b) - 2500, len(b))] = rnd.randrange(256)
            ok.append(check(bytes(b), ("ok", "bad"), f"random bytes {k}", quiet=True))
        romfs = os.environ.get("ROMFS")
        if romfs:
            with open(romfs, "rb") as f:
                h = struct.unpack("<10Q", f.read(80))
                f.seek(h[7])
                m = f.read(h[8])
            i = m.index(b"data.trpfs") - 0x20
            off, size = struct.unpack_from("<QQ", m, i + 8)
            for most in ("64", "0"):
                r = subprocess.run([str(exe), romfs, str(h[9] + off), str(size), most], capture_output=True, text=True)
                ok.append(r.stdout.startswith("ok"))
                print("real game, max", most, "->", r.stdout.strip(), r.stderr[-500:])
        print("all ok" if all(ok) else "FAILED")
        return 0 if all(ok) else 1


if __name__ == "__main__":
    sys.exit(main())

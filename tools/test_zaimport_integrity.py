#!/usr/bin/env python3
"""zaimport checks the hashes of the .nsp / .xci game data it copies (tools/zaimport/Program.cs, issue #176).

Without it a damaged dump, or a base game that isn't the one its update was made for, imported without a word, and the
game crashed at boot on whatever bytes it found in place of its file tables. End to end with the real zaimport, on
packages made here (no game data, made-up keys): plain-text NCAs, which LibHac reads as it reads the encrypted ones, with
the Switch's own hash trees (HierarchicalSha256 for exefs, IVFC for the RomFS). A good one must import byte for byte; one
changed byte anywhere in the data must fail with a message for the player and leave no romfs.bin and no exefs.
Not covered: an update over its base (BKTR), which needs encrypted sections.

ZAIMPORT=<exe>: test that one instead of building. Without dotnet: SKIP (REQUIRE_DOTNET=1: an error)."""
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TITLE = 0x0100A3D008C5C000
ENV = dict(os.environ, DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", MSBUILDDISABLENODEREUSE="1",
           DOTNET_CLI_USE_MSBUILD_SERVER="0")
sha = lambda b: hashlib.sha256(b).digest()


def pad(b, n):
    return b + bytes(-len(b) % n)


def pfs0(files):
    names, ents, data = b"", b"", b""
    for name, d in files:
        ents += struct.pack("<QQII", len(data), len(d), len(names), 0)
        names += name.encode() + b"\0"
        data += d
    names = pad(names, 0x20)
    return b"PFS0" + struct.pack("<III", len(files), len(names), 0) + ents + names + data


def fs_header(fs_type, hash_type, info):
    h = struct.pack("<HBBB3x", 2, fs_type, hash_type, 1) + info  # (encryption type 1: none)
    return h + bytes(0x200 - len(h))


def code_section(files):  # exefs: a PFS0 under one table of block hashes
    data, block = pfs0(files), 0x1000
    table = b"".join(sha(data[i:i + block]) for i in range(0, len(data), block))
    at = len(pad(table, 0x200))
    info = sha(table) + struct.pack("<II4Q", block, 2, 0, len(table), at, len(data))
    return fs_header(1, 2, info), pad(pad(table, 0x200) + data, 0x200), at


def romfs_section(data):  # RomFS: IVFC, five levels of hashes over 16 KB blocks
    order, block = 14, 1 << 14
    levels = [data]
    for _ in range(5):
        d = levels[0]
        levels.insert(0, b"".join(sha(pad(d[i:i + block], block)) for i in range(0, len(d), block)))
    info, body = b"IVFC" + struct.pack("<III", 0x20000, 0x20, 7), b""
    for d in levels:
        at = len(body)
        info += struct.pack("<QQII", at, len(d), order, 0)
        body += pad(d, block)
    info += bytes(0x20)
    info = info.ljust(0xC0, b"\0") + sha(pad(levels[0], block))
    return fs_header(0, 3, info), body, at


def nca(title, content, sections):
    head, body, table, hashes, fs = b"", b"", b"", b"", b""
    for h, d in sections:
        a = (0xC00 + len(body)) // 0x200
        table += struct.pack("<IIII", a, a + len(d) // 0x200, 1, 0)
        hashes, fs, body = hashes + sha(h), fs + h, body + d
    head = bytes(0x200) + b"NCA3" + struct.pack("<BBBBQQII", 0, content, 0, 0, 0xC00 + len(body), title, 0, 0)
    head = head.ljust(0x240, b"\0") + table.ljust(0x40, b"\0") + hashes.ljust(0x80, b"\0")
    return head.ljust(0x400, b"\0") + fs.ljust(0x800, b"\0") + body


def main():
    exe = os.environ.get("ZAIMPORT")
    tmp = Path(tempfile.mkdtemp(prefix="zaintegrity-"))
    try:
        if not exe:
            if not shutil.which("dotnet"):
                print("SKIP: no dotnet")
                return 1 if os.environ.get("REQUIRE_DOTNET") == "1" else 0
            src = tmp / "zaimport"
            shutil.copytree(ROOT / "tools" / "zaimport", src, ignore=shutil.ignore_patterns("bin", "obj"))
            subprocess.run(["dotnet", "build", str(src), "-c", "Release", "-o", str(tmp / "bin"), "-nodeReuse:false",
                            "-p:UseSharedCompilation=false", "-v", "q", "-nologo"], env=ENV, check=True)
            exe = tmp / "bin" / ("zaimport.exe" if sys.platform == "win32" else "zaimport")
        keys = tmp / "prod.keys"
        keys.write_text("header_key = " + "11" * 32 + "\n")
        mb = int(os.environ.get("ROMFS_MB", "20"))  # (over two of zaimport's 8 MB reads; bigger to time it)
        chunk = b"".join(sha(struct.pack("<I", i)) for i in range(32768))
        romfs = (chunk * mb)[:-4321]  # (the last block a partial one)
        exefs = [("main", chunk[:300000]), ("main.npdm", b"META" + chunk[:900])]
        ch, cd, cat = code_section(exefs)
        rh, rd, rat = romfs_section(romfs)
        fails = 0

        def run(name, cd=cd, rd=rd, want=None):
            nonlocal fails
            pkg, out = tmp / "game.nsp", tmp / "out"
            shutil.rmtree(out, ignore_errors=True)
            out.mkdir()
            pkg.write_bytes(pfs0([("0" * 32 + ".nca", nca(TITLE, 0, [(ch, cd), (rh, rd)]))]))
            t = time.monotonic()
            r = subprocess.run([str(exe), str(keys), str(out), str(pkg)], capture_output=True, text=True, env=ENV)
            t = time.monotonic() - t
            last = (r.stdout.strip().splitlines() or [""])[-1]
            img = out / "romfs.bin"
            if want is None:
                ok = r.returncode == 0 and img.read_bytes() == romfs and all(
                    (out / "exefs" / n).read_bytes() == d for n, d in exefs)
            else:
                ok = (r.returncode == 1 and last.startswith("error: ") and want in last and not img.exists()
                      and "base game" not in last  # (the start screen would say the base game is missing)
                      and not (out / "exefs").exists()
                      and not Path(str(img) + ".part").exists())
            fails += not ok
            print(f"{'ok  ' if ok else 'FAIL'} {name} ({t:.1f} s): {last}" + ("" if ok else f"\n{r.stdout[-1500:]}{r.stderr}"))

        def flip(b, at):
            b = bytearray(b)
            b[at] ^= 1
            return bytes(b)

        bad = "damaged"
        run("a good package")
        run("romfs: first data byte", rd=flip(rd, rat), want=bad)
        run("romfs: a byte in the middle", rd=flip(rd, rat + len(romfs) // 2), want=bad)
        run("romfs: last byte", rd=flip(rd, rat + len(romfs) - 1), want=bad)
        run("romfs: its hash table", rd=flip(rd, 5), want=bad)
        a, b = rat + (9 << 20), rat + (3 << 20)  # (real data from elsewhere in the file: issue #176's)
        run("romfs: a block from another place", rd=rd[:a] + rd[b + 0x40:b + 0x4040] + rd[a + 0x4000:], want=bad)
        run("exefs: a byte of main", cd=flip(cd, cat + 200000), want=bad)
        print("FAILED" if fails else "all ok")
        return 1 if fails else 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())

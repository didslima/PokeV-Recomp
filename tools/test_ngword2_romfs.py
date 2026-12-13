#!/usr/bin/env python3
"""Compile and run standalone NgWord2 synthetic RomFS + fsp-srv cmd 202 tests."""
import os
import shlex
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    cc = os.environ.get("CC", "clang")
    extra_cflags = shlex.split(os.environ.get("EXTRA_CFLAGS", ""))

    with tempfile.TemporaryDirectory(prefix="ngword2-romfs-test-") as td:
        td_path = Path(td)
        exe = td_path / ("test_ngword2_romfs.exe" if os.name == "nt" else "test_ngword2_romfs")
        work = td_path / "work"
        (work / "romfs").mkdir(parents=True)

        cmd = (
            shlex.split(cc)
            + ["-std=gnu11", "-O2", "-UNDEBUG", "-D_FILE_OFFSET_BITS=64", "-pthread", "-Iruntime"]
            + extra_cflags
            + [
                "tools/test_ngword2_romfs.c",
                "runtime/romfs_build.c",
                "-o",
                str(exe),
                "-lz",
            ]
        )
        subprocess.run(cmd, cwd=ROOT, check=True)
        subprocess.run([str(exe), str(work)], cwd=ROOT, check=True, timeout=30)


if __name__ == "__main__":
    main()

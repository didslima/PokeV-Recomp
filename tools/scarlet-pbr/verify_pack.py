"""Read-only validation of a restored Scarlet HD directory. Requires Python 3.10+."""
import argparse
import hashlib
from pathlib import Path
import sys

FILES = 12611
TOTAL_BYTES = 20382868253
PACK_DIGEST = "12b300896c62191d42f840bc226a9f2958dfa47f2ced4a69118c86ead35df2eb"
PATH_ASSETS = {
    "5ff244a5f437da1d.dds": "a38b36856f225cb6a7c8a30e9d3dc11415e516f347e3d6a90b47c197df4d492e",
    "716b9e8fbc047cd8.dds": "5c91536ce359dfc0aa3d82dad1ea2dadf8ef93b255b7e4e42bf256e3f23265c7",
    "8592a4810605abf8.png": "7ab1835538999e642d3472a18857bd93e6b11894d551e10ffe575b7826027bfd",
    "aa2371c5caa69fbb.dds": "df0e92bd0b39715afbc2ce0c3e81cf755a712b1f5f921172fa124def3a97e95f",
}


def digest(path):
    state = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            state.update(chunk)
    return state.hexdigest()


def verify(root, path_only=False):
    for name, expected in PATH_ASSETS.items():
        if digest(root / name) != expected:
            raise ValueError(f"Different path asset {name}")
    print("All four 70 mm path files match.", flush=True)
    if path_only:
        return
    files = sorted((p for p in root.iterdir() if p.is_file()), key=lambda p: p.name)
    size = sum(p.stat().st_size for p in files)
    if len(files) != FILES or size != TOTAL_BYTES:
        raise ValueError(f"Expected {FILES} files and {TOTAL_BYTES} bytes, got {len(files)} and {size}")
    state = hashlib.sha256()
    for path in files:
        state.update(f"{digest(path)}  {path.name}\n".encode("utf-8"))
    if state.hexdigest() != PACK_DIGEST:
        raise ValueError(f"Incorrect pack checksum {state.hexdigest()}")
    print(f"Verified {FILES} files, {size} bytes, SHA-256 index {PACK_DIGEST}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hd", type=Path, help="Restored textures/hd directory containing pack.txt")
    parser.add_argument("--path-only", action="store_true", help="Check only the four Starter path files")
    args = parser.parse_args()
    try:
        verify(args.hd, args.path_only)
    except (OSError, ValueError) as error:
        sys.exit(str(error))

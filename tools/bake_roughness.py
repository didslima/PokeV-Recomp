"""Bake verified, single-channel roughness slots into a new BC7 overlay.

Requires NumPy, OpenCV, Pillow with BC7 support, and DirectXTex texconv.
Input CSV fields: hash,albedo,normal,kind,name. Use 16-digit hex DDS stems.
Only provide reviewed scalar R maps. Never use packed ORM, masks or aliases.
Normal XY is encoded as -dU,+dV. The albedo alpha gates opaque surfaces.
"""

import argparse
import csv
import hashlib
import io
import json
import re
import struct
import subprocess
import tempfile
import time
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

# Roughness ranges are perceptual. Preserve the authored macro pattern,
# vary the finish with slope variance and broad concavities, never brightness.
# target, pull, contrast, variance gain, low limit, high limit
recipes = {
    "rock": (0.74, 0.32, 1.22, 0.065, 0.46, 0.95),
    "masonry": (0.65, 0.27, 1.32, 0.075, 0.36, 0.95),
    "wood": (0.53, 0.32, 1.35, 0.085, 0.31, 0.89),
    "bark": (0.76, 0.38, 1.24, 0.085, 0.50, 0.96),
    "paving": (0.425, 0.50, 1.34, 0.10, 0.26, 0.88),
    "earth": (0.78, 0.35, 1.20, 0.06, 0.52, 0.96),
}
recipes.update(
    mixed=(0.6, 0.06, 1.15, 0.036, 0.19, 0.95),
    pavers=(0.57, 0.26, 1.27, 0.065, 0.33, 0.92),
    fabric=(0.77, 0.27, 1.14, 0.043, 0.48, 0.97),
    roof=(0.58, 0.22, 1.23, 0.064, 0.30, 0.93),
    snow=(0.78, 0.24, 1.12, 0.042, 0.55, 0.98),
    foliage=(0.58, 0.17, 1.12, 0.034, 0.34, 0.92),
    metal=(0.36, 0.15, 1.20, 0.04, 0.16, 0.85),
    plaster=(0.73, 0.27, 1.2, 0.06, 0.47, 0.95),
)


def smooth(a):
    x = np.clip(a, 0.0, 1.0)
    return x * x * (3.0 - 2.0 * x)


def response(files, q, a, n, g):
    with Image.open(files[q]) as f:
        sz = f.size
        r = np.asarray(f.getchannel(0), np.float32) / 255
    with Image.open(files[n]) as f:
        v = np.asarray(f.resize(sz, Image.Resampling.BOX), np.float32)
    xy = v[:, :, :2] / 127.5 - 1
    # Use independent XY channels even in tagged BC7 normals with auxiliary alpha.
    with Image.open(files[a]) as f:
        alpha = (
            np.asarray(
                f.convert("RGBA").getchannel(3).resize(sz, Image.Resampling.BOX),
                np.float32,
            )
            / 255
        )
    s = max(0.65, min(sz) / 768)

    def blur(t, radius):
        return cv2.GaussianBlur(
            t, (0, 0), radius * s, borderType=cv2.BORDER_REFLECT_101
        )

    means = blur(xy, 3)
    variance = np.sqrt(np.maximum(0, blur((xy**2).sum(2), 3) - (means**2).sum(2)))
    grain = blur(variance, 2)
    # Negative divergence of tangent slopes marks pits, assuming the pack's -dU,+dV convention.
    pits = np.zeros_like(r)
    for length in [2, 6]:
        t = blur(xy, length)
        curv = (
            (np.gradient(t[:, :, 1], axis=0) - np.gradient(t[:, :, 0], axis=1))
            * s
            * length
        )
        pits = np.maximum(pits, smooth((curv - 0.025) / 0.16))
    pits = blur(pits, 1)
    base = blur(r, 3)
    valid = (alpha > 0.95) & (r > 0.12) & (r < 0.97)
    pivot = float(np.median(base[valid])) if valid.any() else 0.65
    center = float(np.median(grain[valid])) if valid.any() else 0.04
    target, pull, contrast, gain, lo, hi = recipes[g]
    med = pivot + pull * (target - pivot)
    texture = np.tanh((grain - center) / max(0.048, center * 1.7))
    proposed = med + (base - pivot) * contrast + (r - base) * 0.83 + gain * texture
    if g == "paving":
        mortar = np.maximum(
            pits, smooth((base - pivot - 0.07) / 0.18) * smooth((grain - 0.055) / 0.12)
        )
        if q == "636ba615b547c336":
            # Confirmed courtyard mosaic. Distinguish green glazed faces from the
            # orange stone. Keep neutral joints, recessed edges and worn patches dull.
            with Image.open(files[a]) as src:
                rgb = np.array(
                    src.convert("RGB").resize(sz, Image.Resampling.BOX), np.float32
                )
            green = smooth((rgb[..., 1] - rgb[..., 0] - 6) / 31)
            terra = smooth((rgb[..., 0] - rgb[..., 1] - 10) / 38)
            glaze = blur(green, 1.3) * (1.0 - mortar)
            stone = blur(terra, 1.3) * (1.0 - mortar)
            proposed = (
                0.68
                + 1.12 * (base - pivot)
                + gain * texture
                + 0.65 * (r - base)
                - 0.26 * glaze
                - 0.135 * stone
            )
        proposed += mortar * np.maximum(0, 0.71 - proposed) * 0.8
    elif g in ("wood", "rock", "masonry", "bark"):
        proposed += pits * 0.055
    weight = (
        smooth((r - 0.10) / 0.21)
        * smooth((0.99 - r) / 0.105)
        * smooth((alpha - 0.60) / 0.36)
    )
    # Fade edits at atlas edges. Avoid affecting sentinel values and cutouts.
    h, w = r.shape
    b = np.minimum(np.arange(w), np.arange(w)[::-1])[None, :]
    c = np.minimum(np.arange(h), np.arange(h)[::-1])[:, None]
    weight *= smooth(np.minimum(b, c) / (4 * s))
    delta = np.clip(proposed.clip(lo, hi) - r, -0.18, 0.16)
    y = np.rint((r + weight * delta) * 255).astype("uint8")
    return y, r, g


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def process(q, folder, files, row, texconv):
    t = time.perf_counter()
    a, n, g, name = (row[field] for field in ("albedo", "normal", "kind", "name"))
    y, r, finish = response(files, q, a, n, g)
    out = folder / (q + ".dds")
    if not out.exists():
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            f = Path(tmp) / (q + ".png")
            z = np.zeros_like(y)
            Image.fromarray(np.dstack((y, z, z))).save(f, compress_level=1)
            subprocess.run(
                [
                    texconv,
                    "-nologo",
                    "-nogpu",
                    "-m",
                    "0",
                    "-sepalpha",
                    "-bc",
                    "q",
                    "-f",
                    "BC7_UNORM",
                    "-o",
                    tmp,
                    f,
                ],
                check=True,
                stdout=subprocess.DEVNULL,
            )
            f.with_suffix(".dds").rename(out)
    raw = out.read_bytes()
    h, w = y.shape
    assert raw[:4] == b"DDS " and struct.unpack_from("<I", raw, 128)[0] == 98
    assert struct.unpack_from("<I", raw, 28)[0] == max(w, h).bit_length()
    # Decode each mip independently, including tails, to catch bad packing.
    off = 148
    template = bytearray(raw[:148])
    struct.pack_into("<I", template, 28, 1)
    errors = []
    for i in range(max(h, w).bit_length()):
        ww = max(1, w >> i)
        hh = max(1, h >> i)
        size = 16 * ((ww + 3) // 4) * ((hh + 3) // 4)
        struct.pack_into("<III", template, 12, hh, ww, size)
        im = np.array(Image.open(io.BytesIO(template + raw[off : off + size])))
        off += size
        assert (
            im.shape[:2] == (hh, ww)
            and im[..., 1:3].max() <= 5
            and im[..., 3].min() >= 250
        )
        if i == 0:
            actual = im[..., 0].astype("f")
        ref = cv2.resize(y, (ww, hh), interpolation=cv2.INTER_AREA)
        errors.append(float(np.abs(im[..., 0].astype("f") - ref).mean()))
    assert off == len(raw) and errors[0] < 4 and max(errors) < 8, (q, errors)
    return {
        "hash": q,
        "name": name,
        "kind": finish,
        "albedo": a,
        "normal": n,
        "w": w,
        "h": h,
        "before": float(r.mean()),
        "after": float(actual.mean() / 255),
        "mean_absolute_change": float(np.abs(actual / 255 - r).mean()),
        "mip_error": errors,
        "source_sha256": sha(files[q]),
        "sha256": sha(out),
        "sec": time.perf_counter() - t,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("hd", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--texconv", default="texconv")
    args = parser.parse_args()
    if not __debug__:
        parser.error("Do not disable mip validation with -O")
    with args.manifest.open(encoding="utf-8-sig", newline="") as source:
        rows = list(csv.DictReader(source))
    files = {
        p.stem: p for p in args.hd.iterdir() if p.suffix.lower() in (".dds", ".png")
    }
    if not rows:
        parser.error("Empty manifest")
    seen = set()
    other = set()
    for row in rows:
        for field in ("hash", "albedo", "normal"):
            key = row[field]
            if not re.fullmatch("[a-f0-9]{16}", key) or key not in files:
                parser.error(f"Invalid or missing {field}: {key}")
        q = row["hash"]
        if q in seen or row["kind"] not in recipes:
            parser.error(f"Duplicate slot or unknown kind: {q}")
        if row.get("source_sha256") and sha(files[q]) != row["source_sha256"]:
            parser.error(f"Wrong source version: {q}")
        seen.add(q)
        other.update((row["albedo"], row["normal"]))
    if seen & other:
        parser.error("Roughness overlaps albedo or normals")
    args.output.mkdir(parents=True, exist_ok=False)
    cv2.setNumThreads(2)
    with (args.output / "results.jsonl").open("x", encoding="utf8") as report:
        for row in rows:
            result = process(row["hash"], args.output, files, row, args.texconv)
            print(json.dumps(result), file=report, flush=True)
            print(result["hash"], result["kind"], result["sha256"], flush=True)


if __name__ == "__main__":
    main()

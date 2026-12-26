"""Check the distant D24 shadow control from the Academy night reference view."""

import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageStat


def horizontal_contrast(mask):
    """Mean absolute difference, excluding the wrap from right to left."""
    w, h = mask.size
    delta = ImageChops.difference(mask.crop((1, 0, w, h)), mask.crop((0, 0, w - 1, h)))
    return ImageStat.Stat(delta).mean[0]


def check(folder):
    with Image.open(folder / "original_bias.png") as control, Image.open(folder / "sun.png") as test:
        if control.size != test.size or control.size not in ((1920, 1080), (3840, 2160)):
            raise ValueError("Expected matching 1080p or 4K visibility masks")
        before, after = control.convert("L"), test.convert("L")

    scale = before.width // 1920
    cliff = tuple(x * scale for x in (430, 230, 560, 400))
    foreground = tuple(x * scale for x in (500, 600, 1450, 992))
    a, b = [horizontal_contrast(mask.crop(cliff)) for mask in (before, after)]
    changed = ImageChops.difference(before.crop(foreground), after.crop(foreground))
    print(f"{folder}: cliff contrast {a:.2f} -> {b:.2f}, foreground max delta {changed.getextrema()[1]}")
    if a < 10:
        raise ValueError("Control lacks visible stripes. Check the camera and time of day")
    if b > a * 0.25:
        raise ValueError("Distant stripe contrast did not fall by at least 75%")
    if changed.getbbox():
        raise ValueError("Near shadows changed in a same-frame comparison")
    if after.getextrema() != (0, 255):
        raise ValueError("Expected both shaded and lit receivers")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+", help="folders containing original_bias.png and sun.png")
    for folder in parser.parse_args().folders:
        check(folder)

"""Audit the paired, same-pose HDR previews produced by WORLD_PAINT_DUMP."""

import argparse
from pathlib import Path

from PIL import Image, ImageChops


def audit(folder, require, neutral):
    def load(name):
        with Image.open(folder / ("paint_" + name + ".png")) as frame:
            return frame.convert("RGB")

    before, after = load("before"), load("after")
    profile, depth = load("profile"), load("depth")
    if len({im.size for im in (before, after, profile, depth)}) != 1:
        raise ValueError("Mismatched capture sizes")
    diff = ImageChops.difference(before, after)
    diff = ImageChops.lighter(ImageChops.lighter(diff.getchannel(0), diff.getchannel(1)),
                              diff.getchannel(2))
    if neutral and diff.getbbox():
        raise ValueError("Expected identical before and after frames")

    # The export stores log2(1 + distance) and distinguishes forward
    # surfaces from the steep water confirmed by the second depth test.
    z, _, water = depth.split()
    ids = profile.getchannel(0)
    solid = ImageChops.darker(z.point(lambda v: 255 if v else 0),
                              water.point(lambda v: 255 if v < 128 else 0))

    def classes(*values):
        return ImageChops.darker(solid, ids.point(lambda v: 255 if round(v * 8 / 255) in values else 0))

    groups = {
        "protected": classes(0),
        "forward": water.point(lambda v: 255 if 128 <= v <= 200 else 0),
        "falls": water.point(lambda v: 255 if v > 200 else 0),
        "rock": classes(2),
        "field": classes(3, 4, 5),
        "cast": classes(6, 7),
    }
    errors = []
    for name, mask in groups.items():
        histogram = diff.histogram(mask)
        count = sum(histogram)
        changed = sum(histogram[2:])
        print(f"{name:10} {count:9} pixels, {changed:9} changed by at least 2/255")
        if name in ("protected", "forward") and sum(histogram[1:]):
            errors.append(f"{name} pixels changed")
        if name in require and changed < 16:
            errors.append(f"No significant {name} response")
    if errors:
        raise ValueError(", ".join(errors))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="directory containing the four paint_*.png captures")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--neutral", action="store_true", help="require an exact bypass")
    selection.add_argument("--require", nargs="+", choices=("rock", "field", "cast", "falls"), default=[])
    args = parser.parse_args()
    audit(args.folder, args.require, args.neutral)

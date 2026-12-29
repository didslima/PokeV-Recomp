"""Audit the paired, same-pose HDR previews produced by WORLD_PAINT_DUMP."""

import argparse
from pathlib import Path

from PIL import Image, ImageChops


def audit(folder, require, neutral, unchanged=(), require_ink=()):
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
        # A channel encoded at <= 37/255 by bounce_view decodes below
        # 1/64 scene-linear even after half-UNORM rounding error.
        "deep": ImageChops.lighter(ImageChops.lighter(before.getchannel(0), before.getchannel(1)),
                                   before.getchannel(2)).point(lambda v: 255 if v <= 37 else 0),
        "protected": classes(0),
        "forward": water.point(lambda v: 255 if 128 <= v <= 170 else 0),
        "water": water.point(lambda v: 255 if 170 < v < 230 else 0),
        "falls": water.point(lambda v: 255 if v >= 230 else 0),
        "rock": classes(2),
        "field": classes(3, 4, 5),
        "cast": classes(6, 7),
        "body": classes(6),
        "skin": classes(7),
    }
    errors = []
    # The ink audit is optional for older captures. It holds actual line
    # pressure in R, the visible stencil in G, and cast coverage in B.
    if (folder / "paint_ink.png").exists():
        ink = load("ink")
        if ink.size != before.size:
            raise ValueError("Mismatched ink capture size")
        pressure, tags, category = ink.split()
        late = category.point(lambda v: 255 if v == 255 else 0)
        actors = category.point(lambda v: 255 if v >= 150 else 0)
        expected = ImageChops.lighter(groups["cast"], late)
        if ImageChops.difference(actors, expected).getbbox():
            errors.append("Unexpected actor coverage")
        actor_tags = tags.point(lambda v: 255 if v in (4, 5, 6, 7, 21, 22, 31) else 0)
        if ImageChops.subtract(late, actor_tags).getbbox():
            errors.append("Unrecognized late actor surface")
        groups["cast"] = actors
        # The crest can be drawn over a path after profiling; exclude that
        # path from scenery checks without excluding a single eye pixel.
        groups["field"] = ImageChops.subtract(groups["field"], late)
        groups["rock"] = ImageChops.subtract(groups["rock"], late)
        vegetation = ImageChops.subtract(classes(3, 5), late)
        world = ImageChops.subtract(classes(1, 2, 4), late)
        eligible = ImageChops.lighter(actors, world)
        if ImageChops.subtract(pressure, eligible).getbbox():
            errors.append("Unrecognized outline surface")
        if ImageChops.darker(pressure, vegetation).getbbox():
            errors.append("Vegetation received ink")
        for group, region in (("cast", actors), ("scenery", world), ("crest", late)):
            count = sum(pressure.histogram(region)[64:])
            print(f"ink {group:8} {count:8} pixels at or above 25% pressure")
            if group in require_ink and count < 16:
                errors.append(f"No visible {group} outlines")
    elif require_ink:
        errors.append("Missing paint_ink.png")
    for name, mask in groups.items():
        histogram = diff.histogram(mask)
        count = sum(histogram)
        changed = sum(histogram[2:])
        print(f"{name:10} {count:9} pixels, {changed:9} changed by at least 2/255")
        if (name in ("protected", "forward", "deep") or name in unchanged) and sum(histogram[1:]):
            errors.append(f"{name} pixels changed")
        if name in unchanged and count < 16:
            errors.append(f"Not enough {name} pixels to verify bypass")
        if name in require and changed < 16:
            errors.append(f"No significant {name} response")
    if errors:
        raise ValueError(", ".join(errors))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="directory containing the paint_*.png captures")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--neutral", action="store_true", help="require an exact bypass")
    groups = ("rock", "field", "cast", "body", "skin", "water", "falls")
    selection.add_argument("--require", nargs="+", choices=groups, default=[])
    parser.add_argument("--unchanged", nargs="+", choices=groups, default=[],
                        help="require each selected group to be visible and identical to the PT input")
    parser.add_argument("--require-ink", nargs="+", choices=("cast", "scenery", "crest"), default=[],
                        help="require visible outlines in the selected regions")
    args = parser.parse_args()
    audit(args.folder, args.require, args.neutral, args.unchanged, args.require_ink)

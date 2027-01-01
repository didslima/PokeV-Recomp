"""Build an opt-in lighting profile for known, unique HD texture slots.

python tools/surface_profiles.py Material-sets.csv textures/hd response.txt
Set LARECOMP_WORLD_SURFACES to the absolute output path before launching PT.
Positive response scales normal slope. Negative response sets roughness contrast,
followed by roughness midpoint, bias and minimum. Edit the text and relaunch.
"""
import argparse
import collections
import csv
from pathlib import Path
import re

# Normal slope, perceptual roughness contrast, pivot, bias, minimum.
PRESETS = {
    'paving': (1.85, 1.65, .56, -.055, .28),
    'rock': (1.7, 1.35, .68, .01, .42),
    'wood': (1.45, 1.45, .58, -.025, .32),
    'masonry': (1.55, 1.42, .65, -.02, .38),
    'earth': (1.45, 1.2, .70, .035, .5),
}


def classify(row):
    name = row['albedo_name'].lower()
    if not name.startswith(('objects_un_', 'ground_un_', 'region', 'plants_')):
        return None
    if re.search('glass|window|grass|flower|leaf|water|snow|metal|sign|screen|light|decal', name):
        return None
    if re.search('wood|plank|trunk|bark', name):
        return 'wood'
    if re.search('cliff|rock|boulder', name):
        return 'rock'
    if re.search('sand|soil|dirt|mud', name):
        return 'earth'
    if re.search('brick|wall|pillar|foundation|arch[0-9]', name):
        return 'masonry'
    if re.search('paving|tile|cobble|schoolyard|step[0-9]|c01ground|c01terrain', name):
        return 'paving'
    return None


def generate(rows, files):
    slots = ('normal_hash', 'roughness_candidate_hash')
    uses = collections.Counter(row[k] for row in rows for k in (*slots, 'albedo_hash', 'metal_candidate_hash', 'occlusion_hash'))
    for row in rows:
        kind = classify(row)
        if not kind:
            continue
        gain, contrast, pivot, bias, floor = PRESETS[kind]
        for k, response in zip(slots, (gain, -contrast)):
            h = row[k]
            if uses[h] == 1 and h in files and re.fullmatch('[a-f0-9]{16}', h):
                yield f'{h} {response} {pivot} {bias} {floor} # {kind} {row["albedo_name"]}'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('csv', 'hd', 'output'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    with args.csv.open(encoding='utf-8-sig', newline='') as f:
        rows = list(csv.DictReader(f))
    files = {p.stem for p in args.hd.iterdir() if p.suffix.lower() in ('.dds', '.png')}
    lines = sorted(generate(rows, files))
    args.output.write_text(''.join(line+'\n' for line in lines), encoding='utf-8')
    print(len(lines), 'profiled HD maps')

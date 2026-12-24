#!/usr/bin/env python3
"""The Nuzlocke mode's mark (F1 > Nuzlocke > Nuzlocke Watermark): from the original drawing to what the program carries.

    make_nuzlocke_mark.py <original.png>    trims it into docs/nuzlocke/watermark.png (512 x 512), then as below
    make_nuzlocke_mark.py                   docs/nuzlocke/watermark.png -> runtime/ui/nuzlocke_mark_image.h

The drawing is white on a transparent background, so only its opacity is kept: SIZE x SIZE bytes, drawn in white. Never drawn anew:
the empty margins are cut to a square around the drawing (its proportions stay) and it is made smaller. Needs Pillow; the
build doesn't (the header is in the repository)."""
import sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
PNG, HEADER, SIZE = ROOT / 'docs/nuzlocke/watermark.png', ROOT / 'runtime/ui/nuzlocke_mark_image.h', 128
FAINT = 32  # (less opaque than this isn't the drawing: the original has a haze of 1 - 7 of 255 out to its edge)

if len(sys.argv) > 1:
    alpha = Image.open(sys.argv[1]).convert('RGBA').getchannel('A')
    box = alpha.point(lambda v: 255 * (v >= FAINT)).getbbox()
    side = max(box[2] - box[0], box[3] - box[1])
    x, y = (box[0] + box[2] - side) / 2, (box[1] + box[3] - side) / 2
    alpha = alpha.point(lambda v: v if v >= 8 else 0).resize((512, 512), Image.LANCZOS, (x, y, x + side, y + side))
    PNG.parent.mkdir(parents=True, exist_ok=True)
    Image.merge('LA', (Image.new('L', alpha.size, 255), alpha)).save(PNG, optimize=True)
small = Image.open(PNG).convert('RGBA').getchannel('A').resize((SIZE, SIZE), Image.BOX).tobytes()
lines, line = [], ''
for v in small:
    if len(line) + 4 > 124:
        lines.append(line)
        line = ''
    line += f'{v},'
HEADER.write_text('#pragma once\n// Made by tools/make_nuzlocke_mark.py from docs/nuzlocke/watermark.png: do not edit. The opacity of the Nuzlocke mark, which is white\n'
                  f'#include <stdint.h>\n#define NUZLOCKE_MARK_SIZE {SIZE}\n'
                  'static const uint8_t kNuzlockeMark[NUZLOCKE_MARK_SIZE * NUZLOCKE_MARK_SIZE] = {\n' + '\n'.join(lines + [line]) + '\n};\n',
                  encoding='utf-8', newline='\n')

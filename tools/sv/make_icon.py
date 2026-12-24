"""PokeV-Recomp's icon: docs/icon/icon_1024.png (window icon at run time), docs/icon/icon.ico (the .exe's) and
docs/icon/icon.icns (macOS bundle), all rendered from docs/icon/icon.svg (edit the drawing there).
An original drawing: a "V" split between the two games' themes - a scaled, chipped, claw-marked scarlet blade among
ferns (the past) and a violet blade with circuit traces over a neon grid (the future). No game artwork, logo or
character. Needs Pillow and librsvg's rsvg-convert.
Usage: python tools/sv/make_icon.py
"""
import io
import os
import subprocess

from PIL import Image

ICON_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'docs', 'icon')


def main():
    png = subprocess.run(['rsvg-convert', '-w', '1024', '-h', '1024', os.path.join(ICON_DIR, 'icon.svg')],
                         check=True, stdout=subprocess.PIPE).stdout
    out = Image.open(io.BytesIO(png)).convert('RGBA')
    out.save(os.path.join(ICON_DIR, 'icon_1024.png'))
    out.save(os.path.join(ICON_DIR, 'icon.ico'), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128),
                                                       (256, 256)])
    out.save(os.path.join(ICON_DIR, 'icon.icns'))
    print('docs/icon/icon_1024.png, docs/icon/icon.ico, docs/icon/icon.icns')


if __name__ == '__main__':
    main()

"""The bold TrueType font the button labels are drawn with (prompt_textures.py): --font, else the first of a list of
well-known files, else the DejaVu Sans Bold the Linux package ships beside the helper (its last-resort font, as the
game's own text uses), else a DejaVu Sans / Liberation Sans Bold found under the system's font folders (the folder's
name differs by distribution: Debian dejavu/, Arch TTF/, Fedora dejavu-sans-fonts/). Standard library only; tested by
tools/test_zaprompts_font.py."""
import os

# in this order: the OS's own bold font, then DejaVu Sans Bold where the common distributions put it
KNOWN = [
    'C:/Windows/Fonts/arialbd.ttf',
    '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',  # Debian, Ubuntu
    '/usr/share/fonts/TTF/DejaVuSans-Bold.ttf',  # Arch
    '/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf',  # Fedora
    '/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf',  # older Fedora, openSUSE, Gentoo
    '/System/Library/Fonts/Supplemental/Arial Bold.ttf',
]
# searched under the font folders when none of KNOWN is there (the first name that is found, the first file by path)
NAMES = ('DejaVuSans-Bold.ttf', 'LiberationSans-Bold.ttf')
ROOTS = ['/usr/share/fonts', '/usr/local/share/fonts', os.path.expanduser('~/.local/share/fonts'),
         os.path.expanduser('~/.fonts')]
MAX_DEPTH = 4  # (/usr/share/fonts/<package>/<file> is 2 deep; the search stays short)


def _scan(root, names):
    """name -> the first file of that name under root (by path), down to MAX_DEPTH folders"""
    found = {}
    base = root.rstrip(os.sep).count(os.sep)
    for d, dirs, files in os.walk(root):
        if d.count(os.sep) - base >= MAX_DEPTH: dirs[:] = []
        dirs.sort()
        for n in sorted(files):
            if n in names and n not in found: found[n] = os.path.join(d, n)
    return found


def find_bold_font(explicit=None, known=None, roots=None, bundled=()):
    """-> a path, or None. explicit (--font) first; one that is not a file is passed over (a message on stderr).
    bundled: folders holding the font the package ships (tools/za/dist-linux.sh: DejaVuSans-Bold.ttf in the folder
    that holds zaprompts/), looked in after the well-known files and before the search of the system's folders."""
    known, roots = KNOWN if known is None else known, ROOTS if roots is None else roots
    if explicit:
        if os.path.isfile(explicit): return explicit
        import sys
        print(f'--font {explicit}: not a file, looking for another', file=sys.stderr)
    for f in known:
        if os.path.isfile(f): return f
    for d in bundled:
        f = os.path.join(d, NAMES[0])
        if os.path.isfile(f): return f
    found = {}
    for r in roots:
        if os.path.isdir(r):
            for n, p in _scan(r, NAMES).items(): found.setdefault(n, p)
    return next((found[n] for n in NAMES if n in found), None)


def missing_message(roots=None):
    roots = ROOTS if roots is None else roots
    return ('no bold font found: looked for ' + ' or '.join(NAMES) + ' in ' + ', '.join(roots) + '. Install DejaVu Sans '
            '(Fedora: dnf install dejavu-sans-fonts; Debian, Ubuntu: apt install fonts-dejavu-core; Arch: pacman -S '
            'ttf-dejavu) or pass --font <a bold .ttf file>')

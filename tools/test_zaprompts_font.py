"""The bold font zaprompts draws its labels with (tools/za/font_find.py, used by prompt_textures.py): Fedora's
dejavu-sans-fonts folder and the other distributions' places, an explicit --font, a missing font's message, and the
bold file picked over the regular one. Synthetic font folders in temporary directories: no font is read, and the
host's own fonts are not consulted (known / roots are passed in)."""
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/za'))
import font_find as ff


def touch(base, *parts):
    p = Path(base, *parts)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(b'\0')
    return str(p)


class FontFind(unittest.TestCase):
    def setUp(self):
        self._t = tempfile.TemporaryDirectory()
        self.d = self._t.name
        self.addCleanup(self._t.cleanup)

    def find(self, **kw):
        kw.setdefault('known', [])
        kw.setdefault('roots', [self.d])
        return ff.find_bold_font(**kw)

    def test_fedora_folder_is_found_by_the_search(self):
        want = touch(self.d, 'dejavu-sans-fonts', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(), want)

    def test_fedora_path_is_in_the_known_list(self):
        self.assertIn('/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf', ff.KNOWN)

    def test_existing_distribution_paths_are_kept(self):
        for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', '/usr/share/fonts/TTF/DejaVuSans-Bold.ttf',
                  'C:/Windows/Fonts/arialbd.ttf', '/System/Library/Fonts/Supplemental/Arial Bold.ttf'):
            self.assertIn(p, ff.KNOWN)
        self.assertEqual(ff.KNOWN.index('C:/Windows/Fonts/arialbd.ttf'), 0)  # (the order the old list had)

    def test_known_file_comes_first(self):
        a = touch(self.d, 'known', 'bold.ttf')
        touch(self.d, 'x', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(known=['/nonexistent/a.ttf', a]), a)

    def test_every_layout(self):
        for layout in (('truetype', 'dejavu'), ('TTF',), ('dejavu-sans-fonts',), ('dejavu',), ('a', 'b', 'c')):
            with self.subTest(layout=layout), tempfile.TemporaryDirectory() as root:
                want = touch(root, *layout, 'DejaVuSans-Bold.ttf')
                self.assertEqual(ff.find_bold_font(known=[], roots=[root]), want)

    def test_explicit_font_wins(self):
        mine = touch(self.d, 'mine', 'Custom-Bold.ttf')
        touch(self.d, 'dejavu-sans-fonts', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(explicit=mine), mine)

    def test_missing_explicit_font_falls_back_and_says_so(self):
        want = touch(self.d, 'dejavu-sans-fonts', 'DejaVuSans-Bold.ttf')
        with patch('sys.stderr') as err:
            self.assertEqual(self.find(explicit=os.path.join(self.d, 'nope.ttf')), want)
        self.assertTrue(any('nope.ttf' in str(c) for c in err.write.call_args_list))

    def test_explicit_folder_is_not_a_font(self):
        want = touch(self.d, 'dejavu-sans-fonts', 'DejaVuSans-Bold.ttf')
        with patch('sys.stderr'):
            self.assertEqual(self.find(explicit=self.d), want)

    def test_bundled_font_beats_the_search_but_not_a_known_file(self):
        touch(self.d, 'sys', 'DejaVuSans-Bold.ttf')
        pkg = touch(self.d, 'pkg', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(bundled=[os.path.join(self.d, 'nowhere'), os.path.join(self.d, 'pkg')]), pkg)
        known = touch(self.d, 'k', 'arial-bold.ttf')
        self.assertEqual(self.find(known=[known], bundled=[os.path.join(self.d, 'pkg')]), known)
        self.assertEqual(self.find(explicit=known, bundled=[os.path.join(self.d, 'pkg')]), known)

    def test_bundled_font_alone(self):
        pkg = touch(self.d, 'pkg', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(roots=[], bundled=[os.path.join(self.d, 'pkg')]), pkg)

    def test_the_package_layout(self):  # tools/za/dist-linux.sh: usr/bin/DejaVuSans-Bold.ttf, usr/bin/zaprompts/zaprompts
        pkg = touch(self.d, 'usr', 'bin', 'DejaVuSans-Bold.ttf')
        helper = Path(self.d, 'usr', 'bin', 'zaprompts')
        helper.mkdir()
        self.assertEqual(self.find(roots=[], bundled=[os.path.join(helper, '..')]), os.path.join(helper, '..', 'DejaVuSans-Bold.ttf'))
        self.assertTrue(os.path.samefile(os.path.join(helper, '..', 'DejaVuSans-Bold.ttf'), pkg))

    def test_only_bold_files_are_picked(self):
        for n in ('DejaVuSans.ttf', 'DejaVuSans-Oblique.ttf', 'DejaVuSansMono-Bold.ttf', 'LiberationSans-Regular.ttf'):
            touch(self.d, 'f', n)
        self.assertIsNone(self.find())
        want = touch(self.d, 'f', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(), want)

    def test_dejavu_preferred_over_liberation_wherever_each_is(self):
        touch(self.d, 'a', 'LiberationSans-Bold.ttf')
        want = touch(self.d, 'z', 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(), want)
        with tempfile.TemporaryDirectory() as other:  # (and Liberation when there is no DejaVu)
            lib = touch(other, 'liberation-sans-fonts', 'LiberationSans-Bold.ttf')
            self.assertEqual(ff.find_bold_font(known=[], roots=[other]), lib)

    def test_roots_are_searched_in_order_per_name(self):
        r1, r2 = Path(self.d, 'r1'), Path(self.d, 'r2')
        a = touch(r1, 'DejaVuSans-Bold.ttf')
        touch(r2, 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(roots=[str(r1), str(r2)]), a)

    def test_search_is_bounded(self):
        touch(self.d, *(['d'] * (ff.MAX_DEPTH + 2)), 'DejaVuSans-Bold.ttf')
        self.assertIsNone(self.find())
        want = touch(self.d, *(['d'] * (ff.MAX_DEPTH - 1)), 'DejaVuSans-Bold.ttf')
        self.assertEqual(self.find(), want)

    def test_no_font(self):
        self.assertIsNone(self.find())
        self.assertIsNone(self.find(roots=[os.path.join(self.d, 'no-such-folder')]))

    def test_missing_message_is_useful(self):
        m = ff.missing_message(roots=['/a', '/b'])
        for want in ('no bold font found', 'DejaVuSans-Bold.ttf', '/a, /b', 'dejavu-sans-fonts', 'fonts-dejavu-core',
                     '--font'):
            self.assertIn(want, m)

    def test_prompt_textures_uses_it(self):
        src = (ROOT / 'tools/za/prompt_textures.py').read_text(encoding='utf-8')
        self.assertIn('font_find.find_bold_font(args.font, bundled=', src)
        self.assertIn('font_find.missing_message()', src)
        self.assertNotIn('FONTS = [', src)
        self.assertIn("'font_find'", (ROOT / 'tools/zaprompts.spec').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()

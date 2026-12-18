#!/usr/bin/env python3
"""tools/za/sv_zukan_units.py (zaprompts --zukan-units): the message file codec and the metric English it writes.
With ZUKAN_MSG=<dir holding the extracted <language>_zkn_{height,weight}.dat, the 20 message files> (game files:
never committed) it also checks the real ones: each decodes and encodes back byte for byte, and every metric English
line has the same number as German's (0,7 m -> 0.7 m), so the Korean source agrees with another metric language.
    python3 tools/test_sv_zukan_units.py
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), 'za'))
import sv_zukan_units as szu  # noqa: E402


def lines(*ss): return [([ord(c) for c in s] + [0] if s else [0], 0) for s in ss]


def main():
    assert szu.fnv1a64('') == 0xCBF29CE484222645
    assert szu.path('English', 'zkn_height') == 'message/dat/English/common/zkn_height.dat'
    eng = lines('', '2\'4"', '15.2 lbs.', '78\'9"+', '???\'??"')
    d = szu.encode(eng)
    assert d[:2] == b'\1\0' and szu.decode(d) == eng and szu.encode(szu.decode(d)) == d
    assert len(d) % 4 == 0
    out = szu.metric_english(szu.decode(szu.encode(lines('', '0.7m', '6.9kg', '24.0m~', '???.?m'))), szu.decode(d))
    assert [szu.text(cs) for cs, _ in out] == ['', '0.7 m', '6.9 kg', '24.0 m+', '???.? m'], out
    for bad in (lines('0.7m'), lines('', '7 m', '1', '2', '3'), lines('', '0.7ft', '1', '2', '3'), lines('', 'abc', 'x', 'y', 'z')):
        try:
            szu.metric_english(bad, szu.decode(d))
        except ValueError:
            continue
        raise AssertionError(f'accepted {bad}')
    files = {(l, k): d for l in szu.LANGS for k in szu.KINDS}
    files[szu.METRIC_SOURCE, 'zkn_height'] = files[szu.METRIC_SOURCE, 'zkn_weight'] = szu.encode(
        lines('', '0.7m', '6.9kg', '24.0m~', '???.?m'))
    made = szu.make(files)
    assert len(made) == 2 * len(szu.LANGS)
    assert set(made) >= {'metric/romfs/message/dat/English/common/zkn_height.dat',
                         'imperial/romfs/message/dat/German/common/zkn_weight.dat'}
    assert not any(p.startswith('imperial/') and '/English/' in p for p in made)
    n = 6

    real = os.environ.get('ZUKAN_MSG')
    if real:
        got = {}
        for l in szu.LANGS:
            for k in szu.KINDS:
                with open(os.path.join(real, f'{l}_{k}.dat'), 'rb') as f: got[l, k] = f.read()
                assert szu.encode(szu.decode(got[l, k])) == got[l, k], (l, k)
                n += 1
        made = szu.make(got)
        for k in szu.KINDS:
            metric = szu.decode(made[f'metric/romfs/{szu.path("English", k)}'])
            german = szu.decode(got['German', k])
            assert len(metric) == len(german) == len(szu.decode(got['English', k]))
            for (mc, _), (gc, _) in zip(metric, german):
                m, g = szu.text(mc), szu.text(gc).replace(',', '.').removeprefix('\u2267 ')  # (German: '≧ 24.0 m')
                assert m.split(' ')[0] == g.split(' ')[0].rstrip('mkg~+'), (k, m, g)
                n += 1
    print(f'{n} sv_zukan_units cases passed' + ('' if real else ' (ZUKAN_MSG unset: no game files checked)'))


if __name__ == '__main__':
    main()

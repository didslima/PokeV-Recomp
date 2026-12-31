"""Native settings regression checks; no game files or player settings are used."""
import os
from pathlib import Path
import platform
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def sdl3_flags():
    arch = 'aarch64' if platform.machine() in ('arm64', 'aarch64') else 'x86_64'
    candidates = [
        ROOT / f'build/linux/{arch}/deps',
        ROOT / 'build/deps-linux',
        ROOT / 'build/deps',
        ROOT / 'build/deps-win',
        Path('/opt/homebrew/opt/sdl3'),
        Path('/usr/local/opt/sdl3'),
    ]
    cflags, ldflags = [], []
    for prefix in candidates:
        if (prefix / 'include/SDL3').is_dir():
            cflags.append(f'-I{prefix / "include"}')
            lib = prefix / 'lib'
            if lib.is_dir() and any(lib.glob('*SDL3*')):
                ldflags.append(f'-L{lib}')
                if os.name != 'nt':
                    ldflags.append(f'-Wl,-rpath,{lib}')
            break
    ldflags.append('-lSDL3')
    if sys.platform == 'darwin':
        ldflags += ['-framework', 'CoreFoundation']
    return cflags, ldflags


with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)
    exe = directory / ('settings-test.exe' if os.name == 'nt' else 'settings-test')
    sdl_cflags, sdl_ldflags = sdl3_flags()
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-Iruntime'] + sdl_cflags +
                   ['runtime/settings.c', 'runtime/cosmetic_colour.c', 'tools/test_settings.c', '-o', str(exe), '-lm'] +
                   sdl_ldflags,
                   cwd=ROOT, check=True)
    paths = directory / 'folders.ini'
    # Parse, normalize and persist all five controls twice using the native parser.
    for raw, expected in [
            ('', ('off', 1, 35, 100, 0)),
            ('pt_look = painted\npt_paths = 3\npt_relief_mm = 12\npt_paint_percent = 60\npt_rr = 1\n',
             ('painted', 3, 12, 60, 1)),
            ('pt_look = realistic\npt_relief_mm = 70\n', ('realistic', 1, 70, 100, 0)),
            ('pt_look = invalid\npt_paths = 0\npt_relief_mm = 90\npt_paint_percent = 101\npt_rr = 2\n',
             ('off', 1, 35, 100, 0))]:
        paths.write_text(raw)
        for _ in range(2):
            subprocess.run([str(exe), 'save-pt'], env=dict(os.environ, LARECOMP_SETTINGS=str(paths)), check=True)
            lines = paths.read_text().splitlines()
            for key, value in zip(('look', 'paths', 'relief_mm', 'paint_percent', 'rr'), expected):
                assert f'pt_{key} = {value}' in lines, (key, lines)
    paths.write_text("game_dir_violet = /SSD A/Violet\ngame_dir_scarlet = /SSD B/Scarlet\n")
    for _ in range(2):
        subprocess.run([str(exe), 'install-dirs'], env=dict(os.environ, LARECOMP_SETTINGS=str(paths)), check=True)
    cases = [(setting, {}, code) for setting, code in
             [('zh-CN', 'zh-Hans'), ('zh-TW', 'zh-Hant'), ('zh-Hans', 'zh-Hans'),
              ('zh-Hant', 'zh-Hant'), ('en-US', 'en-US'), ('ja', 'ja'), ('unknown', 'en-US')]]
    if sys.platform.startswith('linux'):
        for locale in ['zh_CN.UTF-8', 'zh_SG.UTF-8', 'zh-Hans', 'zh-Hans-HK', 'zh_Hans_CN', 'zh']:
            cases.append(('auto', {'LC_ALL': locale}, 'zh-Hans'))
        for locale in ['zh_TW.UTF-8', 'zh_HK.UTF-8', 'zh_MO.UTF-8', 'zh-HK', 'zh-MO',
                       'zh-Hant', 'zh-Hant-TW', 'zh_Hant_CN', 'zh_hant', 'zh_hk.UTF-8']:
            cases.append(('auto', {'LC_ALL': locale}, 'zh-Hant'))
        cases += [('auto', {'LC_MESSAGES': 'zh_HK.UTF-8', 'LANG': 'zh_CN.UTF-8'}, 'zh-Hant'),
                  ('auto', {'LANG': 'zh_MO.UTF-8'}, 'zh-Hant'),
                  ('auto', {'LC_ALL': 'zh_CN.UTF-8', 'LC_MESSAGES': 'zh_HK.UTF-8'}, 'zh-Hans'),
                  ('auto', {'LC_ALL': 'ja_JP.UTF-8'}, 'ja'), ('auto', {'LC_ALL': 'C'}, 'en-US')]
    count = 0
    for newline in ['\n', '\r\n']:
        for setting, locale, code in cases:
            for seed in ['Regression seed', '']:
                ini = directory / 'test.ini'
                lines = [f'language = {setting}', 'aspect = original', 'upscaler = bilinear',
                         'prompts = xbox', 'volume = 1.25', 'volume =', 'language =', f'rando_seed = {seed}']
                ini.write_bytes((newline.join(lines) + newline).encode())
                env = dict(os.environ, LARECOMP_SETTINGS=str(ini), LC_ALL='', LC_MESSAGES='', LANG='C')
                env.update(locale)
                subprocess.run([str(exe), code, seed], env=env, check=True, capture_output=True)
                saved = ini.read_text()
                expected = 'auto' if setting in ['auto', 'unknown'] else code
                assert f'language = {expected}\n' in saved
                assert f'rando_seed = {seed}\n' in saved
                count += 1
    # the upscaler's default follows the GPU until the player picks one (settings_resolve_defaults)
    for lines, mode in [(['upscaler = auto'], 'upscaler-auto'), (['volume = 1'], 'upscaler-auto'),
                        (['upscaler = fsr1'], 'upscaler-chosen'), (['upscaler = metalfx'], 'upscaler-chosen')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), mode], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True, capture_output=True)
        if mode == 'upscaler-auto':
            assert 'upscaler = auto\n' in ini.read_text()
        count += 1
    # likewise the resolution: Match display until the player picks one (also on integrated GPUs); a saved one is kept
    for lines, mode, saved in [(['resolution = auto'], 'res-auto', 'auto'), (['volume = 1'], 'res-auto', 'auto'),
                               (['resolution = match'], 'res-chosen', 'match'), (['resolution = 1x'], 'res-chosen', '1x'),
                               (['resolution = 75%'], 'res-chosen', '75%'), (['resolution = dynamic'], 'res-chosen', 'dynamic')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        env = dict(os.environ, LARECOMP_SETTINGS=str(ini))
        env.pop('LARECOMP_INTEGRATED', None)
        subprocess.run([str(exe), mode], env=env, check=True, capture_output=True)
        assert f'resolution = {saved}\n' in ini.read_text(), (lines, ini.read_text())
        count += 1
    # Cosmetics colour rows (shared palette): older names map onto it, Custom is a hex value, unknown -> Default
    ini = directory / 'test.ini'
    ini.write_text('tunic = Yellow\nhearts = Pink\nhair = #12ab34\nshield = Sparkly\nskin = Random\n')
    subprocess.run([str(exe), 'colours'], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True, capture_output=True)
    saved = ini.read_text()
    for line in ['tunic = Gold', 'hearts = Pink', 'hair = #12AB34', 'shield = Default', 'skin = Random']:
        assert line + '\n' in saved, (line, saved)
    count += 1
    # the Randomizer tab's New seed options: an older file without the key stays without it (the defaults)
    for lines, value in [(['rando_options = 50000-00004-20000-40G20-04000-0G11R', 'rando_seed = X'],
                          '50000-00004-20000-40G20-04000-0G11R'), (['rando_seed = X'], '')]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(exe), 'rando-options', value], env=dict(os.environ, LARECOMP_SETTINGS=str(ini)), check=True,
                       capture_output=True)
        saved = ini.read_text()
        assert (f'rando_options = {value}\n' in saved) if value else 'rando_options' not in saved, saved
        count += 1
    # World detail's five parts (settings.c settings_world_sync): an older file's world_detail is every part's level, the
    # buildings follow the far objects when not set, world_detail becomes the highest part; parts round-trip; values out
    # of range clamp (1-16; a part's 0 or below: not set)
    parts = ['far_objects', 'land', 'models', 'trees', 'buildings']
    for lines, want in [
            ([], [1, 1, 1, 1, 1, 1]),                                              # no World detail at all: the game's
            (['world_detail = 3'], [3, 3, 3, 3, 3, 3]),                            # a file from before the parts
            (['world_detail = 2', 'world_detail_far_objects = 4'], [4, 2, 2, 2, 4, 4]),  # buildings follow far objects
            (['world_detail = 2', 'world_detail_far_objects = 4', 'world_detail_buildings = 1'], [4, 2, 2, 2, 1, 4]),
            (['world_detail = 4'] + [f'world_detail_{p} = {v}' for p, v in zip(parts, [2, 1, 3, 1, 4])], [2, 1, 3, 1, 4, 4]),
            (['world_detail = 3'] + [f'world_detail_{p} = 0' for p in parts], [3, 3, 3, 3, 3, 3]),  # 6c9199a's "As World detail"
            (['world_detail = 99'], [16, 16, 16, 16, 16, 16]),                     # out of range: clamped
            (['world_detail = -2'], [1, 1, 1, 1, 1, 1]),
            (['world_detail = 2', 'world_detail_land = -5', 'world_detail_models = 40', 'world_detail_trees = x'],
             [2, 2, 16, 2, 2, 16]),
    ]:
        ini = directory / 'test.ini'
        ini.write_text('\n'.join(lines) + '\n')
        env = dict(os.environ, LARECOMP_SETTINGS=str(ini))
        for _ in range(2):  # (then again from what it saved: the round trip)
            r = subprocess.run([str(exe), 'world'] + [str(v) for v in want], env=env, capture_output=True, text=True)
            assert r.returncode == 0, (lines, want, r.stderr)
            saved = ini.read_text()
            assert f'world_detail = {want[5]}\n' in saved, saved
            for p, v in zip(parts, want):
                assert f'world_detail_{p} = {v}\n' in saved, (p, v, saved)
            count += 1
    ini = directory / 'fg.ini'
    env = dict(os.environ, LARECOMP_SETTINGS=str(ini))
    for value, before, after in [('', '0', '1'), ('fsr3', '1', '0'), ('1', '1', '0'), ('dlss', '2', '1'), ('off', '0', '2'), ('unknown', '0', '0')]:
        ini.write_text('temporal_aa = fsr2\n' + (f'frame_generation = {value}\n' if value else ''))
        subprocess.run([str(exe), 'fg-toggle', before, after], env=env, check=True)
        saved = ini.read_text()
        assert 'temporal_aa = fsr2\n' in saved
        assert 'frame_generation = ' + ('off', 'fsr3', 'dlss')[int(after)] + '\n' in saved
        count += 1
    # Generic networking toggle persistence: fresh install defaults to net_enabled = 0, toggles 1 -> 0 cleanly,
    # and never persists auth tokens/credentials into larecomp.ini.
    ini = directory / 'net_toggle.ini'
    if ini.exists():
        ini.unlink()
    env = dict(os.environ, LARECOMP_SETTINGS=str(ini))
    # Fresh file (absent): default is 0; save 0 -> stays 0
    subprocess.run([str(exe), 'net-toggle', '0', '0'], env=env, check=True, capture_output=True)
    saved = ini.read_text()
    assert 'net_enabled = 0\n' in saved, saved
    # Toggle ON (0 -> 1)
    subprocess.run([str(exe), 'net-toggle', '0', '1'], env=env, check=True, capture_output=True)
    saved = ini.read_text()
    assert 'net_enabled = 1\n' in saved, saved
    # Reload confirms 1, toggle OFF (1 -> 0)
    subprocess.run([str(exe), 'net-toggle', '1', '0'], env=env, check=True, capture_output=True)
    saved = ini.read_text()
    assert 'net_enabled = 0\n' in saved, saved
    for forbidden in ('nex_token', 'access_token', 'refresh_token', 'nx2.'):
        assert forbidden not in saved, (forbidden, saved)
    count += 3
    # Shiny Cheats' runtime options (larecomp.ini): absent = both off; each one persists without touching the other
    ini = directory / 'shiny_toggles.ini'
    if ini.exists():
        ini.unlink()
    env = dict(os.environ, LARECOMP_SETTINGS=str(ini))
    for want, new in ((0, 0), (0, 2), (2, 3), (3, 1), (1, 0)):
        subprocess.run([str(exe), 'shiny-toggles', str(want), str(new)], env=env, check=True, capture_output=True)
        saved = ini.read_text()
        assert f'sv_higher_shiny_rate = {new & 1}\n' in saved and f'sv_tera_raid_shiny = {(new >> 1) & 1}\n' in saved, saved
        count += 1
    # Per-game Higher Shiny Rate isolation (Violet vs Scarlet), deterministic legacy sync, and migration cases
    ini_slots = directory / 'shiny_slots.ini'
    if ini_slots.exists():
        ini_slots.unlink()
    env_slots = dict(os.environ, LARECOMP_SETTINGS=str(ini_slots))
    for want, new in ((0, 0), (0, 1), (1, 1), (1, 2), (2, 3), (3, 0), (0, 0)):
        subprocess.run([str(exe), 'shiny-slots', str(want), str(new)], env=env_slots, check=True, capture_output=True)
        saved = ini_slots.read_text()
        exp_v = new & 1
        exp_s = (new >> 1) & 1
        exp_legacy = 1 if (exp_v or exp_s) else 0
        assert f'sv_higher_shiny_rate = {exp_legacy}\n' in saved, saved
        assert f'sv_higher_shiny_rate_violet = {exp_v}\n' in saved, saved
        assert f'sv_higher_shiny_rate_scarlet = {exp_s}\n' in saved, saved
        count += 1
    # Legacy-only migration: sv_higher_shiny_rate = 1 seeds both slots; turning both off clears legacy key too
    ini_slots.write_text('sv_higher_shiny_rate = 1\n')
    subprocess.run([str(exe), 'shiny-slots', '3', '1'], env=env_slots, check=True, capture_output=True)
    assert 'sv_higher_shiny_rate = 1\n' in ini_slots.read_text()
    subprocess.run([str(exe), 'shiny-slots', '1', '0'], env=env_slots, check=True, capture_output=True)
    saved = ini_slots.read_text()
    assert 'sv_higher_shiny_rate = 0\n' in saved and 'sv_higher_shiny_rate_violet = 0\n' in saved and 'sv_higher_shiny_rate_scarlet = 0\n' in saved
    subprocess.run([str(exe), 'shiny-slots', '0', '0'], env=env_slots, check=True, capture_output=True)
    # Partial migration: legacy=1 + violet explicitly 0 (scarlet absent) -> violet=0, scarlet=1
    ini_slots.write_text('sv_higher_shiny_rate = 1\nsv_higher_shiny_rate_violet = 0\n')
    subprocess.run([str(exe), 'shiny-slots', '2', '2'], env=env_slots, check=True, capture_output=True)
    # Partial migration: legacy=1 + scarlet explicitly 0 (violet absent) -> violet=1, scarlet=0
    ini_slots.write_text('sv_higher_shiny_rate = 1\nsv_higher_shiny_rate_scarlet = 0\n')
    subprocess.run([str(exe), 'shiny-slots', '1', '1'], env=env_slots, check=True, capture_output=True)
    # Legacy global=1 while BOTH slots explicitly 0 -> never accidentally enables either slot
    ini_slots.write_text('sv_higher_shiny_rate = 1\nsv_higher_shiny_rate_violet = 0\nsv_higher_shiny_rate_scarlet = 0\n')
    subprocess.run([str(exe), 'shiny-slots', '0', '0'], env=env_slots, check=True, capture_output=True)
    assert 'sv_higher_shiny_rate = 0\n' in ini_slots.read_text()
    count += 6
    # Per-game 5-tier Higher Shiny Rate isolation + v0.26.0 global sv_shiny_rate migration
    ini_rates = directory / 'shiny_rates.ini'
    if ini_rates.exists():
        ini_rates.unlink()
    env_rates = dict(os.environ, LARECOMP_SETTINGS=str(ini_rates))
    # Fresh install: both 1 (1/4096); set Violet=8 (1/512), Scarlet=64 (1/64)
    subprocess.run([str(exe), 'shiny-rates', '1', '1', '8', '64'], env=env_rates, check=True, capture_output=True)
    saved = ini_rates.read_text()
    assert 'sv_shiny_rate_violet = 8\n' in saved and 'sv_shiny_rate_scarlet = 64\n' in saved, saved
    # Reload confirms independent tiers; turn Violet off (1), set Scarlet to 2 (1/2048)
    subprocess.run([str(exe), 'shiny-rates', '8', '64', '1', '2'], env=env_rates, check=True, capture_output=True)
    saved = ini_rates.read_text()
    assert 'sv_higher_shiny_rate_violet = 0\n' in saved and 'sv_higher_shiny_rate_scarlet = 1\n' in saved, saved
    assert 'sv_shiny_rate_violet = 1\n' in saved and 'sv_shiny_rate_scarlet = 2\n' in saved, saved
    # Reload confirms Violet=1, Scarlet=2
    subprocess.run([str(exe), 'shiny-rates', '1', '2', '4', '1'], env=env_rates, check=True, capture_output=True)
    # Legacy v0.26.0 migration: global sv_higher_shiny_rate = 1 & sv_shiny_rate = 8 seeds both slots to 8
    ini_rates.write_text('sv_higher_shiny_rate = 1\nsv_shiny_rate = 8\n')
    subprocess.run([str(exe), 'shiny-rates', '8', '8', '8', '4'], env=env_rates, check=True, capture_output=True)
    # Partial migration: legacy global sv_shiny_rate = 4, violet explicitly 64 -> violet=64, scarlet=4
    ini_rates.write_text('sv_higher_shiny_rate = 1\nsv_shiny_rate = 4\nsv_shiny_rate_violet = 64\n')
    subprocess.run([str(exe), 'shiny-rates', '64', '4', '64', '4'], env=env_rates, check=True, capture_output=True)
    # Clamping out-of-range persisted rates (1..4096)
    ini_rates.write_text('sv_higher_shiny_rate = 1\nsv_shiny_rate_violet = 99999\nsv_shiny_rate_scarlet = 2\n')
    subprocess.run([str(exe), 'shiny-rates', '4096', '2', '1', '1'], env=env_rates, check=True, capture_output=True)
    count += 6
    ini.write_text('units = furlongs\n')  # Pokédex units: unknown -> auto, then each value written and read back
    for want, new in ((0, 1), (1, 2), (2, 0), (0, 0)):
        subprocess.run([str(exe), 'units', str(want), str(new)], env=env, check=True, capture_output=True)
        saved = ini.read_text()
        assert f"units = {('auto', 'imperial', 'metric')[new]}\n" in saved and f'units_asked = {int(new != 0)}\n' in saved, saved
        count += 1
    ini.write_text('battle_tower_mode = 9\n')  # Battle Tower: absent -> off, an unknown difficulty -> the climb
    for want, new in ((('0', '0'), ('1', '4')), (('1', '4'), ('0', '2')), (('0', '2'), ('0', '0'))):
        subprocess.run([str(exe), 'tower', *want, *new], env=env, check=True, capture_output=True)
        count += 1
    ini.write_text('show_fps = 0\n')  # the Nuzlocke mark: absent (an older file) -> on, then kept from one run to the next
    for want, new in ((1, 0), (0, 0), (0, 1), (1, 1)):
        subprocess.run([str(exe), 'nuzlocke-mark', str(want), str(new)], env=env, check=True, capture_output=True)
        assert f'nuzlocke_watermark = {new}\n' in ini.read_text()
        count += 1
    ini.write_text('water_reflection_method = 2\n')  # an older file keeps the hybrid fallback
    for want, new in ((0, 1), (1, 0), (0, 0)):
        subprocess.run([str(exe), 'planar-only', str(want), str(new)], env=env, check=True, capture_output=True)
        assert f'planar_only = {new}\n' in ini.read_text()
        count += 1
    ini.write_text('show_fps = 0\n')  # the Judge with numbers: absent -> off, then kept
    for want, new in ((0, 1), (1, 1), (1, 0), (0, 0)):
        subprocess.run([str(exe), 'iv-judge', str(want), str(new)], env=env, check=True, capture_output=True)
        assert f'sv_iv_judge = {new}\n' in ini.read_text()
        count += 1
    ini.write_text('show_fps = 0\n')  # trade evolutions by level: absent -> off, then kept
    for want, new in ((0, 1), (1, 1), (1, 0), (0, 0)):
        subprocess.run([str(exe), 'trade-evo', str(want), str(new)], env=env, check=True, capture_output=True)
        assert f'sv_trade_evo_level = {new}\n' in ini.read_text()
        count += 1
    print(f'{count} parser, locale, upscaler / resolution default and roundtrip cases passed (LF/CRLF, empty/nonempty seeds)')

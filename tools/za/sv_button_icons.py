"""Scarlet / Violet's button icons, for prompt_textures.py: their names, how each one keeps its label, and the name the
runtime looks a texture up by. (The game's fonts have no button glyphs: the icons inside its texts are these too.)

Three ways a label is stored:
  two channels  BC5 (^t), the _52px ones: green = the button's shape, red = white with the label cut out - what
                prompt_textures.py relabel() draws on
  coverage, G   BC5 (^t): the label is a hole in the green shape (icon_key_a_00, the title's "PRESS (A) BUTTON")
  coverage, R   BC4 (^s), most of them: the same with the one channel it has
The coverage ones are split into the first kind (split), relabelled, and joined again (join)."""
import re
import struct

import numpy as np

BC4, BC5 = 0x1d01, 0x1e01
_BUTTONS = {'a': 'a', 'b': 'b', 'x': 'x', 'y': 'y', 'l': 'l', 'r': 'r', 'zl': 'zl', 'zr': 'zr', 'plus': 'plus', 'minus': 'minus',
            'lr': 'l|r', 'zlzr': 'zl|zr', 'stick_l': 'ls', 'stick_r': 'rs', 'stick_l_push': 'lstick', 'stick_r_push': 'rstick',
            'left': 'left', 'up': 'up', 'tenkey_up': 'up', 'tenkey_down': 'down', 'tenkey_left': 'left',
            'tenkey_right': 'right', 'tenkey_lr': 'left|right', 'tenkey_updown': 'up|down'}
_NAME = re.compile(r'^icon_key_(\w+?)(?:_(?:32|40|52)px|_fill)?_00\^[st]$')
_OTHERS = {'grptext_title_pressbutton_00^t': 'a', 'hud_button_guide_icon_key_l_push_00^t': 'l'}


def button_of(name):
    """the Switch input an icon stands for ('a', 'l|r' = two side by side), None = not a button's (icon_key_cap, the
    stick without a letter, the club room's padlock clubmenu_keyicon)"""
    m = _NAME.match(name)
    return _BUTTONS.get(m.group(1)) if m else _OTHERS.get(name)


def tex_hash_full(p):
    """runtime/nvn/tex_hash.h tex_hash_full: the runtime's name for a texture's bytes. (The icons were named by the
    hash before that one, hash_full, and the runtime found none of them.)"""
    M, P, n = (1 << 64) - 1, 0x100000001B3, len(p)
    h = [0x9E3779B97F4A7C15 ^ n, 0xC2B2AE3D27D4EB4F, 0x165667B19E3779F9, 0x27D4EB2F165667C5,
         0x85EBCA77C2B2AE63, 0xFF51AFD7ED558CCD, 0xC4CEB9FE1A85EC53, 0x94D049BB133111EB]
    end = n // 64 * 64
    for v in struct.iter_unpack('<8Q', p[:end]):
        for k in range(8):
            x = ((h[k] ^ v[k]) * P) & M
            h[k] = x ^ (x >> 29)
    r = 0
    for x in h:
        r = ((r ^ x) * 0x9E3779B97F4A7C15) & M
        r ^= r >> 32
    for b in p[end:]: r = ((r ^ b) * P) & M
    return r ^ (r >> 31)


def coverage_channel(img, fmt):
    """0 / 1 = the channel with the label as a hole in it, None = the two-channel kind"""
    if fmt == BC4: return 0
    # (a hole in the green, not at its border: only the coverage kind has one)
    return 1 if _enclosed(img[:, :, 1] <= 0.5).any() else None


def _enclosed(empty):
    """the parts of `empty` that don't reach the image's border"""
    out = np.zeros(empty.shape, bool)
    out[0], out[-1], out[:, 0], out[:, -1] = empty[0], empty[-1], empty[:, 0], empty[:, -1]
    while True:
        g = out.copy()
        g[1:] |= out[:-1]; g[:-1] |= out[1:]; g[:, 1:] |= out[:, :-1]; g[:, :-1] |= out[:, 1:]
        g &= empty
        if (g == out).all(): return empty & ~out
        out = g


def split(cov, only=None):
    """HxW coverage -> HxWx2 (label, shape) as relabel() takes it. only: a bool mask, the one button among other
    things with holes in them (the title's words)"""
    holes = _enclosed(cov <= 0.5)
    if only is not None: holes &= only
    near = holes.copy()  # (with the label's soft edge, one pixel around)
    for _ in range(1):
        g = near.copy()
        g[1:] |= near[:-1]; g[:-1] |= near[1:]; g[:, 1:] |= near[:, :-1]; g[:, :-1] |= near[:, 1:]
        near = g
    return np.stack([np.where(near, cov, 1.0), np.where(near, 1.0, cov)], axis=2).astype(np.float32)


def title_button(cov, components):
    """the title's (A) among the words: the tallest part, as a mask over its box"""
    parts = components(cov > 0.5)
    c = max(parts, key=lambda p: (np.ptp(p[:, 0]), len(p)))
    m = np.zeros(cov.shape, bool)
    m[c[:, 0].min():c[:, 0].max() + 1, c[:, 1].min():c[:, 1].max() + 1] = True
    return m


def join(rgba, ch):
    """relabel()'s picture (R label, G shape) -> the coverage in channel `ch`. The green kind's red is its colour, white
    in the title's button and unseen elsewhere: left to the caller's (join only fills the coverage)"""
    a = rgba.astype(np.uint16)
    out = np.zeros_like(rgba)
    out[:, :, ch] = (a[:, :, 0] * a[:, :, 1] + 127) // 255
    out[:, :, 3] = 255
    return out

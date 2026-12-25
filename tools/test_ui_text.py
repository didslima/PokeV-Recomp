"""Our screens' Simplified Chinese and Spanish (runtime/ui_text.c): every TR() / UI_TR() line has a row, no row is left over from a
line that changed, the %s / %d agree, and the bundled font (third_party/fonts/NotoSansSC) has every character. The lookup
and the system's language (runtime/settings.c) are compiled and run. No game files, SDL or ImGui needed."""
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
SKIP = re.compile(r'(?:\s|//[^\n]*(?:\n|$)|\\\n)*')
LIT = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
ESC = {'n': b'\n', 't': b'\t', '"': b'"', '\\': b'\\', 'r': b'\r', "'": b"'", '0': b'\0'}


def decode(raw):
    out = re.sub(rb'\\(?:x([0-9a-fA-F]{2})|(.))',
                 lambda m: bytes([int(m[1], 16)]) if m[1] else ESC.get(m[2].decode(), m[2]), raw.encode())
    return out.decode('utf-8', 'replace')


def literal(s, i):
    """the string literals side by side at i, joined: (text or None, where they end)"""
    out = None
    while True:
        i = SKIP.match(s, i).end()
        m = LIT.match(s, i)
        if not m:
            return out, i
        out, i = (out or '') + decode(m[1]), m.end()


def specs(s):
    return re.findall(r'%(?:%|[-+0-9.*]*(?:hh|h|ll|l|j|z|t)?[a-zA-Z])', s)


sources = {p: p.read_text(encoding='utf-8') for d in ('runtime/ui', 'runtime/hle') for p in sorted((ROOT / d).rglob('*'))
           if p.is_file() and p.suffix in ('.c', '.h', '.mm', '.cpp')}
table_src = (ROOT / 'runtime/ui_text.c').read_text(encoding='utf-8')
table, spanish = {}, {}
i = table_src.index('T[] = {') + 7
while True:
    i = SKIP.match(table_src, i).end()
    if table_src[i] != '{':
        break
    en, i = literal(table_src, i + 1)
    assert table_src[i] == ',', en
    zh, i = literal(table_src, i + 1)
    assert table_src[i] == ',', en
    es, i = literal(table_src, i + 1)
    assert table_src[i] == '}' and en and zh and es, en
    assert en not in table, f'two rows for {en!r}'
    table[en], spanish[en] = zh, es
    i = SKIP.match(table_src, i + 1).end() + 1
assert len(table) > 600

wrong, literals = [], set()
for p, s in sources.items():
    for m in re.finditer(r'\b(?:UI_)?TR\(', s):
        if s[s.rfind('\n', 0, m.start()) + 1:m.start()].lstrip().startswith(('//', '#define')):
            continue
        en, end = literal(s, m.end())
        if en is not None and s[end] == ',' and en not in table:
            wrong.append(f'{p.name}:{s.count(chr(10), 0, m.start()) + 1}: no Chinese for {en!r}')
    pos = 0
    while (q := s.find('"', pos)) >= 0:  # (every literal, for the rows that nothing uses any more)
        text, end = literal(s, q)
        if text is not None:
            literals.add(text)
        pos = max(end, q + 1)
literals |= {decode(m[1]) for m in LIT.finditer((ROOT / 'runtime/settings.c').read_text(encoding='utf-8'))}
wrong += [f'nothing draws {en!r} any more' for en in table if en not in literals]
# the tables that go through TR() by index: setup failures and cheats
launcher = sources[ROOT / 'runtime/ui/launcher.mm']
for m in re.finditer(r'static const char \*const en\[\] = \{(.*?)\};', launcher, re.S):
    k = 0
    while k < len(m[1]):
        text, k = literal(m[1], k)
        if text and text not in table:
            wrong.append(f'no Chinese for {text!r}')
        k += 1
for m in re.finditer(r'\{"\w+", CHEAT_CAT_\w+,', launcher):
    name, k = literal(launcher, m.end())
    _, k = literal(launcher, k + 1)
    desc, k = literal(launcher, k + 1)
    wrong += [f'no Chinese for the cheat {t!r}' for t in (name, desc) if t not in table]
# Redesigned static tables that pass English strings into UI_TR() indirectly:
cheats_model = sources[ROOT / 'runtime/ui/launcher/domain/cheats_model.cpp']
for m in re.finditer(r'\{"\w+",\s*CHEAT_CAT_\w+,', cheats_model):
    name, k = literal(cheats_model, m.end())
    _, k = literal(cheats_model, k + 1)
    desc, k = literal(cheats_model, k + 1)
    wrong += [f'cheats_model.cpp: no Chinese for {t!r}' for t in (name, desc) if t not in table]
toast_src = sources[ROOT / 'runtime/ui/launcher/components/toast_overlay.cpp']
toast_tbl = toast_src[toast_src.index('kMessages[] = {'):toast_src.index('};', toast_src.index('kMessages[] = {'))]
messages = {}
for m in re.finditer(r'\{\s*"', toast_tbl):
    en, _ = literal(toast_tbl, m.start() + 1)
    if en and en not in table:
        wrong.append(f'toast_overlay.cpp: no Chinese for {en!r}')
    messages[en] = literal(toast_tbl, literal(toast_tbl, m.start() + 1)[1] + 1)[0]
wrong += [f'{en!r}: {specs(en)} but {specs(pt)} in Portuguese' for en, pt in messages.items() if specs(en) != specs(pt)]
# ... and every text the workflows, the controller and the start screen put in a toast is one of those messages (or the
# fixed part of one with a %s): a new message without a row would show in English to everyone
known = set(messages) | {part for en in messages if '%s' in en for part in en.split('%s') if part}
said = 0
for p, s in sources.items():
    if p.parent.name != 'app' and p.name != 'launcher.mm':
        continue
    calls = r'(?:notifications_|toasts_|notifications\(\))\.push\((?=[^)]*ToastKind::)|\bfail_sync\(' + \
            (r'|\b(?:res\.message|msg|res\.error|detail|title) = ' if p.parent.name == 'app' else '')
    for m in re.finditer(calls, s):
        k = m.end()
        while k < len(s) and s[k] != ';':  # (a statement's literals; the text of a literal may hold a ';')
            if s.startswith('TR(', k):  # (translated where it is: checked above)
                k = literal(s, literal(s, k + 3)[1] + 1)[1]
            elif s[k] == '"':
                text, k = literal(s, k)
                if not re.search('[A-Za-z]{2}', text):
                    continue
                said += 1
                if text not in known:
                    wrong.append(f'{p.name}:{s.count(chr(10), 0, m.start()) + 1}: toast_overlay.cpp has no row for {text!r}')
            else:
                k += 1
assert said > 70, said

font = (ROOT / 'third_party/fonts/NotoSansSC/NotoSansSC-Medium.otf').read_bytes()
u16 = lambda o: struct.unpack_from('>H', font, o)[0]
u32 = lambda o: struct.unpack_from('>I', font, o)[0]
have = set()
for t in range(u16(4)):
    if font[12 + t * 16:16 + t * 16] == b'cmap':
        cmap = u32(12 + t * 16 + 8)
        for k in range(u16(cmap + 2)):
            sub = cmap + u32(cmap + 4 + k * 8 + 4)
            if u16(sub) == 4:
                x2 = u16(sub + 6)
                for j in range(0, x2, 2):
                    have.update(range(u16(sub + 16 + x2 + j), u16(sub + 14 + j) + 1))
assert len(have) > 7000
for en, zh in table.items():
    if specs(en) != specs(zh):
        wrong.append(f'{en!r}: {specs(en)} but {specs(zh)} in Chinese')
    if missing := {c for c in zh if ord(c) > 0xFF and ord(c) not in have}:
        wrong.append(f'{en!r}: the font has no {"".join(sorted(missing))}')
for en, es in spanish.items():
    if specs(en) != specs(es):
        wrong.append(f'{en!r}: {specs(en)} but {specs(es)} in Spanish')
    if (en[0] == ' ', en[-1] == ' ') != (es[0] == ' ', es[-1] == ' ') and not es.startswith(','):
        wrong.append(f'{en!r}: a space at an end is lost or added in Spanish')
    if odd := {c for c in es if ord(c) > 0xFF and c not in '—…→✓▸‹›'}:
        wrong.append(f'{en!r}: not in the fonts: {"".join(sorted(odd))}')
assert not wrong, '\n'.join(wrong)

settings = (ROOT / 'runtime/settings.c').read_text(encoding='utf-8')
fn = settings[settings.index('static int ui_language_of('):settings.index('static int system_ui_language(')]
C = r'''
#include <assert.h>
#include <ctype.h>
#include <string.h>
#include "settings.h"
static int g_lang;
int settings_ui_language(void) { return g_lang; }
''' + fn + r'''
int main(void) {
    g_lang = UI_LANG_EN; assert(!strcmp(UI_TR("Cancel", "Cancelar"), "Cancel"));
    g_lang = UI_LANG_PT; assert(!strcmp(UI_TR("Cancel", "Cancelar"), "Cancelar"));
    g_lang = UI_LANG_ZH; assert(!strcmp(UI_TR("Cancel", "Cancelar"), "取消"));
    g_lang = UI_LANG_ES; assert(!strcmp(UI_TR("Settings", "x"), "Ajustes"));
    assert(!strcmp(UI_TR("no such line", "x"), "no such line"));
    int n = 0;
    while (ui_text_zh(n)) n++;
    assert(n == ROWS && !ui_text_zh(-1));
    static const struct { const char *tag; int lang; } L[] = {
        {"pt_BR.UTF-8", UI_LANG_PT}, {"pt", UI_LANG_PT}, {"en_US.UTF-8", UI_LANG_EN}, {"C", UI_LANG_EN}, {"zh_CN.UTF-8", UI_LANG_ZH},
        {"zh", UI_LANG_ZH}, {"zh_SG", UI_LANG_ZH}, {"zh-Hans-CN", UI_LANG_ZH}, {"zh-Hans-HK", UI_LANG_ZH}, {"zh_TW.UTF-8", UI_LANG_EN},
        {"zh_HK", UI_LANG_EN}, {"zh-Hant-TW", UI_LANG_EN}, {"zha", UI_LANG_EN},
        {"es_ES.UTF-8", UI_LANG_ES}, {"es-419", UI_LANG_ES}, {"es", UI_LANG_ES}, {"est", UI_LANG_EN}};
    for (unsigned i = 0; i < sizeof L / sizeof *L; i++) assert(ui_language_of(L[i].tag) == L[i].lang);
    return 0;
}
'''.replace('ROWS', str(len(table)))
cc = shlex.split(os.environ.get('CC', '')) or [shutil.which('clang') or shutil.which('gcc') or 'cc']
with tempfile.TemporaryDirectory() as d:
    src, exe = Path(d) / 't.c', Path(d) / ('t.exe' if os.name == 'nt' else 't')
    src.write_text(C, encoding='utf-8')
    subprocess.run(cc + ['-std=gnu11', '-Wall', '-Werror', '-Iruntime', str(src), 'runtime/ui_text.c', '-lpthread', '-o', str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], check=True)
print(f'ok: {len(table)} lines')

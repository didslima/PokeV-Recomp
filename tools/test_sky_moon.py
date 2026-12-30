#!/usr/bin/env python3
"""runtime/nvn/vulkan/sky_moon.h: the Moon's width follows the projection, and every other shader is left alone."""
import pathlib, shutil, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = r'''
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sky_moon.h"
static int bad;
static void ok(const char *what, bool good) { if (!good) printf("FAIL %s\n", what), bad = 1; }
#define HEAD "layout(std140, set = 0, binding = 5) uniform CB5 { uvec4 cb5[16]; };\n"
#define BODY "void main() {\n  r4 = cb5[10][1] * 0x3f100000u;\n  v1[0] = a;\n  gl_Position[0] = b;\n"
int main(void) {
    char *o = sky_moon_aspect(HEAD BODY "}\n");
    ok("patched", o && !strncmp(o, HEAD BODY, strlen(HEAD BODY)) && !strcmp(o + strlen(o) - 6, "  }\n}\n"));
    ok("scales the position only", o && strstr(o, "gl_Position.x = v1.x + (gl_Position.x - v1.x) * (mx / (my * 0.5625f));") && !strstr(o, "v0"));
    ok("once", o && !sky_moon_aspect(o));
    free(o);
    ok("no projection", !sky_moon_aspect(BODY "}\n"));
    ok("no main", !sky_moon_aspect(HEAD "}\n"));
    ok("another shader's text", !sky_moon_aspect(HEAD "void main() {\n  gl_Position[0] = cb5[10][1];\n}\n"));
    uint8_t code[0x230] = {0};
    ok("another shader's code", !sky_moon_is_vs(code, sizeof code) && !sky_moon_is_vs(NULL, 0) && !sky_moon_is_vs(code, 0x100));
    if (!bad) puts("PASS: sky moon");
    return bad;
}
'''
cc = next((c for c in ("clang", "cc", "gcc") if shutil.which(c)), None)
if not cc:
    sys.exit("no C compiler")
with tempfile.TemporaryDirectory() as d:
    d = pathlib.Path(d)
    (d / "t.c").write_text(SRC)
    exe = d / "t.exe"
    subprocess.run([cc, "-Wall", "-Werror", "-I", str(ROOT / "runtime/nvn/vulkan"), str(d / "t.c"), "-o", str(exe)], check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)

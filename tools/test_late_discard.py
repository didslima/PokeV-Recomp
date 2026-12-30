#!/usr/bin/env python3
"""runtime/nvn/vulkan/late_discard.h (issue #191): the discard moved to the end of main, and every other shader left alone."""
import pathlib, shutil, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = r'''
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "late_discard.h"
static int bad;
static void eq(const char *what, const char *in, const char *want) {
    char *o = late_discard(in);
    if (want ? !o || strcmp(o, want) : o != NULL) { printf("FAIL %s:\n%s\n", what, o ? o : "(none)"); bad = 1; }
    free(o);
}
int main(void) {
    eq("moved", "float f() { return 1.0; }\nvoid main() {\n  if (a) {\n    discard;\n  }\n  c0 = b;\n}\n",
       "float f() { return 1.0; }\nvoid main() {\n  bool killed = false;  // (late_discard.h)\n  if (a) {\n    killed = true;\n  }\n  c0 = b;\n  if (killed) discard;\n}\n");
    eq("no discard", "void main() {\n  c0 = b;\n}\n", NULL);
    eq("two discards", "void main() {\n  if (a) discard;\n  if (b) discard;\n}\n", NULL);
    eq("no main", "discard;\n}\n", NULL);
    eq("writes memory", "void main() {\n  atomicAdd(x, 1u);\n  discard;\n}\n", NULL);
    uint8_t code[0x230] = {0};
    if (late_discard_is_light(code, sizeof code) || late_discard_is_light(NULL, 0) || late_discard_is_light(code, 0x100)) { puts("FAIL another shader taken for the lights'"); bad = 1; }
    if (!bad) puts("PASS: late discard");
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

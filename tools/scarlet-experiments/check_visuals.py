"""Check the Scarlet visual branch without launching a game or requiring assets.

Run with Python 3.10+ and clang, glslangValidator and spirv-val on PATH.
The C harnesses extract the live selectors and cache lookups from the renderer.
Only the device calls and the small draw inputs are mocked.
"""
from pathlib import Path
import json
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2] / "runtime/nvn/vulkan"
CC = os.environ.get("CC", "clang")


def compile_c(folder, stem, code):
    source = folder / (stem + ".c")
    binary = folder / (stem + (".exe" if os.name == "nt" else ""))
    source.write_text(code, encoding="utf-8")
    subprocess.run([CC, "-std=c11", "-I", ROOT, source, "-o", binary], check=True)
    return binary


def verify_lens(folder, draws):
    first = draws.index("            bool steady_lens = false;")
    last = draws.index("            if (!steady_lens)", first)
    gate = draws[first:last]
    program = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
typedef struct { uint64_t data_hash; } TexBackend;
typedef struct { TexBackend *backend; } NvnTexture;
typedef struct { int ntex; int tex[3]; } Program;
static struct { Program *fi; } prog, *pr = &prog;
static struct { int stencil_ref[1]; struct { NvnTexture *color[1]; } rt; } st;
static uint64_t trainer_rr_frame, fsr2_ok_frame, g_cur_fs_hash;
static TexBackend *trainer_rr_target, storage[4];
static NvnTexture textures[4];
static uint64_t vk_frame_counter(void) { return 500; }
static NvnTexture *shader_texture_object(int type, int *idx) {
    assert(type == 1);
    return &textures[*idx];
}
static const char *opt;
#define ENV(x) opt
static bool selected(void) {
''' + gate + r'''
    return steady_lens;
}
int main(void) {
    uint64_t ids[3] = {0x377a84c7212b0fb6ull, 0xba02e31735880319ull, 0x1c7e8a15e9f70486ull};
    Program desc = {3, {0, 1, 2}};
    prog.fi = &desc;
    for (int j = 0; j < 2048; ++j) {
        g_cur_fs_hash = 0xc1cbc9430c069e90ull - (j & 1);
        st.stencil_ref[0] = (j & 2) ? 6 : 5;
        trainer_rr_frame = (j & 4) ? 499 : 500;
        fsr2_ok_frame = (j & 8) ? 499 : 500;
        trainer_rr_target = &storage[3];
        textures[3].backend = (j & 16) ? &storage[0] : &storage[3];
        st.rt.color[0] = (j & 32) ? NULL : &textures[3];
        desc.ntex = (j & 64) ? 2 : 3;
        opt = (j & 128) ? NULL : "1";
        for (int i = 0; i < 3; ++i) {
            textures[i].backend = &storage[i];
            storage[i].data_hash = ids[i] - ((j >> (8 + i)) & 1);
        }
        assert(selected() == (j == 0));
    }
    return 0;
}
'''
    subprocess.run([compile_c(folder, "lens", program)], check=True)
    print("Lens selector passed all 2,048 combinations.")


def verify_caches(folder, draws, shaders):
    def function(text, signature):
        start = text.index(signature)
        return text[start:text.index("\n}", start) + 2]

    module = function(shaders, "VkShaderModule vk_builtin_shader(")
    pipeline = function(draws, "static VkPipeline post_pipeline_kind(")
    head = pipeline.index("    if (!post_layout)")
    tail = pipeline.index("\n", pipeline.index("    VK_CHECK(vkCreateGraphicsPipelines"))
    pipeline = pipeline[:head] + "    VkPipeline p = ++builds;" + pipeline[tail:]
    names = sorted(set(re.findall(r'"([\w.]+\.(?:frag|vert|comp))"', shaders)))
    calls = sorted(set(re.findall(r'"([\w.]+\.frag)"', draws)))
    if not names or not calls:
        raise ValueError("No built-in shader names found")
    program = r'''
#include <string.h>
#include <stdio.h>
#include <assert.h>
typedef unsigned long long VkPipeline, VkShaderModule;
typedef int VkFormat;
static int builds, compiles;
#define FATAL(...) assert(0)
#define vk_compile_glsl(s,n,v) (++compiles)
#define builtin_src(n,s) "mock"
''' + module + "\n" + pipeline
    for symbol, values in (("names", names), ("calls", calls)):
        program += "\nstatic const char *" + symbol + "[] = {" + ", ".join(map(json.dumps, values)) + "};"
    program += r'''
int main(void) {
    for (int pass = 0; pass < 2; ++pass) {
        int a = builds, b = compiles;
        for (int i = 0; i < sizeof(names)/sizeof(names[0]); ++i)
            assert(vk_builtin_shader(names[i]));
        for (int i = 0; i < sizeof(calls)/sizeof(calls[0]); ++i)
            for (int k = 1; k <= 2; ++k)
                assert(post_pipeline_kind(calls[i], i % 6, 0, k));
        printf("Cache pass %d created %d modules and %d pipelines\n", pass, compiles-b, builds-a);
        if (pass) assert(compiles == b && builds == a);
    }
    return 0;
}
'''
    subprocess.run([compile_c(folder, "cache", program)], check=True)


def verify_shaders(folder, shaders):
    targets = ("world_transmission.frag", "world_water.frag", "world_facing.frag",
               "bounce.frag", "world_wet.frag")
    parts = []
    for name in targets:
        start = shaders.index('    if (!strcmp(name, "' + name + '")) {')
        parts.append(shaders[start:shaders.index("\n    }", start) + 6])
    headers = "\n".join(re.findall(r'^#include "world[^"]+\.h"', shaders, re.M))
    code = headers + r'''
#include <stdio.h>
#include <string.h>
#define STAGE_FRAGMENT 1
static const char *source(const char *name, int *stage) {
''' + "\n".join(parts) + r'''
    return NULL;
}
int main(int argc, char **argv) {
    int stage;
    const char *s = source(argv[1], &stage);
    return !s || fputs(s, stdout) == EOF;
}
'''
    extract = compile_c(folder, "shader_text", code)
    for name in targets:
        shader = folder / name
        shader.write_bytes(subprocess.check_output([extract, name]))
        spv = shader.with_suffix(".spv")
        subprocess.run(["glslangValidator", "-V", "--target-env", "vulkan1.2",
                        "-o", spv, shader], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.2", spv], check=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        draws = (ROOT / "exec.c").read_text(encoding="utf-8")
        shaders = (ROOT / "shaders.c").read_text(encoding="utf-8")
        verify_lens(folder, draws)
        verify_caches(folder, draws, shaders)
        verify_shaders(folder, shaders)
        print("All five modified fragment shaders passed Vulkan 1.2 validation.")

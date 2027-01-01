// Transform feedback on a real Metal device (issue #270; tools/test_metal_xfb.py). A made-up Maxwell vertex program goes
// through the translator and runs as runtime/nvn/renderer.m draw_discard runs the game's skinning: point draws with the
// rasterizer discarded, in a pass without attachments, each behind a barrier. Its outputs are checked in memory, as the
// next draw's vertices (the barrier) and as a later pass's (the characters' draws). Elsewhere than on a Mac only the
// translation is checked. Built as Objective-C on macOS, as C elsewhere.
#ifdef __APPLE__
#import <Metal/Metal.h>
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../runtime/nvn/maxwell/shader.h"

static uint64_t code[64];
static int nc;
static int op(uint64_t w) {  // (every fourth word is scheduling); -> its address
    if (nc % 4 == 0) code[nc++] = 0;
    code[nc] = w;
    return nc++ * 8;
}
#define PT7 (7ull << 16)
static uint64_t imm32(uint64_t base, int d, int a, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    return base | (uint64_t)u << 20 | PT7 | (uint64_t)a << 8 | (uint64_t)d;
}
static uint64_t attr(uint64_t base, int d, int addr, int n) {
    return base | (uint64_t)(n - 1) << 47 | (uint64_t)addr << 20 | PT7 | 255ull << 8 | (uint64_t)d;
}
static void jump(int at, uint64_t base, int to) { code[at / 8] = base | ((uint64_t)(to - at - 8) & 0xFFFFFF) << 20; }

// v0 = (x * 2 + 1, y > 0 ? y + 10 : y + 100, z, w), v1.x = the vertex's number
static void program(uint8_t *blob) {
    op(attr(0xefd8000000000000ull, 0, 0x80, 4));   // ld r0..r3, a[0x80]
    op(attr(0xefd8000000000000ull, 6, 0x2FC, 1));  // ld r6, a[vertex id]
    op(imm32(0x1e00000000000000ull, 4, 0, 2.0f));  // fmul32i r4, r0, 2
    op(imm32(0x0800000000000000ull, 4, 4, 1.0f));  // fadd32i r4, r4, 1
    op(0x36b0000000000000ull | 4ull << 48 | 7ull << 39 | PT7 | 1ull << 8 | 7ull);  // fsetp.gt.and p0, pt, r1, 0, pt
    int ssy = op(0), bra = op(0);
    op(imm32(0x0800000000000000ull, 5, 1, 100.0f));
    op(0xf0f8000000000000ull | PT7 | 15);  // sync
    int then = op(imm32(0x0800000000000000ull, 5, 1, 10.0f));
    op(0xf0f8000000000000ull | PT7 | 15);
    int join = op(attr(0xeff0000000000000ull, 4, 0x80, 2));  // st a[0x80], r4..r5
    op(attr(0xeff0000000000000ull, 2, 0x88, 2));             // st a[0x88], r2..r3
    op(attr(0xeff0000000000000ull, 6, 0x90, 1));             // st a[0x90], r6
    op(0xe300000000000000ull | PT7 | 15);                    // exit
    jump(ssy, 0xe290000000000000ull, join);
    jump(bra, 0xe240000000000000ull | 15, then);  // @p0 bra
    memcpy(blob + 0x80, code, (size_t)nc * 8);
}

static int bad;
#define CHECK(x, ...) do { if (!(x)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

enum { N = 64, STRIDE = 20, IN = 4096, OUT1 = 8192, OUT2 = 16384, SIZE = 65536 };

#ifdef __APPLE__
static void expect(const uint8_t *mem, int at, const float *in, int in_stride, const char *what) {
    for (int k = 0; k < SHOWS; k++) {
        const float *px = (const float *)back.contents + k * N * 4, none[4] = {-7, -7, -7, -7};
        int wrong = 0, first = -1;
        for (int i = 0; i < N; i++)
            if (memcmp(px + i * 4, shows[k].drawn ? (const void *)(m + OUT2 + i * STRIDE) : none, 16)) { if (!wrong++) first = i; }
        const float *w = (const float *)(const void *)(m + OUT2 + (first < 0 ? 0 : first) * STRIDE), *g = px + (first < 0 ? 0 : first) * 4;
        CHECK(!wrong, "%s: %d of %d points wrong; point %d is %g %g %g %g, the feedback's %g %g %g %g", shows[k].what, wrong, N, first,
              g[0], g[1], g[2], g[3], w[0], w[1], w[2], w[3]);
    }
    if (!bad) printf("ran on the GPU: feedback, chained feedback, a later pass, depth clamp\n");
}
#endif

int main(void) {
    static uint8_t blob[0x400];
    program(blob);
    ShaderKey key = {0};
    key.xfb_count[0] = 5;
    key.xfb_stride[0] = STRIDE;
    key.no_raster = 1;
    ShaderInfo *vi = maxwell_translate(blob, sizeof blob, STAGE_VERTEX, &key);
    const char *flat = getenv("LARECOMP_SHADER_FLAT");
    CHECK(vi && vi->msl, "not translated: %s", vi ? vi->error : "?");
    if (bad) return 1;
    CHECK(strstr(vi->msl, "vertex void main0"), "the vertex function returns something");
    CHECK(vi->xfb_buffer && vi->uses_gmem_store, "no feedback buffer");
    CHECK(!!strstr(vi->msl, "switch (pc)") == (flat && !atoi(flat)), "not the branch form asked for");
    if (bad || getenv("SHOW")) puts(vi->msl);
#ifdef __APPLE__
    if (!bad) @autoreleasepool { run(vi); }
#endif
    printf("%s branches: %s\n", flat && !atoi(flat) ? "state machine" : "straight-line", bad ? "FAILED" : "passed");
    return bad != 0;
}

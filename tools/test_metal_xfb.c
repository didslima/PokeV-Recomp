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

// The faces' expressions: no feedback and nothing rasterized, only stores. Record i (STRIDE bytes at OUT3) = (x * 2, y, z, w)
enum { N = 64, STRIDE = 20, IN = 4096, OUT1 = 8192, OUT2 = 16384, OUT3 = 24576, OUT4 = 32768, SIZE = 65536 };
static void store_program(uint8_t *blob) {
    nc = 0;
    op(attr(0xefd8000000000000ull, 0, 0x80, 4));   // ld r0..r3, a[0x80]
    op(attr(0xefd8000000000000ull, 6, 0x2FC, 1));  // ld r6, a[vertex id]
    op(imm32(0x1e00000000000000ull, 0, 0, 2.0f));  // fmul32i r0, r0, 2
    op(0x3848000000000000ull | 4ull << 20 | PT7 | 6ull << 8 | 7);  // shl r7, r6, 4
    op(0x3848000000000000ull | 2ull << 20 | PT7 | 6ull << 8 | 8);  // shl r8, r6, 2
    op(0x5c10000000000000ull | 8ull << 20 | PT7 | 7ull << 8 | 7);  // iadd r7, r7, r8
    op(0xeed8000000000000ull | 6ull << 48 | (uint64_t)OUT3 << 20 | PT7 | 7ull << 8 | 0);  // stg.b128 [r7 + OUT3], r0..r3
    op(0xe300000000000000ull | PT7 | 15);                          // exit
    memcpy(blob + 0x80, code, (size_t)nc * 8);
}

static int bad;
#define CHECK(x, ...) do { if (!(x)) { bad++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

#ifdef __APPLE__
static void expect(const uint8_t *mem, int at, const float *in, int in_stride, const char *what) {
    int wrong = 0;
    for (int i = 0; i < N; i++) {
        float v[4], g[5];
        uint32_t id;
        memcpy(v, (const uint8_t *)in + i * in_stride, 16);
        memcpy(g, mem + at + i * STRIDE, 20);
        memcpy(&id, &g[4], 4);
        float y = v[1] > 0 ? v[1] + 10 : v[1] + 100;
        if (g[0] == v[0] * 2 + 1 && g[1] == y && g[2] == v[2] && g[3] == v[3] && id == (uint32_t)i) continue;
        if (!wrong++) printf("%s, vertex %d: %g %g %g %g (%u), not %g %g %g %g\n", what, i, g[0], g[1], g[2], g[3], id, v[0] * 2 + 1, y, v[2], v[3]);
    }
    CHECK(!wrong, "%s: %d of %d vertices wrong", what, wrong, N);
    uint32_t past;
    memcpy(&past, mem + at + N * STRIDE, 4);
    CHECK(past == 0xDEADBEEFu, "%s: written past the buffer's size", what);
}

// (a report, not a check) The same program as renderer.m ran the faces' store-only draws before issue #270's last fix:
// rasterized, in a pass with a colour target, no fragment function, the second draw reading the first's output with
// no barrier. How many vertices each left right in memory
static void report_rasterized(id<MTLDevice> dev, const ShaderInfo *vi, MTLVertexDescriptor *vd) {
    NSError *err = nil;
    id<MTLLibrary> lib = vi && vi->msl ? [dev newLibraryWithSource:[NSString stringWithUTF8String:vi->msl] options:nil error:&err] : nil;
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"main0"];
    pd.vertexDescriptor = vd;
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    pd.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
    id<MTLRenderPipelineState> p = lib ? [dev newRenderPipelineStateWithDescriptor:pd error:&err] : nil;
    if (!p) { printf("RASTERIZED STORES: no pipeline: %s\n", err.localizedDescription.UTF8String); return; }
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:N height:N mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModePrivate;
    id<MTLBuffer> mem = [dev newBufferWithLength:SIZE options:MTLResourceStorageModeShared];
    uint8_t *m = mem.contents;
    for (int i = 0; i < N; i++) {
        float v[4] = {i * 0.25f, (float)(i + 1), i * 3.0f, 1};
        memcpy(m + IN + i * STRIDE, v, 16);
    }
    id<MTLCommandBuffer> cb = [[dev newCommandQueue] commandBuffer];
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = [dev newTextureWithDescriptor:td];
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
    int from[2] = {IN, OUT1}, to[2] = {OUT1, OUT2};
    for (int k = 0; k < 2; k++) {
        uint32_t u[4][4] = {{(uint32_t)to[k] / 4, N * STRIDE / 4, 1}};
        [e setRenderPipelineState:p];
        [e setVertexBuffer:mem offset:0 atIndex:GMEM_BUFFER_INDEX];
        [e setVertexBytes:u length:sizeof u atIndex:vi->xfb_buffer];
        [e setVertexBuffer:mem offset:(NSUInteger)from[k] atIndex:18];
        [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:N instanceCount:1 baseInstance:0];
    }
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    int ok[2] = {0};
    for (int i = 0; i < N; i++) {
        float x1, x2, x = i * 0.25f;
        memcpy(&x1, m + OUT1 + i * STRIDE, 4), memcpy(&x2, m + OUT2 + i * STRIDE, 4);
        ok[0] += x1 == x * 2 + 1, ok[1] += x2 == (x * 2 + 1) * 2 + 1;
    }
    printf("RASTERIZED STORES: %d of %d vertices written, %d of %d by the draw after it\n", ok[0], N, ok[1], N);
}

static const ShaderInfo *raster_vi, *store_vi;
static void run(const ShaderInfo *vi) {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    if (!dev) { printf("SKIP: no Metal device here\n"); return; }
    bool barriers = [dev supportsFamily:(MTLGPUFamily)5001];  // (renderer.m's pass_barriers)
    printf("device: %s, %s\n", dev.name.UTF8String, barriers ? "barriers inside a pass" : "a pass for each feedback draw");
    NSError *err = nil;
    MTLCompileOptions *o = [MTLCompileOptions new];
    o.preserveInvariance = YES;
    id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:vi->msl] options:o error:&err];
    CHECK(lib, "the translated shader: %s", err.localizedDescription.UTF8String);
    if (!lib) return;
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"main0"];
    pd.rasterizationEnabled = NO;
    MTLVertexDescriptor *vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format = MTLVertexFormatFloat4;
    vd.attributes[0].bufferIndex = 18;
    vd.layouts[18].stride = STRIDE;
    pd.vertexDescriptor = vd;
    id<MTLRenderPipelineState> skin = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    CHECK(skin, "the feedback pipeline: %s", err.localizedDescription.UTF8String);
    if (!skin) return;
    id<MTLLibrary> sl = [dev newLibraryWithSource:[NSString stringWithUTF8String:store_vi->msl] options:o error:&err];
    pd.vertexFunction = [sl newFunctionWithName:@"main0"];
    id<MTLRenderPipelineState> store = sl ? [dev newRenderPipelineStateWithDescriptor:pd error:&err] : nil;
    CHECK(store, "the storing pipeline: %s", err.localizedDescription.UTF8String);
    if (!store) return;
    if (getenv("GEQUAL")) report_rasterized(dev, raster_vi, vd);

    // a later pass that draws from what the feedback wrote: vertex i's first four values at pixel i
    id<MTLLibrary> dl = [dev newLibraryWithSource:
        @"#include <metal_stdlib>\nusing namespace metal;\n"
         "struct I { float4 a [[attribute(0)]]; }; struct V { float4 p [[position]]; float4 c [[flat]]; float s [[point_size]]; };\n"
         "vertex V vs(I in [[stage_in]], uint i [[vertex_id]], constant float &z [[buffer(0)]]) { V o; o.p = float4((i + 0.5f) / 32 - 1, 0, z, 1); o.c = in.a; o.s = 1; return o; }\n"
         "fragment float4 fs(V in [[stage_in]]) { return in.c; }\n" options:nil error:&err];
    CHECK(dl, "the drawing shader: %s", err.localizedDescription.UTF8String);
    if (!dl) return;
    MTLRenderPipelineDescriptor *dd = [MTLRenderPipelineDescriptor new];
    dd.vertexFunction = [dl newFunctionWithName:@"vs"];
    dd.fragmentFunction = [dl newFunctionWithName:@"fs"];
    dd.vertexDescriptor = vd;
    dd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA32Float;
    id<MTLRenderPipelineState> show = [dev newRenderPipelineStateWithDescriptor:dd error:&err];
    CHECK(show, "the drawing pipeline: %s", err.localizedDescription.UTF8String);
    dd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    id<MTLRenderPipelineState> show_depth = [dev newRenderPipelineStateWithDescriptor:dd error:&err];
    CHECK(show_depth, "the drawing pipeline with depth: %s", err.localizedDescription.UTF8String);
    if (!show || !show_depth) return;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:N height:1 mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> target = [dev newTextureWithDescriptor:td];
    td.pixelFormat = MTLPixelFormatDepth32Float;
    id<MTLTexture> depth = [dev newTextureWithDescriptor:td];
    id<MTLBuffer> back = [dev newBufferWithLength:6 * N * 16 options:MTLResourceStorageModeShared];

    id<MTLBuffer> mem = [dev newBufferWithLength:SIZE options:MTLResourceStorageModeShared];
    uint8_t *m = mem.contents;
    for (int i = 0; i < SIZE / 4; i++) ((uint32_t *)(void *)m)[i] = 0xDEADBEEFu;
    for (int i = 0; i < N; i++) {
        float v[4] = {i * 0.25f, (float)(i % 2 ? i : -200 - i), i * 3.0f, 1};  // (y: both ways of the branch, in both draws)
        memcpy(m + IN + i * STRIDE, v, 16);
    }
    id<MTLCommandBuffer> cb = [[dev newCommandQueue] commandBuffer];
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.renderTargetWidth = 1;
    rp.renderTargetHeight = 1;
    rp.defaultRasterSampleCount = 1;
    id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
    int from[2] = {IN, OUT1}, to[2] = {OUT1, OUT2};
    for (int k = 0; k < 2; k++) {
        if (k && barriers) [e memoryBarrierWithScope:MTLBarrierScopeBuffers afterStages:MTLRenderStageVertex beforeStages:MTLRenderStageVertex];
        else if (k) { [e endEncoding]; e = [cb renderCommandEncoderWithDescriptor:rp]; }
        uint32_t u[4][4] = {{(uint32_t)to[k] / 4, N * STRIDE / 4, 1}};
        [e setRenderPipelineState:skin];
        [e setVertexBuffer:mem offset:0 atIndex:GMEM_BUFFER_INDEX];
        [e setVertexBytes:u length:sizeof u atIndex:vi->xfb_buffer];
        [e setVertexBuffer:mem offset:(NSUInteger)from[k] atIndex:18];
        [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:N instanceCount:1 baseInstance:0];
    }
    [e endEncoding];
    // a store-only draw (a character's expression), then feedback that reads its records as vertices, in a pass after it
    e = [cb renderCommandEncoderWithDescriptor:rp];
    [e setRenderPipelineState:store];
    [e setVertexBuffer:mem offset:0 atIndex:GMEM_BUFFER_INDEX];
    [e setVertexBuffer:mem offset:IN atIndex:18];
    [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:N instanceCount:1 baseInstance:0];
    [e endEncoding];
    e = [cb renderCommandEncoderWithDescriptor:rp];
    uint32_t u4[4][4] = {{OUT4 / 4, N * STRIDE / 4, 1}};
    [e setRenderPipelineState:skin];
    [e setVertexBuffer:mem offset:0 atIndex:GMEM_BUFFER_INDEX];
    [e setVertexBytes:u4 length:sizeof u4 atIndex:vi->xfb_buffer];
    [e setVertexBuffer:mem offset:OUT3 atIndex:18];
    [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:N instanceCount:1 baseInstance:0];
    [e endEncoding];
    // (past the far plane, the points are there only with the clamp)
    static const struct { const char *what; float z; bool clamp, drawn, depth, gequal; } shows[] = {
        {"drawn by a later pass", 0.5f, false, true, false}, {"past the far plane, clipped", 2, false, false, false},
        {"past the far plane, clipped, with depth", 2, false, false, true}, {"past the far plane, clamped", 2, true, true, false},
        {"past the far plane, clamped, with depth", 2, true, true, true},
        {"GEQUAL without a depth buffer", 0.5f, false, true, false, true}};
    enum { SHOWS = sizeof shows / sizeof *shows };
    // (the last one only when asked for, and without Metal's checks, which refuse it: what this GPU makes of a depth test
    // in a pass with no depth buffer. renderer.m turns the test off there, issue #313)
    int nshow = getenv("GEQUAL") ? SHOWS : SHOWS - 1;
    for (int k = 0; k < nshow; k++) {
        rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = target;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(-7, -7, -7, -7);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        if (shows[k].depth) {
            rp.depthAttachment.texture = depth;
            rp.depthAttachment.loadAction = MTLLoadActionClear;
            rp.depthAttachment.storeAction = MTLStoreActionDontCare;
        }
        e = [cb renderCommandEncoderWithDescriptor:rp];
        [e setRenderPipelineState:shows[k].depth ? show_depth : show];
        [e setDepthClipMode:shows[k].clamp ? MTLDepthClipModeClamp : MTLDepthClipModeClip];
        if (shows[k].gequal) {
            MTLDepthStencilDescriptor *sd = [MTLDepthStencilDescriptor new];
            sd.depthCompareFunction = MTLCompareFunctionGreaterEqual;
            sd.depthWriteEnabled = YES;
            [e setDepthStencilState:[dev newDepthStencilStateWithDescriptor:sd]];
        }
        [e setVertexBytes:&shows[k].z length:4 atIndex:0];
        [e setVertexBuffer:mem offset:OUT2 atIndex:18];
        [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:N];
        [e endEncoding];
        id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
        [b copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(N, 1, 1)
                  toBuffer:back destinationOffset:(NSUInteger)k * N * 16 destinationBytesPerRow:N * 16 destinationBytesPerImage:N * 16];
        [b endEncoding];
    }
    [cb commit];
    [cb waitUntilCompleted];
    CHECK(cb.status == MTLCommandBufferStatusCompleted, "the command buffer: %s", cb.error.localizedDescription.UTF8String);
    expect(m, OUT1, (const float *)(const void *)(m + IN), STRIDE, "first draw");
    expect(m, OUT2, (const float *)(const void *)(m + OUT1), STRIDE, "second draw, from the first's");
    int stored = 0;
    for (int i = 0; i < N; i++) {
        float want[4], got[4];
        memcpy(want, m + IN + i * STRIDE, 16), memcpy(got, m + OUT3 + i * STRIDE, 16);
        want[0] *= 2;
        stored += !memcmp(want, got, 16);
    }
    CHECK(stored == N, "store-only draw: %d of %d records written", stored, N);
    expect(m, OUT4, (const float *)(const void *)(m + OUT3), STRIDE, "feedback from a store-only draw's records");
    for (int k = 0; k < nshow; k++) {
        const float *px = (const float *)back.contents + k * N * 4, none[4] = {-7, -7, -7, -7};
        int wrong = 0, first = 0, empty = 0;
        for (int i = 0; i < N; i++) empty += !memcmp(px + i * 4, none, 16);
        if (shows[k].gequal) { printf("%s: %d of %d points drawn\n", shows[k].what, N - empty, N); continue; }
        // (CI's paravirtual GPU clips them all the same: said, not failed. A real one has to draw them)
        if (shows[k].clamp && empty == N && [dev.name containsString:@"Paravirtual"]) {
            printf("NOT CHECKED: %s: the points stay clipped on this GPU\n", shows[k].what);
            continue;
        }
        if (shows[k].clamp) printf("%s: drawn by this GPU\n", shows[k].what);
        for (int i = 0; i < N; i++)
            if (memcmp(px + i * 4, shows[k].drawn ? (const void *)(m + OUT2 + i * STRIDE) : none, 16) && !wrong++) first = i;
        const float *w = (const float *)(const void *)(m + OUT2 + first * STRIDE), *g = px + first * 4;
        CHECK(!wrong, "%s: %d of %d points wrong; point %d is %g %g %g %g, the feedback's %g %g %g %g", shows[k].what, wrong, N, first,
              g[0], g[1], g[2], g[3], w[0], w[1], w[2], w[3]);
    }
    if (!bad) printf("ran on the GPU: feedback, chained feedback, store-only draw, feedback from it, a later pass\n");
}
#endif

int main(void) {
    static uint8_t blob[0x400];
    program(blob);
    maxwell_gmem_base = 0, maxwell_gmem_size = SIZE;  // (an address is an offset in the test's buffer)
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
    CHECK(!vi->stores_gmem, "feedback alone counts as the game's own stores");
    // (renderer.m drops a draw without targets unless its shader is marked so, and copies what it only reads: the mark
    // was missing from MSL, and every face stayed still)
    static uint8_t sblob[0x400];
    store_program(sblob);
    ShaderKey skey = {0};
    skey.no_raster = 1;
    ShaderInfo *si = maxwell_translate(sblob, sizeof sblob, STAGE_VERTEX, &skey);
    CHECK(si && si->msl, "store-only program not translated: %s", si ? si->error : "?");
    CHECK(si->uses_gmem && si->uses_gmem_store && si->stores_gmem, "store-only program not marked as storing (%d %d %d)",
          si->uses_gmem, si->uses_gmem_store, si->stores_gmem);
#ifdef __APPLE__
    store_vi = si;
    key.no_raster = 0;
    raster_vi = maxwell_translate(blob, sizeof blob, STAGE_VERTEX, &key);
    if (!bad) @autoreleasepool { run(vi); }
#endif
    printf("%s branches: %s\n", flat && !atoi(flat) ? "state machine" : "straight-line", bad ? "FAILED" : "passed");
    return bad != 0;
}

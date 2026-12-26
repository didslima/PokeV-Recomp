// The bright-pixel finder: where a far too bright or invalid (NaN / infinite) pixel comes from (issue #191: flares on an
// RX 9070 XT that no other GPU shows, so its owner has to find them, with one key and a log to send). Included by exec.c
// only. F9 asks for it in place of the pass PNGs (LARECOMP_FIND_BRIGHT=0: the PNGs again; they are 8-bit, a NaN or a 5000
// is just white or black there). Three frames, all "[bright]" lines in the log, numbers and shader hashes only:
//   1  as always (no wait added): each float target's largest value and invalid pixels at the frame's end
//   2  each pass waits for the GPU and its float targets are read: the first pass with an invalid pixel, the brightest
//      one. If frame 1 has the flares and 2 doesn't, waiting cures them: a missing barrier, not a shader
//   3  every draw in a pass of its own, followed by a copy of up to 8 suspect pixels from all its targets: which draw
//      (vertex / fragment shader) gave each pixel each value, the G-buffer's too
// The game stands still for a few seconds meanwhile. LARECOMP_FIND_BRIGHT_AT=<frame>: by itself at that frame (tests);
// LARECOMP_FIND_BRIGHT_TEST=nan / a number: a square of that value drawn into the scene, to check that it is found.
enum { BF_MAXT = 96, BF_PX = 8, BF_RECS = 24000, BF_MINW = 480 };
typedef struct { uint32_t bad, x, y; float max; uint32_t badx[4], bady[4], nbad; float topv[4]; uint32_t topx[4], topy[4], ntop; } BfScan;
typedef struct { NvnTexture *tex; const void *img; VkFormat fmt; uint32_t w, h, draw, pass; uint8_t slot; uint64_t vs, fs; } BfRec;
static int bf_state;  // 0 idle, 1..3 the frame being drawn (render thread)
static NvnTexture *bf_tex[BF_MAXT];
static int bf_ntex, bf_pass, bf_npx;
static uint32_t bf_draw, bf_nrec, bf_lost;
static float bf_px[BF_PX][2];
static BfRec *bf_rec;
static VkBuffer bf_buf;
static VmaAllocation bf_mem;
static uint8_t *bf_ptr;
static struct { bool set; int pass; float max; BfScan s; uint32_t w, h; } bf_firstbad, bf_top;
static struct { uint64_t fs; uint32_t n; } bf_fs[24];
static int bf_nfs;
static uint64_t bf_vs_hash, bf_fs_hash;

static int bf_bytes(VkFormat f) {  // (bytes a pixel; 0: not read here)
    switch (f) {
    case VK_FORMAT_R32G32B32A32_SFLOAT: return 16;
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R16G16B16A16_UNORM: case VK_FORMAT_R32G32_SFLOAT: return 8;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32: case VK_FORMAT_R16G16_SFLOAT: case VK_FORMAT_R16G16_UNORM: case VK_FORMAT_R32_SFLOAT:
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_A8B8G8R8_UNORM_PACK32: case VK_FORMAT_A8B8G8R8_SRGB_PACK32: case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return 4;
    case VK_FORMAT_R16_SFLOAT: case VK_FORMAT_R16_UNORM: case VK_FORMAT_R8G8_UNORM: return 2;
    case VK_FORMAT_R8_UNORM: return 1;
    default: return 0;
    }
}
static bool bf_float(VkFormat f) {
    return f == VK_FORMAT_R32G32B32A32_SFLOAT || f == VK_FORMAT_R16G16B16A16_SFLOAT || f == VK_FORMAT_R32G32_SFLOAT ||
           f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 || f == VK_FORMAT_R16G16_SFLOAT || f == VK_FORMAT_R32_SFLOAT || f == VK_FORMAT_R16_SFLOAT;
}
// an unsigned / signed small float: `m` mantissa bits, 5 exponent bits
static float bf_small(uint32_t v, int m, bool sign) {
    uint32_t man = v & ((1u << m) - 1), e = v >> m & 31;
    float s = sign && (v >> (m + 5) & 1) ? -1.0f : 1.0f;
    if (e == 31) return man ? NAN : s * INFINITY;
    return s * (e ? ldexpf(1.0f + (float)man / (float)(1u << m), (int)e - 15) : ldexpf((float)man / (float)(1u << m), -14));
}
static int bf_decode(VkFormat f, const uint8_t *p, float o[4]) {  // (how many components)
    uint32_t u32;
    uint16_t h[4];
    switch (f) {
    case VK_FORMAT_R32G32B32A32_SFLOAT: memcpy(o, p, 16); return 4;
    case VK_FORMAT_R32G32_SFLOAT: memcpy(o, p, 8); return 2;
    case VK_FORMAT_R32_SFLOAT: memcpy(o, p, 4); return 1;
    case VK_FORMAT_R16G16B16A16_SFLOAT: memcpy(h, p, 8); for (int i = 0; i < 4; i++) o[i] = bf_small(h[i], 10, true); return 4;
    case VK_FORMAT_R16G16_SFLOAT: memcpy(h, p, 4); for (int i = 0; i < 2; i++) o[i] = bf_small(h[i], 10, true); return 2;
    case VK_FORMAT_R16_SFLOAT: memcpy(h, p, 2); o[0] = bf_small(h[0], 10, true); return 1;
    case VK_FORMAT_R16G16B16A16_UNORM: memcpy(h, p, 8); for (int i = 0; i < 4; i++) o[i] = h[i] / 65535.0f; return 4;
    case VK_FORMAT_R16G16_UNORM: memcpy(h, p, 4); for (int i = 0; i < 2; i++) o[i] = h[i] / 65535.0f; return 2;
    case VK_FORMAT_R16_UNORM: memcpy(h, p, 2); o[0] = h[0] / 65535.0f; return 1;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
        memcpy(&u32, p, 4);
        o[0] = bf_small(u32 & 2047, 6, false), o[1] = bf_small(u32 >> 11 & 2047, 6, false), o[2] = bf_small(u32 >> 22, 5, false);
        return 3;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        memcpy(&u32, p, 4);
        for (int i = 0; i < 3; i++) o[i] = (float)(u32 >> (10 * i) & 1023) / 1023.0f;
        o[3] = (float)(u32 >> 30) / 3.0f;
        return 4;
    case VK_FORMAT_R8G8_UNORM: for (int i = 0; i < 2; i++) o[i] = p[i] / 255.0f; return 2;
    case VK_FORMAT_R8_UNORM: o[0] = p[0] / 255.0f; return 1;
    default: for (int i = 0; i < 4; i++) o[i] = p[i] / 255.0f; return 4;  // (8-bit: the bytes as stored, sRGB not decoded)
    }
}

// A target of the pass this reads: a plain single-sampled image, drawn at its level 0, layer 0
static TexBackend *bf_target(int i) {
    NvnTexture *t = st.rt.color[i];
    TexBackend *b = t ? t->backend : NULL;
    if (!b || !b->image || b->samples > 1 || b->depth > 1 || b->width < BF_MINW || (b->aspect & ~VK_IMAGE_ASPECT_COLOR_BIT)) return NULL;
    const NvnTextureView *v = &st.rt.cview[i];
    if (st.rt.has_cview[i] && ((v->setmask & 1 && v->base_level) || v->min_layer)) return NULL;
    return bf_bytes(b->format) ? b : NULL;
}

// All pixels of a float target, on the CPU: the invalid ones, the largest value, and the brightest pixels of four tiles
// apart from each other (one is the sun by day)
static bool bf_scan(TexBackend *b, BfScan *s) {
    memset(s, 0, sizeof *s);
    int n = bf_bytes(b->format);
    uint32_t w = (uint32_t)content_extent((int)b->width, b->scalable, b->sx, b->ax), h = (uint32_t)content_extent((int)b->height, b->scalable, b->sy, b->ay);
    VkSpan out = vk_readback((uint64_t)w * h * (uint32_t)n);
    VkCommandBuffer cb = vk_cmd();
    vk_full_barrier(cb);
    VkBufferImageCopy c = {.bufferOffset = out.off, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {w, h, 1}};
    rec_CmdCopyImageToBuffer(cb, b->image, VK_IMAGE_LAYOUT_GENERAL, out.buf, 1, &c);
    renderer_flush();
    const uint8_t *px = out.ptr;
    enum { TILE = 32 };
    uint32_t tw = (w + TILE - 1) / TILE, th = (h + TILE - 1) / TILE;
    struct { float v; uint32_t x, y; bool bad; } *tile = calloc((size_t)tw * th, sizeof *tile);
    if (!tile) return false;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++, px += n) {
            float v[4];
            int nc = bf_decode(b->format, px, v), k = nc > 3 ? 3 : nc;  // (alpha: not a colour)
            __typeof__(tile) t = &tile[(size_t)(y / TILE) * tw + x / TILE];
            for (int i = 0; i < k; i++) {
                if (!isfinite(v[i])) {
                    s->bad++;
                    if (!t->bad && s->nbad < 4) t->bad = true, s->badx[s->nbad] = x, s->bady[s->nbad++] = y;
                    break;
                }
                if (v[i] > t->v) t->v = v[i], t->x = x, t->y = y;
            }
        }
    for (int k = 0; k < 4; k++) {
        size_t best = 0;
        for (size_t i = 1; i < (size_t)tw * th; i++) if (tile[i].v > tile[best].v) best = i;
        if (tile[best].v <= 0) break;
        s->topv[k] = tile[best].v, s->topx[k] = tile[best].x, s->topy[k] = tile[best].y, s->ntop = (uint32_t)k + 1;
        int bx = (int)(best % tw), by = (int)(best / tw);
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++)
                if (bx + dx >= 0 && bx + dx < (int)tw && by + dy >= 0 && by + dy < (int)th) tile[(size_t)(by + dy) * tw + (size_t)(bx + dx)].v = 0;
    }
    free(tile);
    s->max = s->topv[0], s->x = s->topx[0], s->y = s->topy[0];
    return true;
}
static void bf_log_scan(const char *what, int no, int slot, const TexBackend *b, const BfScan *s) {
    LOG("[bright] %s %d target %d %ux%u f%d: max %g at %u,%u, invalid %u |", what, no, slot, b->width, b->height, (int)b->format,
        (double)s->max, s->x, s->y, s->bad);
    for (uint32_t i = 1; i < s->ntop; i++) LOG(" %g at %u,%u", (double)s->topv[i], s->topx[i], s->topy[i]);
    LOG("\n");
}

// vk_end_pass_at: the pass just ended (never on a shadow worker)
static void bf_pass_end(void) {
    if (!bf_state) return;
    static bool busy;  // (the flush below comes back here)
    if (busy) return;
    busy = true;
    int no = bf_pass++;
    bool any = false;
    for (int i = 0; i < st.rt.ncolor; i++) {
        TexBackend *b = bf_target(i);
        if (!b || !bf_float(b->format)) continue;
        int k = 0;
        while (k < bf_ntex && bf_tex[k] != st.rt.color[i]) k++;
        if (k == bf_ntex && bf_ntex < BF_MAXT) bf_tex[bf_ntex++] = st.rt.color[i];
        if (bf_state != 2) continue;
        BfScan s;
        if (!bf_scan(b, &s)) continue;
        any = true;
        bf_log_scan("pass", no, i, b, &s);
        uint32_t w = b->width, h = b->height;
        if (s.bad && !bf_firstbad.set) bf_firstbad = (__typeof__(bf_firstbad)){true, no, s.max, s, w, h};
        // (the earliest pass near the largest value: the later ones only hand it on)
        if (!bf_top.set || s.max > bf_top.max * 1.5f) bf_top = (__typeof__(bf_top)){true, no, s.max, s, w, h};
    }
    if (any) {
        LOG("[bright]   fragment shaders:");
        for (int i = 0; i < bf_nfs; i++) LOG(" %016llx x%u", (unsigned long long)bf_fs[i].fs, bf_fs[i].n);
        LOG("\n");
    }
    bf_nfs = 0;
    busy = false;
}

// draw(): after each draw
uint64_t renderer_exec_frame(void);  // (device.c)
static void bf_draw_end(void) {
    if (bf_state < 2 || sw_cb) return;
    bf_draw++;
    const uint64_t vc = st.program ? st.program->stages[0].code_addr : 0;
    bf_fs_hash = g_cur_fs_hash;
    bf_vs_hash = vc ? hmix(1469598103934665603ull, (const void *)(uintptr_t)(vc + 0x30), 0x200) : 0;
    int k = 0;
    while (k < bf_nfs && bf_fs[k].fs != bf_fs_hash) k++;
    if (k < 24) { if (k == bf_nfs) bf_fs[bf_nfs++].fs = bf_fs_hash, bf_fs[k].n = 0; bf_fs[k].n++; }
    if (!in_pass) return;
    static const char *test = (const char *)1;
    if (test == (const char *)1) test = ENV("LARECOMP_FIND_BRIGHT_TEST");
    static uint64_t test_frame;
    static int test_n;
    TexBackend *t0 = st.rt.ncolor ? bf_target(0) : NULL;
    if (test && t0 && t0->width >= 1280 / 2 && bf_float(t0->format)) {  // (the third draw into a float target, each frame)
        if (test_frame != renderer_exec_frame()) test_frame = renderer_exec_frame(), test_n = 0;
        if (++test_n == 3) {
            float v = !strcmp(test, "nan") ? NAN : (float)atof(test);
            VkClearAttachment a = {VK_IMAGE_ASPECT_COLOR_BIT, 0, {.color = {.float32 = {v, v, v, 1}}}};
            VkClearRect r = {{{(int32_t)pass_w / 4, (int32_t)pass_h / 4}, {16, 16}}, 0, 1};
            rec_CmdClearAttachments(vk_cmd(), 1, &a, 1, &r);
            LOG("[bright] test: %s drawn after draw %u, fs %016llx\n", test, bf_draw, (unsigned long long)bf_fs_hash);
        }
    }
    if (bf_state != 3 || !bf_npx || xfb_on || !bf_buf) return;
    bool any = false;
    for (int i = 0; i < st.rt.ncolor; i++) any |= bf_target(i) != NULL;
    if (!any) return;
    vk_end_pass();  // (the next draw begins it again with what it holds)
    VkCommandBuffer cb = vk_cmd();
    vk_full_barrier(cb);
    for (int i = 0; i < st.rt.ncolor; i++) {
        TexBackend *b = bf_target(i);
        if (!b) continue;
        if (bf_nrec == BF_RECS) { bf_lost++; continue; }
        VkBufferImageCopy c[BF_PX];
        for (int p = 0; p < bf_npx; p++) {
            int32_t x = (int32_t)(bf_px[p][0] * (float)b->width), y = (int32_t)(bf_px[p][1] * (float)b->height);
            if (x >= (int32_t)b->width) x = (int32_t)b->width - 1;
            if (y >= (int32_t)b->height) y = (int32_t)b->height - 1;
            c[p] = (VkBufferImageCopy){.bufferOffset = ((VkDeviceSize)bf_nrec * BF_PX + (uint32_t)p) * 16,
                                       .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageOffset = {x, y, 0}, .imageExtent = {1, 1, 1}};
        }
        rec_CmdCopyImageToBuffer(cb, b->image, VK_IMAGE_LAYOUT_GENERAL, bf_buf, (uint32_t)bf_npx, c);
        bf_rec[bf_nrec++] = (BfRec){st.rt.color[i], b->image, b->format, b->width, b->height, bf_draw, (uint32_t)bf_pass, (uint8_t)i, bf_vs_hash, bf_fs_hash};
    }
    vk_full_barrier(cb);
}

// draw(), frame 3: the lights' draw is next. Their data as the CPU has it, and the probe on (light_probe.h; off again in bf_report)
static void lp_draw(const CmdRec *r, bool indexed) {
    if (!lp_ptr || !st.program || !st.program->stages[1].code_addr || lp_hash(st.program->stages[1].code_addr) != LP_FS) return;
    TexBackend *b = st.rt.ncolor && st.rt.color[0] ? st.rt.color[0]->backend : NULL;
    if (!b || lp_ptr[0]) return;
    const char *e = ENV("LARECOMP_LIGHT_PROBE");
    const float over = e && atof(e) > 0 ? (float)atof(e) : 1000.0f;
    lp_ptr[1] = lp_ptr[20] = 0, lp_ptr[2] = (uint32_t)bf_npx;
    memcpy(&lp_ptr[3], &over, 4);
    for (int p = 0; p < bf_npx; p++)
        lp_ptr[4 + 2 * p] = (uint32_t)(bf_px[p][0] * (float)b->width), lp_ptr[5 + 2 * p] = (uint32_t)(bf_px[p][1] * (float)b->height);
    __atomic_store_n(&lp_ptr[0], 1u, __ATOMIC_SEQ_CST);
    // (constant block k of a stage is the game's buffer k - 3)
    const float *M = (const float *)(uintptr_t)st.ubuf[0][10].addr, *C = (const float *)(uintptr_t)st.ubuf[0][11].addr;
    const float *V = (const float *)(uintptr_t)st.ubuf[1][2].addr, *D = (const float *)(uintptr_t)st.ubuf[1][1].addr;
    uint64_t inst = indexed ? r->x[6] : r->x[4], base = indexed ? r->x[5] : r->x[3];
    LOG("[light] draw: indexed %d, %llu lights from %llu, blocks %llu %llu %llu %llu bytes, target %ux%u, scale %g %g\n", indexed, (unsigned long long)inst,
        (unsigned long long)base, (unsigned long long)st.ubuf[0][10].size, (unsigned long long)st.ubuf[0][11].size,
        (unsigned long long)st.ubuf[1][2].size, (unsigned long long)st.ubuf[1][1].size, b->width, b->height, (double)b->sx, (double)b->sy);
    if (V && st.ubuf[1][2].size >= 256) { LOG("[light] view inverse:"); for (int i = 48; i < 64; i++) LOG(" %.9g", (double)V[i]); LOG("\n"); }
    if (D && st.ubuf[1][1].size >= 12) LOG("[light] direction: %.9g %.9g %.9g\n", (double)D[0], (double)D[1], (double)D[2]);
    for (uint64_t i = base; M && C && i < base + inst && i < base + 256; i++) {
        if ((i + 1) * 64 > st.ubuf[0][10].size || 16384 + (i + 1) * 16 > st.ubuf[0][11].size) { LOG("[light] %llu: past its block\n", (unsigned long long)i); break; }
        const float *m = M + i * 16, *c = C + i * 4, *s = C + 4096 + i * 4;
        LOG("[light] %llu at %.9g %.9g %.9g reach %.6g colour %.6g %.6g %.6g size %.6g spot %.6g %.6g %.6g %.6g\n", (unsigned long long)i, (double)m[12], (double)m[13],
            (double)m[14], (double)(0.951f * sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2])), (double)c[0], (double)c[1], (double)c[2], (double)c[3],
            (double)s[0], (double)s[1], (double)s[2], (double)s[3]);
    }
}
static void lp_report(void) {
    if (!lp_ptr || !lp_ptr[0]) return;
    lp_ptr[0] = 0;
    const uint32_t half = LP_RECS / 2, n = lp_ptr[1] < half ? lp_ptr[1] : half, m = lp_ptr[20] < half ? lp_ptr[20] : half;
    LOG("[light] notes from the GPU: %u at the pixels, %u strong ones elsewhere\n", lp_ptr[1], lp_ptr[20]);
    const uint32_t step = m / 60 + 1;  // (a flare is many pixels: some of all of it)
    for (uint32_t i = 0; i < n + (m + step - 1) / step; i++) {
        const uint32_t *u = lp_ptr + LP_HDR + (i < n ? i : half + (i - n) * step) * LP_WORDS;
        const float *f = (const float *)u;
        LOG("[light] note %u front %u |", u[0], u[1]);
        for (int k = 4; k < 56; k++) {
            if (k == 31 || k == 35 || k == 39) continue;
            LOG("%s %.7g", k == 8 || k == 12 || k == 16 || k == 20 || k == 24 || k == 28 || k == 32 || k == 36 || k == 40 || k == 48 ? " |" : "", (double)f[k]);
        }
        LOG("\n");
    }
}

static void bf_add_px(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const char *why, double v) {
    if (bf_npx == BF_PX) return;
    float u = ((float)x + 0.5f) / (float)w, q = ((float)y + 0.5f) / (float)h;
    for (int i = 0; i < bf_npx; i++) if (fabsf(bf_px[i][0] - u) < 0.01f && fabsf(bf_px[i][1] - q) < 0.01f) return;
    LOG("[bright] pixel %d: %.4f,%.4f of the picture (%s, %g)\n", bf_npx, (double)u, (double)q, why, v);
    bf_px[bf_npx][0] = u, bf_px[bf_npx++][1] = q;
}

static void bf_report(void) {
    renderer_flush();
    lp_report();
    LOG("[bright] frame 3: %u draws, %u copies%s\n", bf_draw, bf_nrec, bf_lost ? ", some draws not kept" : "");
    for (int p = 0; p < bf_npx; p++) {
        struct { const void *img; uint8_t v[16]; } last[BF_MAXT];
        int nlast = 0, lines = 0;
        for (uint32_t i = 0; i < bf_nrec && lines < 80; i++) {
            const BfRec *r = &bf_rec[i];
            const uint8_t *v = bf_ptr + ((size_t)i * BF_PX + (size_t)p) * 16;
            size_t n = (size_t)bf_bytes(r->fmt);
            int k = 0;
            while (k < nlast && last[k].img != r->img) k++;
            if (k < nlast && !memcmp(last[k].v, v, n)) continue;
            if (k == nlast) { if (nlast == BF_MAXT) continue; last[nlast++].img = r->img; }
            memcpy(last[k].v, v, n);
            float o[4];
            int nc = bf_decode(r->fmt, v, o);
            LOG("[bright] pixel %d draw %u target %d %ux%u f%d vs %016llx fs %016llx =", p, r->draw, r->slot, r->w, r->h, (int)r->fmt,
                (unsigned long long)r->vs, (unsigned long long)r->fs);
            for (int c = 0; c < nc; c++) LOG(" %g", (double)o[c]);
            LOG("\n");
            lines++;
        }
        if (lines == 80) LOG("[bright] pixel %d: the rest not logged\n", p);
    }
    LOG("[bright] done: please send this log (logs/play.log)\n");
}

// Between two frames, on the thread that translates them (device.c debug_frame_after_present)
bool bf_wanted(void) {
    static int on = -1;
    if (on < 0) { const char *e = ENV("LARECOMP_FIND_BRIGHT"); on = !e || atoi(e) != 0; }
    return on;
}
void bf_frame(bool start) {
    if (!bf_state) {
        if (!start) return;
        LOG("[bright] looking for far too bright pixels: the game stands still for a few seconds\n");
        bf_state = 1, bf_ntex = bf_pass = 0;
        return;
    }
    vk_end_pass();
    int was = bf_state;
    bf_state = 0;  // (the reads below aren't the game's passes)
    if (was < 3)
        for (int i = 0; i < bf_ntex; i++) {
            TexBackend *b = bf_tex[i] ? bf_tex[i]->backend : NULL;
            BfScan s;
            if (b && b->image && bf_float(b->format) && bf_scan(b, &s)) bf_log_scan(was == 1 ? "frame 1 end, texture" : "frame 2 end, texture", i, 0, b, &s);
        }
    if (was == 2) {
        bf_npx = 0;
        if (bf_firstbad.set) {
            LOG("[bright] first pass with invalid pixels: %d\n", bf_firstbad.pass);
            for (uint32_t i = 0; i < bf_firstbad.s.nbad; i++) bf_add_px(bf_firstbad.s.badx[i], bf_firstbad.s.bady[i], bf_firstbad.w, bf_firstbad.h, "invalid", 0);
        }
        if (bf_top.set) {
            LOG("[bright] brightest pass: %d\n", bf_top.pass);
            for (uint32_t i = 0; i < bf_top.s.ntop; i++) bf_add_px(bf_top.s.topx[i], bf_top.s.topy[i], bf_top.w, bf_top.h, "bright", bf_top.s.topv[i]);
        }
        if (!bf_rec) bf_rec = malloc(BF_RECS * sizeof *bf_rec);
        if (!bf_buf && bf_rec) {
            VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)BF_RECS * BF_PX * 16, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
            VmaAllocationCreateInfo ai = {.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                          .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT};
            VmaAllocationInfo info;
            if (vmaCreateBuffer(g_vk.vma, &bi, &ai, &bf_buf, &bf_mem, &info) == VK_SUCCESS) bf_ptr = info.pMappedData;
            else bf_buf = VK_NULL_HANDLE, LOG("[bright] no memory for the third frame\n");
        }
    } else if (was == 3) bf_report();
    if (was == 1) bf_firstbad.set = bf_top.set = false;
    bf_ntex = bf_pass = bf_nfs = 0, bf_draw = bf_nrec = bf_lost = 0;
    bf_state = was == 3 ? 0 : was + 1;
}
static void bf_texture_destroyed(NvnTexture *t) { for (int i = 0; i < bf_ntex; i++) if (bf_tex[i] == t) bf_tex[i] = NULL; }

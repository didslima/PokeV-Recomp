// Raw BC block shadow cache for textures populated via copy_buffer_to_texture on GPUs without textureCompressionBC.
// SV encodes photos/portraits to linear BC1 on CPU, uploads via CopyBufferToTexture, and reads them back via
// CopyTextureToBuffer; skipping that readback left the reloaded buffer all zeros.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define BC_SHADOW_MAX 8
#define BC_SHADOW_CAP (16ull << 20)

typedef struct {
    uint64_t addr, used;
    uint32_t w, h, nz, format, wb, hb, bsz;
    int level;
    uint8_t *blocks;
} BcShadow;

static BcShadow g_bc_shadow[BC_SHADOW_MAX];
static uint64_t g_bc_shadow_tick;

static inline bool bc_shadow_calc_size(uint32_t w, uint32_t h, uint32_t nz, uint32_t bsz,
                                       uint32_t *out_wb, uint32_t *out_hb, uint64_t *out_need) {
    if (!w || !h || !nz || !bsz) return false;
    uint32_t wb = ((w - 1u) >> 2) + 1u;
    uint32_t hb = ((h - 1u) >> 2) + 1u;
    if ((uint64_t)wb > BC_SHADOW_CAP / bsz) return false;
    uint64_t row = (uint64_t)wb * bsz;
    if ((uint64_t)hb > BC_SHADOW_CAP / row) return false;
    uint64_t img = row * hb;
    if ((uint64_t)nz > BC_SHADOW_CAP / img) return false;
    if (out_wb) *out_wb = wb;
    if (out_hb) *out_hb = hb;
    if (out_need) *out_need = img * nz;
    return true;
}

static inline void bc_shadow_invalidate(uint64_t addr) {
    if (!addr) return;
    for (int i = 0; i < BC_SHADOW_MAX; i++) {
        if (g_bc_shadow[i].blocks && g_bc_shadow[i].addr == addr) {
            free(g_bc_shadow[i].blocks);
            memset(&g_bc_shadow[i], 0, sizeof g_bc_shadow[i]);
        }
    }
}

static inline void bc_shadow_clear(void) {
    for (int i = 0; i < BC_SHADOW_MAX; i++) {
        free(g_bc_shadow[i].blocks);
        memset(&g_bc_shadow[i], 0, sizeof g_bc_shadow[i]);
    }
    g_bc_shadow_tick = 0;
}

static inline BcShadow *bc_shadow_find(uint64_t addr, int level, uint32_t w, uint32_t h, uint32_t nz, uint32_t format) {
    if (!addr || !w || !h || !nz) return NULL;
    for (int i = 0; i < BC_SHADOW_MAX; i++) {
        BcShadow *s = &g_bc_shadow[i];
        if (s->blocks && s->addr == addr && s->level == level && s->w == w && s->h == h && s->nz == nz && s->format == format) {
            s->used = ++g_bc_shadow_tick;
            return s;
        }
    }
    return NULL;
}

static inline bool bc_shadow_store_slice(uint64_t addr, int level, uint32_t w, uint32_t h, uint32_t nz, uint32_t format,
                                         uint32_t bsz, const uint8_t *slice, int ox, int oy, uint32_t z, uint32_t rw, uint32_t rh) {
    if (!addr || !slice || ox < 0 || oy < 0 || (ox & 3) || (oy & 3) || z >= nz || !rw || !rh) return false;
    uint32_t wb, hb;
    uint64_t need;
    if (!bc_shadow_calc_size(w, h, nz, bsz, &wb, &hb, &need)) return false;
    uint64_t bx0 = (uint32_t)ox >> 2, by0 = (uint32_t)oy >> 2;
    uint64_t rwb = (((uint64_t)rw - 1u) >> 2) + 1u;
    uint64_t rhb = (((uint64_t)rh - 1u) >> 2) + 1u;
    if (bx0 > wb || rwb > wb - bx0 || by0 > hb || rhb > hb - by0) return false;
    BcShadow *sh = bc_shadow_find(addr, level, w, h, nz, format);
    if (sh && sh->bsz != bsz) {
        bc_shadow_invalidate(addr);
        sh = NULL;
    }
    if (!sh) {
        int slot = 0;
        for (int i = 0; i < BC_SHADOW_MAX; i++) {
            if (!g_bc_shadow[i].blocks) { slot = i; break; }
            if (g_bc_shadow[i].used < g_bc_shadow[slot].used) slot = i;
        }
        sh = &g_bc_shadow[slot];
        free(sh->blocks);
        memset(sh, 0, sizeof *sh);
        sh->blocks = calloc(1, (size_t)need);
        if (!sh->blocks) return false;
        sh->addr = addr; sh->level = level; sh->w = w; sh->h = h; sh->nz = nz;
        sh->format = format; sh->wb = wb; sh->hb = hb; sh->bsz = bsz;
    }
    sh->used = ++g_bc_shadow_tick;
    uint64_t dst_row = (uint64_t)sh->wb * bsz, dst_img = dst_row * sh->hb;
    uint64_t src_row = rwb * bsz;
    for (uint64_t y = 0; y < rhb; y++)
        memcpy(sh->blocks + (uint64_t)z * dst_img + (by0 + y) * dst_row + bx0 * bsz,
               slice + y * src_row, (size_t)src_row);
    return true;
}

static inline bool bc_shadow_read_region(uint64_t addr, int level, uint32_t w, uint32_t h, uint32_t nz, uint32_t format,
                                         int ox, int oy, int oz, uint32_t rw, uint32_t rh, uint32_t rnz,
                                         uint8_t *dst, uint64_t row, uint64_t img) {
    if (!dst || ox < 0 || oy < 0 || oz < 0 || (ox & 3) || (oy & 3) || !rw || !rh || !rnz) return false;
    BcShadow *sh = bc_shadow_find(addr, level, w, h, nz, format);
    if (!sh || !sh->bsz) return false;
    uint64_t bx0 = (uint32_t)ox >> 2, by0 = (uint32_t)oy >> 2, z0 = (uint32_t)oz;
    uint64_t rwb = (((uint64_t)rw - 1u) >> 2) + 1u;
    uint64_t rhb = (((uint64_t)rh - 1u) >> 2) + 1u;
    if (bx0 > sh->wb || rwb > sh->wb - bx0 || by0 > sh->hb || rhb > sh->hb - by0 ||
        z0 > sh->nz || (uint64_t)rnz > sh->nz - z0) return false;
    if (rwb > UINT64_MAX / sh->bsz) return false;
    uint64_t copy_row = rwb * sh->bsz;
    if (row < copy_row || (row && rhb > img / row) || (img && (uint64_t)rnz > UINT64_MAX / img)) return false;
    uint64_t src_row = (uint64_t)sh->wb * sh->bsz, src_img = src_row * sh->hb;
    for (uint64_t z = 0; z < rnz; z++)
        for (uint64_t y = 0; y < rhb; y++)
            memcpy(dst + z * img + y * row,
                   sh->blocks + (z0 + z) * src_img + (by0 + y) * src_row + bx0 * sh->bsz,
                   (size_t)copy_row);
    return true;
}

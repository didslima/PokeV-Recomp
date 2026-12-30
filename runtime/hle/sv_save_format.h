// Pokémon Scarlet / Violet's save (SCBlock format, as PKHeX's SwishCrypto reads it): the whole file XORed with a fixed pad,
// then blocks of key, type and data, each XORed with a stream made from its key, and at the end a SHA-256.
// Used by sv_prologue.c and sv_starter_raids.c (which change one) and sv_opposite_save.c (which only looks).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t PAD[127] = {
    0xa0, 0x92, 0xd1, 0x06, 0x07, 0xdb, 0x32, 0xa1, 0xae, 0x01, 0xf5, 0xc5, 0x1e, 0x84, 0x4f, 0xe3,
    0x53, 0xca, 0x37, 0xf4, 0xa7, 0xb0, 0x4d, 0xa0, 0x18, 0xb7, 0xc2, 0x97, 0xda, 0x5f, 0x53, 0x2b,
    0x75, 0xfa, 0x48, 0x16, 0xf8, 0xd4, 0x8a, 0x6f, 0x61, 0x05, 0xf4, 0xe2, 0xfd, 0x04, 0xb5, 0xa3,
    0x0f, 0xfc, 0x44, 0x92, 0xcb, 0x32, 0xe6, 0x1b, 0xb9, 0xb1, 0x2e, 0x01, 0xb0, 0x56, 0x53, 0x36,
    0xd2, 0xd1, 0x50, 0x3d, 0xde, 0x5b, 0x2e, 0x0e, 0x52, 0xfd, 0xdf, 0x2f, 0x7b, 0xca, 0x63, 0x50,
    0xa4, 0x67, 0x5d, 0x23, 0x17, 0xc0, 0x52, 0xe1, 0xa6, 0x30, 0x7c, 0x2b, 0xb6, 0x70, 0x36, 0x5b,
    0x2a, 0x27, 0x69, 0x33, 0xf5, 0x63, 0x7b, 0x36, 0x3f, 0x26, 0x9b, 0xa3, 0xed, 0x7a, 0x53, 0x00,
    0xa4, 0x48, 0xb3, 0x50, 0x9e, 0x14, 0xa0, 0x52, 0xde, 0x7e, 0x10, 0x2b, 0x1b, 0x77, 0x6e};
static const uint8_t INTRO[64] = {
    0x9e, 0xc9, 0x9c, 0xd7, 0x0e, 0xd3, 0x3c, 0x44, 0xfb, 0x93, 0x03, 0xdc, 0xeb, 0x39, 0xb4, 0x2a,
    0x19, 0x47, 0xe9, 0x63, 0x4b, 0xa2, 0x33, 0x44, 0x16, 0xbf, 0x82, 0xa2, 0xba, 0x63, 0x55, 0xb6,
    0x3d, 0x9d, 0xf2, 0x4b, 0x5f, 0x7b, 0x6a, 0xb2, 0x62, 0x1d, 0xc2, 0x1b, 0x68, 0xe5, 0xc8, 0xb5,
    0x3a, 0x05, 0x90, 0x00, 0xe8, 0xa8, 0x10, 0x3d, 0xe2, 0xec, 0xf0, 0x0c, 0xb2, 0xed, 0x4f, 0x6d};
static const uint8_t OUTRO[64] = {
    0xd6, 0xc0, 0x1c, 0x59, 0x8b, 0xc8, 0xb8, 0xcb, 0x46, 0xe1, 0x53, 0xfc, 0x82, 0x8c, 0x75, 0x75,
    0x13, 0xe0, 0x45, 0xdf, 0x32, 0x69, 0x3c, 0x75, 0xf0, 0x59, 0xf8, 0xd9, 0xa2, 0x5f, 0xb2, 0x17,
    0xe0, 0x80, 0x52, 0xdb, 0xea, 0x89, 0x73, 0x99, 0x75, 0x79, 0xaf, 0xcb, 0x2e, 0x80, 0x07, 0xe6,
    0xf1, 0x26, 0xe0, 0x03, 0x0a, 0xe6, 0x6f, 0xf6, 0x41, 0xbf, 0x7e, 0x59, 0xc2, 0xae, 0x55, 0xfd};

static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }
static void sha_block(uint32_t h[8], const uint8_t *p) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, h, sizeof v);
    for (int i = 0; i < 64; i++) {
        uint32_t a = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
        uint32_t b = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += a, v[0] = a + b;
    }
    for (int i = 0; i < 8; i++) h[i] += v[i];
}
// The file's hash: of INTRO, its bytes and OUTRO. INTRO and OUTRO are a block each, so the whole is taken in three parts
static void save_hash(const uint8_t *p, size_t n, uint8_t out[32]) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t end[256] = {0};
    size_t whole = n / 64 * 64, m = n - whole, len;
    sha_block(h, INTRO);
    for (size_t i = 0; i < whole; i += 64) sha_block(h, p + i);
    memcpy(end, p + whole, m), memcpy(end + m, OUTRO, 64), end[m + 64] = 0x80;
    len = (m + 64 + 9 + 63) / 64 * 64;
    uint64_t bits = (64 + n + 64) * 8;
    for (int i = 0; i < 8; i++) end[len - 1 - i] = (uint8_t)(bits >> 8 * i);
    for (size_t i = 0; i < len; i += 64) sha_block(h, end + i);
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

// The stream a block is XORed with: 32 bits at a time from its key
typedef struct { uint32_t s, at; } Stream;
static uint32_t step(uint32_t s) { return s ^= s << 2, s ^= s >> 15, s ^= s << 13; }
static Stream stream(uint32_t key) {
    Stream t = {key, 0};
    for (int i = __builtin_popcount(key); i-- > 0;) t.s = step(t.s);
    return t;
}
static uint8_t stream_at(Stream *t, uint32_t at) {  // (forward only)
    for (; t->at / 4 < at / 4; t->at = t->at / 4 * 4 + 4) t->s = step(t->s);
    return (uint8_t)(t->s >> 8 * (at % 4));
}

typedef struct { uint8_t *p; size_t n; } Save;  // (its bytes without the fixed pad and the hash)
typedef struct { uint32_t key, head, len; uint8_t type, *p; } Block;  // p: its type's byte; head: bytes before the data
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static bool next_block(const Save *s, size_t *at, Block *b) {
    static const uint8_t size[18] = {[3] = 1, [8] = 1, [9] = 2, [10] = 4, [11] = 8, [12] = 1, [13] = 2, [14] = 4, [15] = 8, [16] = 4, [17] = 8};
    if (*at + 10 > s->n) return false;
    b->key = rd32(s->p + *at), b->p = s->p + *at + 4;
    uint8_t h[6];
    Stream t = stream(b->key);
    for (int i = 0; i < 6; i++) h[i] = b->p[i] ^ stream_at(&t, (uint32_t)i);
    b->type = h[0], b->head = 1, b->len = 0;
    if (b->type == 4) b->head = 5, b->len = rd32(h + 1);
    else if (b->type == 5) {
        if (h[5] >= 18 || !size[h[5]] || rd32(h + 1) > s->n) return false;
        b->head = 6, b->len = rd32(h + 1) * size[h[5]];
    } else if (b->type < 1 || b->type > 17 || (b->type > 3 && b->type < 8)) return false;
    else if (b->type > 3) b->len = size[b->type];
    if (b->len > s->n || *at + 4 + b->head + b->len > s->n) return false;
    *at += 4 + b->head + b->len;
    return true;
}
static bool find_block(const Save *s, uint32_t key, Block *b) {
    for (size_t at = 0; next_block(s, &at, b);) if (b->key == key) return true;
    return false;
}

static void pad(uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) p[i] ^= PAD[i % sizeof PAD]; }

// s->p: n bytes, a whole file's. False: they aren't (and are left as they were)
static bool save_open(Save *s, size_t n) {
    uint8_t h[32];
    s->n = n - 32;
    save_hash(s->p, s->n, h);
    if (memcmp(h, s->p + s->n, 32)) return false;
    pad(s->p, s->n);
    return true;
}
__attribute__((unused)) static bool save_read(const char *path, Save *s) {
    FILE *f = fopen(path, "rb");
    long n = 0;
    s->p = NULL;
    if (f && !fseek(f, 0, SEEK_END) && (n = ftell(f)) > 1024 && n < 64 << 20 && !fseek(f, 0, SEEK_SET) && (s->p = malloc((size_t)n)) &&
        fread(s->p, 1, (size_t)n, f) == (size_t)n && save_open(s, (size_t)n)) {
        fclose(f);
        return true;
    }
    if (f) fclose(f);
    free(s->p), s->p = NULL;
    return false;
}

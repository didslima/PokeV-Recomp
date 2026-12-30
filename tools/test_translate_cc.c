// Unit tests for Maxwell condition-code handling and translator diagnostics (runtime/nvn/maxwell/translate.c).
// Build & run:
//   gcc -O2 -Wall -Wextra tools/test_translate_cc.c runtime/nvn/maxwell/translate.c -o /tmp/test_translate_cc -lm && /tmp/test_translate_cc
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/nvn/maxwell/shader.h"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); } } while (0)

static char g_log[4096];
static int g_log_calls;

static void capture_log(const char *line) {
    g_log_calls++;
    size_t used = strlen(g_log);
    if (used + strlen(line) + 1 < sizeof g_log) strcat(g_log, line);
}

static size_t build_frag(uint8_t *buf, const uint64_t *insns, size_t ninsns) {
    memset(buf, 0, 0x230);
    uint32_t omap = 0xF;
    memcpy(buf + 0x30 + 0x48, &omap, 4);
    uint64_t *code = (uint64_t *)(buf + 0x80);
    size_t w = 0;
    for (size_t i = 0; i < ninsns;) {
        code[w++] = 0x001f8000fc0007e0ull;  // scheduling word
        for (int k = 0; k < 3; k++)
            code[w++] = (i < ninsns) ? insns[i++] : 0x50b0000000070000ull;  // NOP
    }
    code[w++] = 0x001f8000fc0007e0ull;
    code[w++] = 0xe30000000007000full;  // EXIT
    code[w++] = 0xe2400fffff87000full;  // BRA self
    code[w++] = 0xe2400fffff87000full;
    return 0x80 + w * 8;
}

static uint64_t enc_iset_imm(int d, int a, int imm, int cmp, bool is_signed, bool wcc) {
    return 0x3650000000000000ull |
           ((uint64_t)(d & 0xff)) |
           ((uint64_t)(a & 0xff) << 8) |
           ((uint64_t)7 << 16) |
           ((uint64_t)(imm & 0x7ffff) << 20) |
           ((uint64_t)7 << 39) |
           ((uint64_t)(wcc ? 1 : 0) << 47) |
           ((uint64_t)(is_signed ? 1 : 0) << 48) |
           ((uint64_t)(cmp & 7) << 49);
}

static uint64_t enc_bra(int pr, int cc_cond, int32_t off) {
    return 0xe240000000000000ull |
           ((uint64_t)(cc_cond & 0x1f)) |
           ((uint64_t)(pr & 7) << 16) |
           ((uint64_t)(off & 0xffffff) << 20);
}

static uint64_t enc_i2i_reg_s32(int d, int b, bool wcc) {
    // dt = S32 (dsz=2 at 8..9, dsg=1 at 12), st = S32 (ssz=2 at 10..11, ssg=1 at 13)
    return 0x5ce0000000000000ull |
           ((uint64_t)(d & 0xff)) |
           ((uint64_t)2 << 8) | ((uint64_t)2 << 10) | ((uint64_t)1 << 12) | ((uint64_t)1 << 13) |
           ((uint64_t)7 << 16) |
           ((uint64_t)(b & 0xff) << 20) |
           ((uint64_t)(wcc ? 1 : 0) << 47);
}

static uint64_t enc_iadd_reg(int d, int a, int b, bool wcc) {
    return 0x5c10000000000000ull |
           ((uint64_t)(d & 0xff)) |
           ((uint64_t)(a & 0xff) << 8) |
           ((uint64_t)7 << 16) |
           ((uint64_t)(b & 0xff) << 20) |
           ((uint64_t)(wcc ? 1 : 0) << 47);
}

static void test_hair_iset_bra_cc(void) {
    uint8_t buf[1024];
    uint64_t insns[] = {
        enc_iset_imm(255, 47, 7, 5, false, true),  // ISET.NE.CC RZ, R47, 7
        enc_bra(0, 13, 16),                        // @P0 BRA CC.NEU, +16
        0x50b0000000070000ull,                     // NOP
    };
    size_t len = build_frag(buf, insns, 3);
    ShaderKey key = {.glsl = 1};
    g_log[0] = 0;
    g_log_calls = 0;
    ShaderInfo *si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
    CHECK(si && si->msl);
    CHECK(strstr(si->msl, "bool ccz = false, ccs = false;") != NULL);
    CHECK(strstr(si->msl, "ccz = ccv == 0u; ccs = int(ccv) < 0;") != NULL);
    CHECK(strstr(si->msl, "if (p0 && !ccz)") != NULL);
    CHECK(g_log_calls == 0);
    maxwell_free(si);
}

static void test_i2i_cc_aliasing(void) {
    uint8_t buf[1024];
    uint64_t insns[] = {
        enc_i2i_reg_s32(3, 3, true),  // I2I.S32.S32.CC R3, R3 (d == b)
    };
    size_t len = build_frag(buf, insns, 1);
    ShaderKey key = {.glsl = 1};
    ShaderInfo *si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
    CHECK(si && si->msl);
    const char *cc = strstr(si->msl, "uint ccv = uint(int(r3)); ccz = ccv == 0u; ccs = int(ccv) < 0;");
    const char *wr = strstr(si->msl, "r3 = ccv;");
    CHECK(cc != NULL && wr != NULL && wr > cc);
    maxwell_free(si);
}

static uint64_t expected_fs_hash(const uint8_t *blob, size_t len) {
    uint64_t h = 1469598103934665603ull;
    CHECK(len >= 0x230);
    const uint8_t *p = blob + 0x30;
    for (size_t i = 0; i < 0x200; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}

static void test_iadd_cc_without_zs_read_is_silent(void) {
    uint8_t buf[1024];
    uint64_t insns[] = {
        enc_iadd_reg(2, 3, 4, true), // IADD.CC (64-bit address math: carry only, no Z/S reader)
    };
    size_t len = build_frag(buf, insns, 1);
    ShaderKey key = {.glsl = 1};
    g_log[0] = 0;
    g_log_calls = 0;
    ShaderInfo *si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
    CHECK(si && si->msl);
    CHECK(g_log_calls == 0);
    maxwell_free(si);
}

static void test_unmodelled_cc_diag_deduped(void) {
    uint8_t buf[1024];
    uint64_t insns[] = {
        enc_bra(7, 7, 16),           // BRA CC.NUM (unmodelled test code 7; also marks reads_zs_cc)
        enc_bra(7, 7, 8),            // duplicate in same shader -> must not log twice
        enc_iadd_reg(2, 3, 4, true), // IADD.CC (updates cc, not ccz/ccs) -> warns because shader reads Z/S
        enc_iadd_reg(5, 6, 7, true), // duplicate in same shader -> must not log twice
    };
    size_t len = build_frag(buf, insns, 4);
    if (len < 0x230) len = 0x230;
    char want_hash[32];
    snprintf(want_hash, sizeof want_hash, "%016llx", (unsigned long long)expected_fs_hash(buf, len));
    ShaderKey key = {.glsl = 1};
    g_log[0] = 0;
    g_log_calls = 0;
    ShaderInfo *si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
    CHECK(si && si->msl);
    CHECK(strstr(g_log, "unmodelled BRA CC test (code=7)") != NULL);
    CHECK(strstr(g_log, "unmodelled IADD.CC Z/S flags") != NULL);
    CHECK(strstr(g_log, want_hash) != NULL);
    CHECK(g_log_calls == 2);
    maxwell_free(si);

    // Translating the exact same shader again stays deduplicated.
    g_log_calls = 0;
    si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
    CHECK(si && si->msl);
    CHECK(g_log_calls == 0);
    maxwell_free(si);
}

static void test_bra_cc_not_starved_by_iadd_cc(void) {
    uint8_t buf[1024];
    ShaderKey key = {.glsl = 1};
    // Fill > 64 distinct shaders that emit IADD.CC Z/S warnings (with a valid BRA CC.EQ reader).
    for (int i = 0; i < 70; i++) {
        uint64_t insns[] = {
            enc_iadd_reg(2, 3, 4 + (i % 20), true),
            enc_bra(7, 2, 16), // BRA CC.EQ (valid test, sets reads_zs_cc)
            enc_iset_imm(255, 47, i + 1, 5, false, true),
        };
        size_t len = build_frag(buf, insns, 3);
        ShaderInfo *si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
        CHECK(si && si->msl);
        maxwell_free(si);
    }
    // A brand-new shader with an unmodelled BRA CC test must STILL be logged (separate table).
    uint64_t insns[] = {
        enc_bra(7, 7, 16), // BRA CC.NUM (code=7)
        enc_bra(7, 8, 8),  // ignored (same bit in same shader)
    };
    size_t len = build_frag(buf, insns, 2);
    g_log[0] = 0;
    g_log_calls = 0;
    ShaderInfo *si = maxwell_translate(buf, len, STAGE_FRAGMENT, &key);
    CHECK(si && si->msl);
    CHECK(strstr(g_log, "unmodelled BRA CC test (code=7)") != NULL);
    CHECK(g_log_calls == 1);
    maxwell_free(si);
}

int main(void) {
    maxwell_diag_log = capture_log;
    CHECK(maxwell_translator_id() && strlen(maxwell_translator_id()) > 0);
    test_hair_iset_bra_cc();
    test_i2i_cc_aliasing();
    test_iadd_cc_without_zs_read_is_silent();
    test_unmodelled_cc_diag_deduped();
    test_bra_cc_not_starved_by_iadd_cc();
    printf("test_translate_cc: all passed\n");
    return 0;
}

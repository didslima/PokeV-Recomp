"""Pokémon Scarlet & Violet widescreen projection (Phase 1):
1. The math (tools/test_widescreen_proj.c against runtime/nvn/output_scale.c and f_7000cf0ef4's perspective math).
2. Runtime widescreen_frame_boxed() & rt_sv_proj_* (runtime/hle/widescreen.c): Violet (g_game_is_la=0) is never
   globally boxed, while Link's Awakening (g_game_is_la=1) preserves its boxing rules.
3. The generator patches (tools/sv_patches.py): all 4 sites (2 branches x half_fovy + aspect) compiled against a
   stand-in CPU context, verifying register I/O, upper-bit clearing, guest memory preservation, and word assertions.
SV_MAIN=<exefs/main of 3.0.1>: also checks the 4 patch sites' words in the real executable (needs lz4)."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import sv_patches  # noqa: E402

CC = shlex.split(os.environ.get('CC', 'clang'))
BASE = 0x7000000000

SITE_B1_HFOV = 0x7000cf1168
SITE_B1_ASP  = 0x7000cf11e8
SITE_B2_HFOV = 0x7000cf182c
SITE_B2_ASP  = 0x7000cf18a4
SITE_LUA_PROJ = 0x700236e4b4

WORDS = {
    SITE_B1_HFOV - 0x2c: 0xbd418e60,  # ldr s0, [x19, #0x18c]
    SITE_B1_HFOV - 0x28: 0x1e2c1001,  # fmov s1, #0.5
    SITE_B1_HFOV:        0x1e210800,  # fmul s0, s0, s1
    SITE_B1_ASP:         0xbd419270,  # ldr s16, [x19, #0x190]
    SITE_B2_HFOV - 0x2c: 0xbd418e60,  # ldr s0, [x19, #0x18c]
    SITE_B2_HFOV - 0x28: 0x1e2c1001,  # fmov s1, #0.5
    SITE_B2_HFOV:        0x1e210800,  # fmul s0, s0, s1
    SITE_B2_ASP:         0xbd419264,  # ldr s4, [x19, #0x190]
    SITE_LUA_PROJ - 0x4: 0xd63f0020,  # blr x1 (Camera::GetProjMatrix)
    SITE_LUA_PROJ:       0x52800028,  # mov w8, #1
    SITE_LUA_PROJ + 0xc: 0xad0187e0,  # stp q0, q1, [sp, #48]
}
failed = 0


class FakeNso:
    def __init__(self, words):
        max_off = max(a - BASE for a in words) + 0x10
        self.image = bytearray(max_off)
        for a, w in words.items():
            struct.pack_into('<I', self.image, a - BASE, w)


class FakeGen:
    base = BASE

    def __init__(self, words):
        self.nso = FakeNso(words)


def check(ok, what):
    global failed
    print(('ok   ' if ok else 'FAIL ') + what)
    failed += not ok


with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    # 1. the math
    exe = d / 'widescreen-proj-test'
    subprocess.run(CC + ['-std=gnu11', '-O1', '-Iruntime', 'runtime/nvn/output_scale.c', 'tools/test_widescreen_proj.c',
                         '-lm', '-o', str(exe)], cwd=ROOT, check=True)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    print(r.stdout, end='')
    check(r.returncode == 0, 'projection math (tools/test_widescreen_proj.c)')

    # 2. widescreen_frame_boxed() & rt_sv_proj_* in runtime/hle/widescreen.c
    box_src = d / 'box_test.c'
    box_src.write_text('''#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"
#include "rt.h"
#include "game_addresses.h"

int g_game_is_la = 0;
uint8_t *g_mem_base = NULL;
static GameAddrs g_stub_ga;
const GameAddrs *g_ga = &g_stub_ga;
Settings g_settings = {.aspect = ASPECT_UNLOCKED};
static int g_stub_in_play = 0;
static char g_stub_level[32] = "Field";
static uint64_t g_stub_ps_ptr = 0;

int game_in_play(void) { return g_stub_in_play; }
uint64_t renderer_present_count(void) { return 0; }
uint64_t renderer_exec_frame(void) { return 0; }

extern bool widescreen_frame_boxed(uint64_t frame);
extern bool widescreen_ui_boxed(const float *u, uint64_t size);
extern bool widescreen_ui_boxed_draw(const float *u, uint64_t size, int ntex,
                                     const float (*tex_sc)[2], const uint32_t (*tex_wh)[2],
                                     const bool *tex_gpu);
extern bool widescreen_ui_frustum_ubo(const float *u, uint64_t size, float k, float ky, float *out);
extern void rt_sv_lua_proj_matrix(float col0[4], float col1[4], const float col2[4]);
extern bool widescreen_ui_pane_partial(const float *u, uint64_t size);
extern void widescreen_set_factor(float f);
extern float rt_sv_proj_aspect(float aspect);
extern float rt_sv_proj_half_fovy(float half_fovy, float aspect);

int main(void) {
    /* Make GA(PLAYER_STATUS_PTR) point to g_stub_ps_ptr holding (uintptr_t)g_stub_level */
    g_stub_ps_ptr = (uintptr_t)g_stub_level;
    g_stub_ga.PLAYER_STATUS_PTR = (uintptr_t)&g_stub_ps_ptr;

    /* Violet (g_game_is_la == 0): never globally boxed, even when game_in_play() == 0 */
    g_game_is_la = 0;
    g_stub_in_play = 0;
    int ok = !widescreen_frame_boxed(100) && !widescreen_frame_boxed(101);

    /* Link's Awakening (g_game_is_la == 1): boxed when not in play, unboxed on "Field", boxed in interior */
    g_game_is_la = 1;
    g_stub_in_play = 0;
    ok = ok && widescreen_frame_boxed(102);
    g_stub_in_play = 1;
    strcpy(g_stub_level, "Field");
    ok = ok && !widescreen_frame_boxed(103);
    strcpy(g_stub_level, "House01");
    ok = ok && widescreen_frame_boxed(104);

    /* rt_sv_proj_aspect / rt_sv_proj_half_fovy integration */
    widescreen_set_factor(2.0f);
    float a32 = rt_sv_proj_aspect(16.0f / 9.0f);
    float h32 = rt_sv_proj_half_fovy(0.4f, 16.0f / 9.0f);
    float a_non169 = rt_sv_proj_aspect(4.0f / 3.0f);
    ok = ok && fabsf(a32 - 32.0f / 9.0f) < 1e-6f && h32 == 0.4f && fabsf(a_non169 - 4.0f / 3.0f) < 1e-6f;

    widescreen_set_factor(1.0f);
    float a16 = rt_sv_proj_aspect(16.0f / 9.0f);
    ok = ok && a16 == 16.0f / 9.0f;

    /* widescreen_ui_boxed(): 560-byte ui2d panes and 128-byte font text in Violet */
    g_game_is_la = 0;
    float pane[140] = {0};
    pane[0] = 1.0f / 960.0f; pane[5] = 1.0f / 540.0f; pane[10] = -0.00125f; pane[15] = 1.0f;
    pane[16] = 1.0f; pane[19] = 780.0f; pane[21] = 1.0f; pane[23] = -360.0f; pane[26] = 1.0f;
    pane[132] = 340.0f; pane[133] = 340.0f; pane[134] = -170.0f; pane[135] = 170.0f;  /* minimap pane */
    ok = ok && widescreen_ui_boxed(pane, sizeof pane);

    /* Fullscreen 560-byte pane (fade/backdrop) must NOT be boxed */
    pane[19] = 0.0f; pane[23] = 0.0f;
    pane[132] = 1920.0f; pane[133] = 1080.0f; pane[134] = -960.0f; pane[135] = 540.0f;
    ok = ok && !widescreen_ui_boxed(pane, sizeof pane);
    ok = ok && !widescreen_ui_boxed_draw(pane, sizeof pane, 0, NULL, NULL, NULL);

    /* Fullscreen 560-byte pane with static 16:9 artwork (Title Screen, DLC promo) MUST be boxed */
    const float sc_static[1][2] = {{1.0f, 1.0f}};
    const uint32_t wh_1080[1][2] = {{1920, 1080}};
    const uint32_t wh_720[1][2] = {{1280, 720}};
    const bool gpu_false[1] = {false};
    const bool gpu_true[1] = {true};
    ok = ok && widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_1080, NULL);
    ok = ok && widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_1080, gpu_false);
    ok = ok && widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_720, gpu_false);

    /* Fullscreen 560-byte pane with GPU-owned 1920x1080 snapshot (cutscene transition) must NOT be boxed */
    ok = ok && !widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_1080, gpu_true);
    const float sc_static2[2][2] = {{1.0f, 1.0f}, {1.0f, 1.0f}};
    const uint32_t wh_1080_2[2][2] = {{1920, 1080}, {1920, 1080}};
    const bool gpu_mixed[2] = {false, true};
    ok = ok && !widescreen_ui_boxed_draw(pane, sizeof pane, 2, sc_static2, wh_1080_2, gpu_mixed);

    /* Fullscreen 560-byte pane with reshaped ultrawide RT or non-16:9 / tiny texture must NOT be boxed */
    const float sc_wide[1][2] = {{4.0f, 2.0f}};
    const uint32_t wh_540[1][2] = {{960, 540}};
    const uint32_t wh_sq[1][2] = {{1024, 1024}};
    const uint32_t wh_tiny[1][2] = {{16, 9}};
    ok = ok && !widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_wide, wh_540, NULL);
    ok = ok && !widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_sq, NULL);
    ok = ok && !widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_tiny, NULL);

    /* Partial pane (logo / button / minimap) stays boxed via widescreen_ui_boxed_draw even with ntex=0 or gpu_owned */
    pane[132] = 720.0f; pane[133] = 432.0f; pane[134] = -360.0f; pane[135] = 216.0f;
    ok = ok && widescreen_ui_boxed_draw(pane, sizeof pane, 0, NULL, NULL, NULL);
    ok = ok && widescreen_ui_boxed_draw(pane, sizeof pane, 1, sc_static, wh_1080, gpu_true);

    /* 128-byte font text draw must be boxed (unrotated and 2D-rotated at any angle) */
    float text[32] = {0};
    text[0] = 1.0f / 960.0f; text[3] = 0.4276f;
    text[5] = -1.0f / 540.0f; text[7] = 0.9148f;
    text[10] = -0.00125f; text[15] = 1.0f;
    ok = ok && widescreen_ui_boxed(text, sizeof text);

    const float degs[] = {30.0f, 45.0f, 90.0f, 180.0f, 270.0f, -45.0f};
    for (size_t i = 0; i < sizeof degs / sizeof degs[0]; i++) {
        float rad = degs[i] * (float)M_PI / 180.0f;
        float c = cosf(rad), s = sinf(rad), scale = 1.25f;
        float rtext[32] = {0};
        rtext[0] = (scale * c) / 960.0f;  rtext[1] = (-scale * s) / 960.0f; rtext[3] = 0.375f;
        rtext[4] = (-scale * s) / 540.0f; rtext[5] = (-scale * c) / 540.0f; rtext[7] = 0.181f;
        rtext[10] = -0.00125f; rtext[15] = 1.0f;
        ok = ok && widescreen_ui_boxed(rtext, sizeof rtext);
    }

    /* Captured Pokédex 90-degree rotated 128-byte font draw must be boxed */
    float pokedex90[32] = {0};
    pokedex90[1] = -0.00104167f; pokedex90[3] = 0.375f;
    pokedex90[4] = -0.00185185f; pokedex90[7] = 0.181481f;
    pokedex90[10] = -0.00125016f; pokedex90[11] = 0.00112514f; pokedex90[15] = 1.0f;
    ok = ok && widescreen_ui_boxed(pokedex90, sizeof pokedex90);

    /* Non-uniform scale, shear, perspective, 3D tilt, and non-finite 128-byte matrices must NOT be boxed */
    float nonunif[32] = {0};
    nonunif[0] = 2.0f / 960.0f; nonunif[5] = -1.0f / 540.0f; nonunif[15] = 1.0f;
    ok = ok && !widescreen_ui_boxed(nonunif, sizeof nonunif);

    float shear[32] = {0};
    shear[0] = 1.0f / 960.0f; shear[1] = 0.5f / 960.0f; shear[5] = sqrtf(0.75f) / 540.0f; shear[15] = 1.0f;
    ok = ok && !widescreen_ui_boxed(shear, sizeof shear);

    float persp[32] = {0};
    persp[0] = 1.0f / 960.0f; persp[5] = -1.0f / 540.0f; persp[14] = -1.0f; persp[15] = 0.0f;
    ok = ok && !widescreen_ui_boxed(persp, sizeof persp);

    float tilt3d[32] = {0};
    tilt3d[0] = 1.0f / 960.0f; tilt3d[2] = 0.1f; tilt3d[5] = -1.0f / 540.0f; tilt3d[15] = 1.0f;
    ok = ok && !widescreen_ui_boxed(tilt3d, sizeof tilt3d);

    float nanmat[32] = {0};
    nanmat[0] = NAN; nanmat[5] = -1.0f / 540.0f; nanmat[15] = 1.0f;
    ok = ok && !widescreen_ui_boxed(nanmat, sizeof nanmat);

    float infmat[32] = {0};
    infmat[0] = INFINITY; infmat[5] = INFINITY; infmat[15] = 1.0f;
    ok = ok && !widescreen_ui_boxed(infmat, sizeof infmat);

    /* 128-byte 3D / non-16:9 matrix must NOT be boxed */
    float mat3d[32] = {0};
    mat3d[0] = -0.071f; mat3d[1] = 0.975f; mat3d[5] = 0.024f; mat3d[15] = 1.0f;
    ok = ok && !widescreen_ui_boxed(mat3d, sizeof mat3d);
    ok = ok && !widescreen_ui_boxed(NULL, 560) && !widescreen_ui_boxed(pane, 64);

    /* widescreen_ui_frustum_ubo(): 560-byte partial pane & 128-byte text in full-width UI frustum */
    g_game_is_la = 0;
    float out_pane[140] = {0}, out_text[32] = {0};
    pane[19] = 780.0f; pane[23] = -360.0f;
    pane[132] = 340.0f; pane[133] = 340.0f; pane[134] = -170.0f; pane[135] = 170.0f;
    if (getenv("TEST_FRUSTUM_OFF")) {
        ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, 1.0f, out_pane);
        ok = ok && !widescreen_ui_frustum_ubo(text, sizeof text, 2.0f, 1.0f, out_text);
        return !ok;
    }

    /* 32:9 (k = 2.0, ky = 1.0): pixel equivalence with vp_box_16_9 inside [-960, +960] */
    ok = ok && widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, 1.0f, out_pane);
    float orig_ndc_x = pane[0] * 780.0f + pane[3];
    float frus_ndc_x = out_pane[0] * 780.0f + out_pane[3];
    float px_boxed = 3840.0f * 0.5f + orig_ndc_x * (1920.0f * 0.5f);
    float px_frus  = 3840.0f * 0.5f + frus_ndc_x * (3840.0f * 0.5f);
    ok = ok && fabsf(px_boxed - px_frus) < 1e-4f && fabsf(out_pane[5] - pane[5]) < 1e-6f;
    ok = ok && out_pane[132] == pane[132] && out_pane[19] == pane[19];

    /* Unclipped ultrawide projection for a speech bubble placed outside [-960, +960] (e.g. x = -1440 at 32:9) */
    float bubble_ndc_x = out_pane[0] * (-1440.0f) + out_pane[3];
    ok = ok && fabsf(bubble_ndc_x - (-0.75f)) < 1e-6f && fabsf(bubble_ndc_x) < 1.0f;

    /* 21:9 (3440x1440 -> k = 1.34375, ky = 1.0) and taller-than-16:9 (k = 1.0, ky = 4/3) */
    ok = ok && widescreen_ui_frustum_ubo(pane, sizeof pane, 1.34375f, 1.0f, out_pane);
    ok = ok && fabsf(out_pane[0] * (-1200.0f) - (-1200.0f / (960.0f * 1.34375f))) < 1e-6f;
    ok = ok && widescreen_ui_frustum_ubo(pane, sizeof pane, 1.0f, 4.0f / 3.0f, out_pane);
    ok = ok && fabsf(out_pane[0] - pane[0]) < 1e-6f && fabsf(out_pane[5] - pane[5] * 0.75f) < 1e-6f;

    /* 128-byte font text (unrotated and rotated 90-degree Pokédex) */
    ok = ok && widescreen_ui_frustum_ubo(text, sizeof text, 2.0f, 1.0f, out_text);
    ok = ok && fabsf(out_text[0] - text[0] * 0.5f) < 1e-6f && fabsf(out_text[3] - text[3] * 0.5f) < 1e-6f &&
         fabsf(out_text[5] - text[5]) < 1e-6f && fabsf(out_text[7] - text[7]) < 1e-6f;
    ok = ok && widescreen_ui_frustum_ubo(pokedex90, sizeof pokedex90, 2.0f, 1.0f, out_text);
    ok = ok && fabsf(out_text[1] - pokedex90[1] * 0.5f) < 1e-6f && fabsf(out_text[3] - pokedex90[3] * 0.5f) < 1e-6f &&
         fabsf(out_text[4] - pokedex90[4]) < 1e-6f && fabsf(out_text[7] - pokedex90[7]) < 1e-6f;

    /* Fullscreen 560-byte pane (including static 16:9 artwork) must return false so it stays in vp_box_16_9() */
    pane[19] = 0.0f; pane[23] = 0.0f;
    pane[132] = 1920.0f; pane[133] = 1080.0f; pane[134] = -960.0f; pane[135] = 540.0f;
    ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, 1.0f, out_pane);

    /* Invalid inputs and Link's Awakening must return false */
    pane[19] = 780.0f; pane[23] = -360.0f;
    pane[132] = 340.0f; pane[133] = 340.0f; pane[134] = -170.0f; pane[135] = 170.0f;
    ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, 0.0f, 1.0f, out_pane);
    ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, NAN, 1.0f, out_pane);
    ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, INFINITY, out_pane);
    ok = ok && !widescreen_ui_frustum_ubo(NULL, sizeof pane, 2.0f, 1.0f, out_pane);
    ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, 1.0f, NULL);

    /* rt_sv_lua_proj_matrix(): end-to-end 3D -> Lua World-to-Screen -> full-width UI frustum alignment */
    g_game_is_la = 0;
    if (getenv("TEST_LUA_PROJ_OFF")) {
        widescreen_set_factor(2.0f);
        float c0[4] = {0.5f, 0, 0, 0}, c1[4] = {0, 1.8f, 0, 0}, c2[4] = {0, 0, -1.0f, -1.0f};
        rt_sv_lua_proj_matrix(c0, c1, c2);
        return !(fabsf(c0[0] - 0.5f) < 1e-6f && fabsf(c1[1] - 1.8f) < 1e-6f);
    }
    /* 32:9 (wide = 2.0): NPC at camera-space (X=1.5, Y=0.3, Z=-1.0), 16:9 P00=1.0, P11=1.8 */
    widescreen_set_factor(2.0f);
    float c0_32[4] = {1.0f / 2.0f, 0, 0, 0}, c1_32[4] = {0, 1.8f, 0, 0}, c2_32[4] = {0, 0, -1.0f, -1.0f};
    float ndc3d_x = c0_32[0] * 1.5f;  /* +0.75 on 32:9 screen */
    rt_sv_lua_proj_matrix(c0_32, c1_32, c2_32);
    ok = ok && fabsf(c0_32[0] - 1.0f) < 1e-6f && fabsf(c1_32[1] - 1.8f) < 1e-6f;
    float ui_x_32 = 960.0f * (c0_32[0] * 1.5f);  /* +1440 in ui2d space */
    ok = ok && widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, 1.0f, out_pane);
    float ndc_ui_x = out_pane[0] * ui_x_32;      /* +0.75 -> exact match with 3D NPC! */
    ok = ok && fabsf(ndc_ui_x - ndc3d_x) < 1e-6f;

    /* 4:3 (wide = 0.75, Vert+): P11 was multiplied by 0.75, Lua un-reshapes P11 /= 0.75 */
    widescreen_set_factor(0.75f);
    float c0_43[4] = {1.0f, 0, 0, 0}, c1_43[4] = {0, 1.8f * 0.75f, 0, 0}, c2_43[4] = {0, 0, -1.0f, -1.0f};
    float ndc3d_y = c1_43[1] * 0.5f;
    rt_sv_lua_proj_matrix(c0_43, c1_43, c2_43);
    ok = ok && fabsf(c0_43[0] - 1.0f) < 1e-6f && fabsf(c1_43[1] - 1.8f) < 1e-6f;
    float ui_y_43 = 540.0f * (c1_43[1] * 0.5f);
    ok = ok && widescreen_ui_frustum_ubo(pane, sizeof pane, 1.0f, 1.0f / 0.75f, out_pane);
    ok = ok && fabsf(out_pane[5] * ui_y_43 - ndc3d_y) < 1e-6f;

    /* Orthographic matrix (c2[3] == 0) and 16:9 (wide = 1.0) must be untouched */
    widescreen_set_factor(2.0f);
    float oc0[4] = {1.0f / 960.0f, 0, 0, 0}, oc1[4] = {0, 1.0f / 540.0f, 0, 0}, oc2[4] = {0, 0, -0.001f, 0.0f};
    rt_sv_lua_proj_matrix(oc0, oc1, oc2);
    ok = ok && fabsf(oc0[0] - 1.0f / 960.0f) < 1e-6f;
    widescreen_set_factor(1.0f);

    /* Link's Awakening (g_game_is_la == 1): widescreen_ui_boxed() and widescreen_ui_frustum_ubo() stay off */
    g_game_is_la = 1;
    ok = ok && !widescreen_ui_boxed(pane, sizeof pane) && !widescreen_ui_boxed(text, sizeof text);
    ok = ok && !widescreen_ui_frustum_ubo(pane, sizeof pane, 2.0f, 1.0f, out_pane);

    return !ok;
}
''')
    deps_inc = ROOT / 'build/linux/x86_64/deps/include'
    inc_flags = ['-Iruntime'] + ([f'-I{deps_inc}'] if deps_inc.is_dir() else [])
    box_exe = d / 'box-test'
    subprocess.run(CC + ['-std=gnu11', '-O1'] + inc_flags +
                   ['runtime/hle/widescreen.c', str(box_src), '-lm', '-o', str(box_exe)],
                   cwd=ROOT, check=True)
    r = subprocess.run([str(box_exe)], capture_output=True, text=True)
    check(r.returncode == 0, 'runtime/hle/widescreen.c: widescreen_frame_boxed(), rt_sv_proj_*, widescreen_ui_frustum_ubo() and rt_sv_lua_proj_matrix()')
    env_off = dict(os.environ, LARECOMP_WIDE_UI_FRUSTUM='0', TEST_FRUSTUM_OFF='1')
    r_off = subprocess.run([str(box_exe)], capture_output=True, text=True, env=env_off)
    check(r_off.returncode == 0, 'runtime/hle/widescreen.c: LARECOMP_WIDE_UI_FRUSTUM=0 kill switch')
    env_lua_off = dict(os.environ, LARECOMP_SV_LUA_PROJ='0', TEST_LUA_PROJ_OFF='1')
    r_lua_off = subprocess.run([str(box_exe)], capture_output=True, text=True, env=env_lua_off)
    check(r_lua_off.returncode == 0, 'runtime/hle/widescreen.c: LARECOMP_SV_LUA_PROJ=0 kill switch')

    # 3. the generator patches: in the table for 3.0.1, emitted C behaves like the instructions
    table = sv_patches.sv_patches('709bfd6611529864')
    check(table.get(SITE_B1_HFOV) is sv_patches._sv_proj_half_fovy, f'{SITE_B1_HFOV:#x} patched for 3.0.1')
    check(table.get(SITE_B1_ASP) is sv_patches._sv_proj_aspect_s16, f'{SITE_B1_ASP:#x} patched for 3.0.1')
    check(table.get(SITE_B2_HFOV) is sv_patches._sv_proj_half_fovy, f'{SITE_B2_HFOV:#x} patched for 3.0.1')
    check(table.get(SITE_B2_ASP) is sv_patches._sv_proj_aspect_s4, f'{SITE_B2_ASP:#x} patched for 3.0.1')
    check(table.get(SITE_LUA_PROJ) is sv_patches._sv_lua_proj_matrix, f'{SITE_LUA_PROJ:#x} patched for 3.0.1')

    gen = FakeGen(WORDS)
    s_b1_hfov = sv_patches._sv_proj_half_fovy(gen, SITE_B1_HFOV)
    s_b1_asp  = sv_patches._sv_proj_aspect_s16(gen, SITE_B1_ASP)
    s_b2_hfov = sv_patches._sv_proj_half_fovy(gen, SITE_B2_HFOV)
    s_b2_asp  = sv_patches._sv_proj_aspect_s4(gen, SITE_B2_ASP)
    s_lua_prj = sv_patches._sv_lua_proj_matrix(gen, SITE_LUA_PROJ)

    psrc = d / 'patch_test.c'
    psrc.write_text(f'''#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {{ uint64_t x[32]; __uint128_t v[32]; }} Cpu;
static float seen_hfov, seen_hfov_asp, seen_asp;
float rt_sv_proj_half_fovy(float h, float a) {{ seen_hfov = h; seen_hfov_asp = a; return h + 0.1f; }}
float rt_sv_proj_aspect(float a) {{ seen_asp = a; return a * 2.0f; }}
void rt_sv_lua_proj_matrix(float *c0, float *c1, const float *c2) {{ if (c2[3] < -0.5f) c0[0] *= 2.0f; (void)c1; }}
static void site_b1_hfov(Cpu *c) {{ {s_b1_hfov} }}
static void site_b1_asp(Cpu *c)  {{ {s_b1_asp} }}
static void site_b2_hfov(Cpu *c) {{ {s_b2_hfov} }}
static void site_b2_asp(Cpu *c)  {{ {s_b2_asp} }}
static void site_lua_prj(Cpu *c) {{ {s_lua_prj} }}
int main(void) {{
    static float cam[0x200 / 4];
    cam[0x190 / 4] = 16.0f / 9.0f;
    Cpu c;
    float fovy = 0.8726646f, half = 0.5f;
    float v0, v16, v4;

    /* Branch 1 */
    memset(&c, 0xa5, sizeof c);
    c.x[19] = (uintptr_t)cam;
    c.v[0] = 0; memcpy(&c.v[0], &fovy, 4);
    c.v[1] = 0; memcpy(&c.v[1], &half, 4);
    site_b1_hfov(&c);
    memcpy(&v0, &c.v[0], 4);
    int ok = seen_hfov == fovy * 0.5f && seen_hfov_asp == 16.0f / 9.0f &&
             v0 == fovy * 0.5f + 0.1f && (c.v[0] >> 32) == 0;
    site_b1_asp(&c);
    memcpy(&v16, &c.v[16], 4);
    ok = ok && seen_asp == 16.0f / 9.0f && v16 == 32.0f / 9.0f && (c.v[16] >> 32) == 0 &&
         cam[0x190 / 4] == 16.0f / 9.0f;

    /* Branch 2 */
    memset(&c, 0xa5, sizeof c);
    c.x[19] = (uintptr_t)cam;
    c.v[0] = 0; memcpy(&c.v[0], &fovy, 4);
    c.v[1] = 0; memcpy(&c.v[1], &half, 4);
    site_b2_hfov(&c);
    memcpy(&v0, &c.v[0], 4);
    ok = ok && v0 == fovy * 0.5f + 0.1f && (c.v[0] >> 32) == 0;
    site_b2_asp(&c);
    memcpy(&v4, &c.v[4], 4);
    ok = ok && seen_asp == 16.0f / 9.0f && v4 == 32.0f / 9.0f && (c.v[4] >> 32) == 0 &&
         cam[0x190 / 4] == 16.0f / 9.0f;

    /* Lua Camera:GetProjMatrix */
    memset(&c, 0, sizeof c);
    float lc0[4] = {{0.5f, 0, 0, 0}}, lc1[4] = {{0, 1.8f, 0, 0}}, lc2[4] = {{0, 0, -1.0f, -1.0f}};
    memcpy(&c.v[0], lc0, 16); memcpy(&c.v[1], lc1, 16); memcpy(&c.v[2], lc2, 16);
    site_lua_prj(&c);
    memcpy(lc0, &c.v[0], 16); memcpy(lc1, &c.v[1], 16);
    ok = ok && lc0[0] == 1.0f && lc1[1] == 1.8f && c.x[8] == 1u;

    return !ok;
}}
''')
    pexe = d / 'patch-test'
    subprocess.run(CC + ['-std=gnu11', '-O1', str(psrc), '-o', str(pexe)], check=True)
    r = subprocess.run([str(pexe)], capture_output=True, text=True)
    check(r.returncode == 0, 'emitted C: all 5 sites (4 proj + Lua GetProjMatrix) behave as expected')

    for at in WORDS:
        bad = dict(WORDS)
        bad[at] ^= 1
        if at >= SITE_LUA_PROJ - 0x4:
            fn, site = sv_patches._sv_lua_proj_matrix, SITE_LUA_PROJ
        elif at == SITE_B1_ASP:
            fn, site = sv_patches._sv_proj_aspect_s16, SITE_B1_ASP
        elif at == SITE_B2_ASP:
            fn, site = sv_patches._sv_proj_aspect_s4, SITE_B2_ASP
        else:
            fn = sv_patches._sv_proj_half_fovy
            site = SITE_B1_HFOV if at <= SITE_B1_HFOV else SITE_B2_HFOV
        try:
            fn(FakeGen(bad), site)
            check(False, f'a different word at {at:#x} is refused')
        except AssertionError:
            check(True, f'a different word at {at:#x} is refused')

    # 4. optionally, the real executable
    main = os.environ.get('SV_MAIN')
    if main:
        from nso import Nso
        n = Nso(main)
        check(n.build_id[:16] == '709bfd6611529864', f'SV_MAIN is Violet 3.0.1 ({n.build_id[:16]})')

        class G:
            nso, base = n, BASE

        for site, fn in table.items():
            if site in (SITE_B1_HFOV, SITE_B1_ASP, SITE_B2_HFOV, SITE_B2_ASP, SITE_LUA_PROJ):
                try:
                    fn(G, site)
                    check(True, f'{site:#x} words match the real executable')
                except AssertionError as e:
                    check(False, f'{site:#x} words in the real executable: {e}')

print('all widescreen projection checks passed' if not failed else f'{failed} widescreen projection check(s) FAILED')
sys.exit(1 if failed else 0)

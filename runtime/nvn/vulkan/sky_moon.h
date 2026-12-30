// Scarlet / Violet's Moon in ultrawide: its vertex shaders (gfx2/shader/NX64/env_titan/system/sky_moon) place the centre
// with the camera's projection, which the widescreen code corrects, but make the quad's half width 9/16 of its half
// height, a constant: the Moon came out as many times wider as the window is than 16:9 (twice at 32:9). So the quad's
// width is scaled here by what the projection says: its x scale over its y scale, over 9/16 (1 at 16:9, 1/2 at 32:9;
// from the uniforms, so it follows the window). Only gl_Position: the fragment shader draws the disc from v0 - v1 (the
// vertex and the centre, with a 9/16 of its own) and v2 (the texture), which stay those of a round Moon.
// Included by exec.c, and by tools/test_sky_moon.py. LARECOMP_SKY_MOON=0: off.
#define SKY_MOON_VS_HASH 0x7c4b724cb611ce0cull      // (FNV-1a of 0x200 bytes from the program header: as F9's draw lists)
#define SKY_MOON_TEX_VS_HASH 0xd2b0dfc334afdc1bull  // with SkyMoonTextureEnable: the one the game was seen to use

static bool sky_moon_is_vs(const uint8_t *code, size_t size) {  // code: with the 0x30-byte NVN header
    if (!code || size < 0x230) return false;
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 0x200; i++) h = (h ^ code[0x30 + i]) * 0x100000001B3ull;
    return h == SKY_MOON_VS_HASH || h == SKY_MOON_TEX_VS_HASH;
}

// The GLSL with the quad's width scaled at the end of main (malloc'd), or NULL: not of the expected form (or done already:
// a LARECOMP_DUMP_GLSL copy given back by LARECOMP_GLSL_OVERRIDE)
static char *sky_moon_aspect(const char *s) {
    static const char add[] =
        "  {  // (sky_moon.h)\n"
        "    float mx = length(uintBitsToFloat(uvec3(cb5[8][0], cb5[9][0], cb5[10][0])));\n"
        "    float my = length(uintBitsToFloat(uvec3(cb5[8][1], cb5[9][1], cb5[10][1])));\n"
        "    if (mx > 0.0f && my > 0.0f) gl_Position.x = v1.x + (gl_Position.x - v1.x) * (mx / (my * 0.5625f));\n"
        "  }\n";
    static const char *const want[] = {"uniform CB5 { uvec4 cb5[", "cb5[10][1]", "0x3f100000u", "v1[0] = ", "gl_Position[0] = "};
    const char *m = strstr(s, "void main() {\n"), *e = strrchr(s, '}');
    if (!m || !e || e < m || strstr(s, "(sky_moon.h)")) return NULL;
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) if (!strstr(s, want[i])) return NULL;
    size_t n = strlen(s) + sizeof add;
    char *o = (char *)malloc(n);
    if (o) snprintf(o, n, "%.*s%s%s", (int)(e - s), s, add, e);
    return o;
}

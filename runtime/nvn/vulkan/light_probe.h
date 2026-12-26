// The light probe (issue #191): what the GPU reads and computes for Scarlet / Violet's local lights. bright_finder.h found
// their draw to be where an RX 9070 XT's flares begin (values at the format's top, in the colours of real lights), but not
// whether the light's data or the sum is wrong there. In this diagnostic the draw's fragment shader carries a few lines
// that note, on F9's third frame only, each step of the sum for the brightest pixels, beside the same sum made twice more
// from the same inputs: exactly as written (`precise`), and from the lights' values without the trip through 1/w. The CPU
// logs the lights' own data next to them. The picture isn't changed. Included by exec.c only; needs buffer device
// addresses (on on AMD: g_vk.gmem_addr); LARECOMP_LIGHT_PROBE=0: the shader as
// translated; =<n>: lights over n noted anywhere (default 1000), to check the probe where nothing is wrong.
#define LP_FS 0x495e27f1801a04c3ull  // (the fragment shader's hash: 0x200 bytes from its code)
enum { LP_RECS = 1024, LP_WORDS = 64, LP_HDR = 64 };
static uint32_t *lp_ptr;  // header: [0] on, [1] count, [2] pixels, [3] the strength noted anywhere, [4..19] their x, y, [20] count of the
                          // other strong ones; then the records: half for the pixels, half for those (a flare would fill them all)
static uint64_t lp_va;
static uint64_t lp_hash(uint64_t code) {
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 0x200; i++) h = (h ^ ((const uint8_t *)(uintptr_t)(code + 0x30))[i]) * 0x100000001B3ull;
    return h;
}
static bool lp_buffer(void) {  // (translate_lock held)
    static int tried;
    if (tried) return lp_va != 0;
    tried = 1;
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(g_vk.phys, &mp);
    VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (LP_HDR + LP_RECS * LP_WORDS) * 4,
                             .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
    VkBuffer buf;
    if (vkCreateBuffer(g_vk.dev, &bi, NULL, &buf) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g_vk.dev, buf, &req);
    const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    int type = -1;
    for (uint32_t i = 0; i < mp.memoryTypeCount && type < 0; i++)
        if ((req.memoryTypeBits >> i & 1) && (mp.memoryTypes[i].propertyFlags & want) == want) type = (int)i;
    VkMemoryAllocateFlagsInfo fl = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &fl, .allocationSize = req.size, .memoryTypeIndex = (uint32_t)type};
    VkDeviceMemory mem;
    void *p;
    if (type < 0 || vkAllocateMemory(g_vk.dev, &ai, NULL, &mem) != VK_SUCCESS) return false;
    if (vkBindBufferMemory(g_vk.dev, buf, mem, 0) != VK_SUCCESS || vkMapMemory(g_vk.dev, mem, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS) return false;
    memset(p, 0, (size_t)bi.size);
    VkBufferDeviceAddressInfo di = {.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buf};
    lp_ptr = p;
    lp_va = vkGetBufferDeviceAddress(g_vk.dev, &di);
    return lp_va != 0;
}

static const char lp_decl[] =
    "#extension GL_EXT_buffer_reference : require\n#extension GL_EXT_buffer_reference_uvec2 : require\n";
static const char lp_funcs[] =
    // (a shader that writes memory is tested against the depth after it runs, unless it says so: hidden pixels would be noted)
    "layout(early_fragment_tests) in;\n"
    "layout(buffer_reference, std430, buffer_reference_align = 16) buffer LpBuf { uint on, count, npx; float over; ivec2 px[8]; uint nover; uint pad2[43]; uint w[]; };\n"
    "float lp_z = 0.0f, lp_R = 0.0f, lp_d2 = 0.0f, lp_att = 0.0f; vec3 lp_n = vec3(0.0f), lp_N = vec3(0.0f);\n"
    // the light's sum, from its values: P the pixel's place in the world, L.w the reach, C the colour and size, S the spot
    "void lp_sum(vec4 clip, vec4 L, vec4 C, vec4 S, out vec3 P, out float d2, out float att, out vec3 rgb) {\n"
    "  precise float iw = 1.0f / clip.w; precise vec2 xy = clip.xy * iw;\n"
    "  precise vec4 H = xy.x * uintBitsToFloat(cb5[12]) + xy.y * uintBitsToFloat(cb5[13]) + lp_z * uintBitsToFloat(cb5[14]) + uintBitsToFloat(cb5[15]);\n"
    "  precise vec3 p = H.xyz / H.w; precise vec3 d = L.xyz - p; precise float dd = d.x * d.x + d.y * d.y + d.z * d.z;\n"
    "  precise float s2 = C.w * C.w; precise float f = s2 > 0.0f ? s2 / max(s2, dd) : 1.0f / max(dd, uintBitsToFloat(cb1[0][1]));\n"
    "  if (S.x > 0.5f) { precise vec3 a = normalize(uintBitsToFloat(cb4[0].xyz)); precise float t = clamp(-a.y - lp_N.x * a.x - lp_N.z * a.z, 0.0f, 1.0f);\n"
    "    f *= clamp(uintBitsToFloat(cb1[0][2]) - t * S.y, 0.0f, 1.0f); }\n"
    "  precise float at = (S.z + f) * (1.0f - min(sqrt(dd) / L.w, 1.0f));\n"
    "  precise float nl = dot(lp_N, d) / sqrt(dd);\n"
    "  P = p; d2 = dd; att = at; rgb = max(vec3(0.0f), nl * at * C.xyz);\n}\n";
static const char lp_tail[] =
    "  LpBuf lp = LpBuf(uvec2(%uu, %uu));\n"
    "  if (lp.on != 0u) {\n"
    "    uint tag = 0u; ivec2 at = ivec2(gl_FragCoord.xy);\n"
    "    for (uint i = 0u; i < min(lp.npx, 8u); i++) if (lp.px[i] == at) tag = 1u + i;\n"
    "    if (tag == 0u && max(c0.r, max(c0.g, c0.b)) > lp.over) tag = 100u;\n"
    "    if (tag != 0u) {\n"
    "      uint k = tag == 100u ? atomicAdd(lp.nover, 1u) : atomicAdd(lp.count, 1u);\n"
    "      if (k < 512u) {\n"
    "        k = (tag == 100u ? k + 512u : k) * 64u; vec3 P, rgb; float d2, att; precise float iw = 1.0f / gl_FragCoord.w;\n"
    "        lp.w[k] = tag; lp.w[k + 1u] = gl_FrontFacing ? 1u : 0u;\n"
    "        for (uint i = 0u; i < 4u; i++) {\n"
    "          lp.w[k + 4u + i] = as_u(gl_FragCoord[i]); lp.w[k + 8u + i] = as_u(v0[i]); lp.w[k + 12u + i] = as_u(v1[i]);\n"
    "          lp.w[k + 16u + i] = as_u(v2[i]); lp.w[k + 20u + i] = as_u(v3[i]); }\n"
    "        lp.w[k + 24u] = as_u(lp_z); lp.w[k + 25u] = as_u(lp_d2); lp.w[k + 26u] = as_u(lp_R); lp.w[k + 27u] = as_u(lp_att);\n"
    "        for (uint i = 0u; i < 3u; i++) { lp.w[k + 28u + i] = as_u(lp_n[i]); lp.w[k + 32u + i] = as_u(lp_N[i]); lp.w[k + 36u + i] = as_u(c0[i]); }\n"
    "        lp_sum(v0 * gl_FragCoord.w * iw, v1 * gl_FragCoord.w * iw, v2 * gl_FragCoord.w * iw, v3 * gl_FragCoord.w * iw, P, d2, att, rgb);\n"
    "        for (uint i = 0u; i < 3u; i++) { lp.w[k + 40u + i] = as_u(P[i]); lp.w[k + 44u + i] = as_u(rgb[i]); }\n"
    "        lp.w[k + 43u] = as_u(d2); lp.w[k + 47u] = as_u(att);\n"
    "        lp_sum(v0, v1, v2, v3, P, d2, att, rgb);\n"
    "        for (uint i = 0u; i < 3u; i++) { lp.w[k + 48u + i] = as_u(P[i]); lp.w[k + 52u + i] = as_u(rgb[i]); }\n"
    "        lp.w[k + 51u] = as_u(d2); lp.w[k + 55u] = as_u(att);\n"
    "      }\n    }\n  }\n";

// translate_program_now (translate_lock held): the light shader's text with the notes in it
static void lp_instrument(ShaderInfo *si, uint64_t code) {
    static int on = -1;
    if (on < 0) { const char *e = ENV("LARECOMP_LIGHT_PROBE"); on = (!e || atof(e) != 0) && g_vk.gmem_addr; }
    if (!on || !si || !si->msl || !code || lp_hash(code) != LP_FS) return;
    static const struct { const char *at, *add; } note[] = {  // (each step's result, where the translation has just made it)
        {"r1 = as_u(t[0]);", " lp_z = as_f(r1);"},
        {"r5 = as_u(sqrt(as_f(r8)));", " lp_d2 = as_f(r8); lp_R = as_f(r4);"},
        {"r11 = as_u(t[2]);", " lp_n = t.xyz;"},
        {"r11 = as_u((as_f(r11) * as_f(r12)));", " lp_N = vec3(as_f(r9), as_f(r10), as_f(r11));"},
        {"r5 = as_u(fma(as_f(r7), (-as_f(r5)), as_f(r7)));", " lp_att = as_f(r5);"},
    };
    enum { NN = sizeof note / sizeof *note };
    const char *s = si->msl, *cut[NN + 3], *add[NN + 3];
    const char *nl = strchr(s, '\n'), *mn = strstr(s, "void main() {"), *end = strrchr(s, '}');
    bool ok = nl && mn && end && end > mn && lp_buffer();
    int n = 0;
    char tail[sizeof lp_tail + 32];
    snprintf(tail, sizeof tail, lp_tail, (unsigned)lp_va, (unsigned)(lp_va >> 32));
    if (ok) cut[n] = nl + 1, add[n++] = lp_decl, cut[n] = mn, add[n++] = lp_funcs;
    for (int i = 0; i < NN && ok; i++) {
        const char *p = strstr(s, note[i].at);
        ok = p && p >= cut[n - 1] && !strstr(p + 1, note[i].at);
        if (ok) cut[n] = p + strlen(note[i].at), add[n++] = note[i].add;
    }
    if (!ok) { LOG("[bright] light probe: the shader isn't as expected, left as it is\n"); return; }
    cut[n] = end, add[n++] = tail;
    size_t len = strlen(s) + 1;
    for (int i = 0; i < n; i++) len += strlen(add[i]);
    char *o = malloc(len), *w = o;
    if (!o) return;
    const char *from = s;
    for (int i = 0; i < n; i++) {
        memcpy(w, from, (size_t)(cut[i] - from)), w += cut[i] - from, from = cut[i];
        memcpy(w, add[i], strlen(add[i])), w += strlen(add[i]);
    }
    strcpy(w, from);
    si->msl = o;  // (the translation's text stays: as glsl_override)
    LOG("[bright] light probe: in the light shader\n");
}

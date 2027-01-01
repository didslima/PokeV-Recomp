#include "nvn/vulkan/grass.h"
#include "nvn/vulkan/fur.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void save(const char *file, const char *src) {
    FILE *f = fopen(file, "wb");
    assert(f && fputs(src, f) >= 0);
    fclose(f);
}

int main(void) {
    const char *v =
        "#version 460\n"
        "layout(set=0, binding=5) uniform Test { uvec4 cb5[8]; };\n"
        "layout(location=0) out vec4 v0; layout(location=1) out vec4 v1;\n"
        "void main(){v0=vec4(cb5[1][3]); v1=vec4(0); gl_Position=vec4(1);}\n";
    const char *f =
        "#version 460\n"
        "layout(location=0) in vec4 v0; layout(location=1) in vec4 v1;\n"
        "layout(set=1, binding=36) uniform sampler2DArray t4;\n"
        "layout(location=1) out vec4 c1;\n"
        "void main(){c1=texture(t4,vec3(v0.xy,0.0));}\n";
    const char *wind =
        "#version 460\n"
        "#define as_u floatBitsToUint\n#define as_f uintBitsToFloat\n"
        "#define cbr(a,b) a[(b)/16u][((b)/4u)%4u]\n"
        "layout(location=0) in vec4 a0;\n"
        "layout(set=0,binding=9) uniform Blades {uvec4 cb9[4096];};\n"
        "layout(set=0,binding=0) uniform Base {uvec4 cb0[128];};\n"
        "layout(set=0,binding=8) uniform Field {uvec4 cb8[40];};\n"
        "layout(set=0,binding=35) uniform sampler2D t3;\n"
        "void main(){uint r0,r1,r2;\n"
        " r2 = uint(gl_InstanceIndex);\n"
        " r2 = (r2 + cb0[100][1]) << 4u;\n"
        " r0 = cbr(cb9, (r2) + 0u);\n"
        " r1 = cbr(cb9, (r2) + 4u);\n"
        " r2 = as_u(a0[0]) ^ as_u(a0[1]) ^ as_u(a0[2]);\n"
        " gl_Position=vec4(as_f(r0)-as_f(cb8[34][0]),as_f(r1)-as_f(cb8[34][2]),0,1);}\n";
    assert(!grass_cluster_vertex(NULL, true) && !grass_cluster_vertex(v, true));
    char *clumps = grass_cluster_vertex(wind, true);
    assert(clumps && strstr(clumps, "gl_InstanceIndex)&65535u") && strstr(clumps, "gl_InstanceIndex)&65536u"));
    assert(strstr(clumps,"gl_InstanceIndex)&131072u") && strstr(clumps,"clusterBlade.xz+="));
    assert(strstr(clumps,"float radius") < strstr(clumps,"cb8[34][0]"));
    assert(strstr(clumps,"clusterBlade.y*=") && strstr(clumps,"clusterBlade.xz*="));
    assert(strstr(clumps,"#define a0 clusterBlade") < strstr(clumps,"as_u(a0[0])"));
    assert(strstr(clumps,"#undef a0"));
    assert(!grass_cluster_vertex(clumps, true));
    assert(strstr(clumps,"if (true)"));
    char *simple = grass_cluster_vertex(wind, false);
    assert(simple && strstr(simple,"if (false)"));
    assert(strstr(simple,"root=vec2(as_f(r0),as_f(r1))"));
    assert(strstr(simple,"float growth=") && strstr(simple,"growth+") && strstr(simple,"radius=.25-radius"));
    assert(strstr(simple,"if (shortLayer) key^="));
    save("simple.vert", simple);
    free(simple);
    save("clumps.vert", clumps);
    free(clumps);
    char *a, *b;
    assert(grass_arrays(0xe3b9a7d8c0d56651ull, 0x846e2c9fe7f6e315ull));
    assert(!grass_arrays(0xe3b9a7d8c0d56651ull, 0));
    assert(!grass_arrays(0, 0x846e2c9fe7f6e315ull));
    assert(!grass_arrays(0xb95d31d14bc77cedull, 0xc0fcccc9c9758f9cull));
    uint64_t terrain = 0x36be4e67b917a52eull;
    assert(!grass_sources(0, 3, v, f, &a, &b));
    assert(!grass_sources(terrain, 7, v, f, &a, &b));
    assert(!grass_sources(terrain, 3, NULL, f, &a, &b));
    assert(!grass_sources(terrain, 3, v, "void main(){}", &a, &b));
    assert(!a && !b);
    assert(grass_sources(terrain, 3, v, f, &a, &b));
    assert(strstr(a, "shellOriginal()") && strstr(b, "shellOriginal()"));
    assert(strstr(a, "lawnParams.z") && strstr(b, "smoothstep(2.5,4.0,"));
    assert(strstr(b, "if(t>0.0)") && !strstr(b, "else c1.rgb"));
    char *x, *y;
    assert(!grass_sources(terrain, 3, a, b, &x, &y));
    save("shell.vert", a);
    save("shell.frag", b);
    save("shell.geom", grass_geometry());
    free(a);
    free(b);
    assert(fur_length(0) == 0);
    assert(fur_length(0xd7d245ce0c26b2deull) == 0);
    assert(fur_length(0xb95d31d14bc77cedull) > fur_length(0xc0fcccc9c9758f9cull));
    assert(fur_length(0xc0fcccc9c9758f9cull) > 0);
    const char *body =
        "#version 460\n"
        "layout(set=0, binding=5) uniform Test { uvec4 cb5[8]; };\n"
        "layout(location=0) out vec4 v0; layout(location=2) out vec4 v2;\n"
        "layout(location=3) out vec4 v3;\n"
        "void main(){v0=vec4(cb5[6][2]); v2=vec4(0,1,0,0); v3=vec4(0); gl_Position=vec4(1);}\n";
    const char *skin =
        "#version 460\n"
        "layout(location=0) in vec4 v0; layout(location=2) in vec4 v2;\n"
        "layout(location=3) in vec4 v3;\n"
        "layout(set=1, binding=36) uniform sampler2D t4;\n"
        "layout(location=1) out vec4 c1;\n"
        "void main(){c1=texture(t4,v0.xy);}\n";
    assert(!fur_sources(3, body, skin, &a, &b));
    assert(!fur_sources(13, v, skin, &a, &b));
    assert(!fur_sources(13, body, f, &a, &b));
    assert(!a && !b);
    assert(fur_sources(13, body, skin, &a, &b));
    assert(!fur_sources(13, a, b, &x, &y));
    assert(strstr(b, "density<.1") && strstr(b, "distanceFade"));
    assert(starter_material(0) == 0);
    assert(starter_material(0xe736118c39902ba2ull) == 6);
    assert(fur_length(0xe736118c39902ba2ull) == 0);
    assert(fur_length(0x1c4f055c3eee4d8dull) > fur_length(0xb95d31d14bc77cedull));
    save("fur.vert", a);
    save("fur.frag", b);
    save("fur.geom", fur_geometry());
    free(a);
    free(b);
    const char *eye =
        "#version 460\n"
        "layout(set=1,binding=18) uniform S { vec4 rscale[65]; };\n"
        "layout(set=1,binding=32) uniform sampler2D t0;\n"
        "layout(location=2) in vec4 v2;\n"
        "layout(location=1) out vec4 c1;\n"
        "void main(){c1=texture(t0,v2.xy);}\n";
    assert(!starter_eye_source(skin));
    assert(!starter_eye(0, 0xf29f6d2685ac05b6ull));
    assert(!starter_eye(0xff1075a4551d5f25ull, 0));
    assert(starter_eye(0xff1075a4551d5f25ull, 0xf29f6d2685ac05b6ull));
    char *wrapped = starter_eye_source(eye);
    assert(wrapped && !starter_eye_source(wrapped));
    save("eye.frag", wrapped);
    free(wrapped);
    return 0;
}

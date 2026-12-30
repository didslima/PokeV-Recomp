#include "nvn/vulkan/ray_capture.h"
#include "nvn/vulkan/ray_view.h"
#include "nvn/vulkan/world_rain.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void test_reprojection(void) {
    // Reversed depth projection at a distant world origin. The fourth row
    // requires pivoting and a column-major translation must land in X.
    float p[16] = {1,0,0,0, 0,1,0,0, 24000,520,-8070,10, 0,0,-1,0};
    float curr[16], out[16];
    for (int i=0;i<16;++i) curr[i]=p[i];
    assert(ray_clip_transform(out,p,p));
    for (int i=0;i<16;++i) assert(fabsf(out[i]-(i%5==0))<1e-6f);
    curr[8]+=2.5f;
    curr[9]-=.625f;
    assert(ray_clip_transform(out,p,curr));
    assert(fabsf(out[8]-2.5f)<1e-6f && fabsf(out[9]+.625f)<1e-6f);
    for (int c=0;c<4;c++) for (int r=0;r<4;r++) {
        double reconstructed=0;
        for (int k=0;k<4;k++) reconstructed+=p[k*4+r]*out[c*4+k];
        assert(fabs(reconstructed-curr[c*4+r])<1e-5);
    }
    float camera[19],view[16],projection[16];
    memcpy(camera,p,sizeof p);
    camera[16]=2400; camera[17]=52; camera[18]=-807;
    assert(ray_camera_matrices(view,projection,camera));
    assert(view[0]==1 && view[5]==1 && view[10]==-1);
    assert(view[12]==-2400 && view[13]==-52 && view[14]==-807);
    assert(fabsf(projection[14]-.1f)<1e-5f && projection[11]==1);
    for (int r=0;r<4;r++) for (int c=0;c<4;c++) {
        double product=0;
        for (int k=0;k<4;k++) for (int j=0;j<4;j++)
            product+=(double)projection[4*k+r]*view[4*j+k]*camera[4*c+j];
        assert(fabs(product-(r==c))<1e-5);
    }
    // A finite far plane shifts the last column along with the eye.
    camera[15]=1.f/1024.f;
    for (int r=0;r<3;r++) camera[12+r]+=camera[16+r]*camera[15];
    ray_relative_inverse(out,camera);
    for (int i=0;i<16;i++)
        assert(out[i]==(i==15 ? camera[15] : i>=8 && i<=10 ? 0.f : p[i]));
    // At 2 m, an absolute-world difference loses submillimetre detail.
    float spacing=2.f/1920.f;
    float x0=out[12],x1=x0+spacing*out[0];
    assert(fabsf((x1-x0)-spacing)<1e-8f);
    assert(fabsf(((camera[16]+x1)-(camera[16]+x0))-spacing)>1e-5f);
    camera[0]=0;
    assert(!ray_camera_matrices(view,projection,camera));
    curr[9]=NAN;
    assert(!ray_clip_transform(out,p,curr));
    p[0]=0;
    assert(!ray_clip_transform(out,p,p));
}

static void test_refresh(void) {
    RayView view = {0}, previous = {0};
    float pc[32] = {0};
    assert(!ray_view_update(&view, 1, pc));
    pc[0] = 2;
    pc[16] = NAN;
    assert(!ray_view_update(&view, 1, pc));
    pc[16] = 10;
    assert(ray_view_update(&view, 50, pc));
    assert(ray_needs_refresh(&previous, &view));
    previous = view;
    assert(!ray_needs_refresh(&previous, &view));
    pc[16] += 4;
    assert(ray_view_update(&view, 73, pc));
    assert(!ray_needs_refresh(&previous, &view));
    assert(ray_view_update(&view, 74, pc));
    assert(ray_needs_refresh(&previous, &view));
    pc[16] = 10;
    pc[0] = 5;
    assert(ray_view_update(&view, 80, pc));
    assert(!ray_needs_refresh(&previous, &view));
    pc[2] = 5;
    assert(ray_view_update(&view, 81, pc));
    assert(ray_needs_refresh(&previous, &view));
    pc[2] = 0;
    assert(ray_view_update(&view, 290, pc));
    assert(ray_needs_refresh(&previous, &view));
}

static void test_rain_surface(void) {
    assert(rain_program(0x1a47ce70fdf2106eull,0xd4516f7767db9a0cull));
    assert(rain_program(0x9c49fe804e027a5aull,0xd4516f7767db9a0cull));
    assert(rain_program(0x0c21cfca022aa939ull,0xded95dd2a6299fa2ull));
    assert(!rain_program(0x0c21cfca022aa939ull,0xd4516f7767db9a0cull));
    assert(!rain_program(0x1a47ce70fdf2106eull,0xded95dd2a6299fa2ull));
    assert(rain_coverage(.55f,0.f,1.f)==.55f);
    assert(rain_coverage(.75f,.5f,1.f)==.75f);
    assert(rain_coverage(.25f,.75f,.5f)==.5f);
    assert(rain_coverage(0.f,1.f,1.f)==1.f);
    RainSurface s={0};
    assert(rain_surface_step(&s,1,0,false)==0);
    for (int i=0;i<5;i++) assert(rain_surface_step(&s,2,1,false)==0);
    assert(rain_surface_step(&s,3,2,false)==0);
    assert(rain_surface_step(&s,4,3,false)>0);
    for (int i=5;i<=54;i++) rain_surface_step(&s,i,i-1,false);
    assert(s.amount==1.f);
    for (int i=55;i<=60;i++) assert(rain_surface_step(&s,i,53,false)==1.f);
    assert(rain_surface_step(&s,61,53,false)<1.f);
    for (int i=62;i<=250;i++) rain_surface_step(&s,i,53,false);
    assert(s.amount==0);
    for (int i=251;i<=260;i++) rain_surface_step(&s,i,i-1,false);
    assert(s.amount>0 && rain_surface_step(&s,261,260,true)==0);
    for (int i=262;i<=270;i++) rain_surface_step(&s,i,i-1,false);
    assert(s.amount>0 && rain_surface_step(&s,400,399,false)==0);
    assert(rain_surface_step(&s,1,0,false)==0);
    for (int i=3;i<40;i+=2) assert(rain_surface_step(&s,i,i-1,false)==0);
}

int main(void) {
    test_rain_surface();
    test_reprojection();
    test_refresh();
    const char *vert =
        "#version 460\n"
        "layout(set=0,binding=5) uniform Camera { uvec4 cb5[16]; };\n"
        "layout(location = 0) out vec4 v0;\n"
        "layout(location = 1) out vec4 v1;\n"
        "layout(location = 2) out vec4 v2;\n"
        "layout(location = 3) out vec4 v3;\n"
        "void main(){v0=v1=v2=v3=uintBitsToFloat(cb5[0]); gl_Position=vec4(0,0,0,1);}\n";
    const char *ground =
        "#version 460\n"
        "layout(set=0,binding=5) uniform Camera { uvec4 cb5[32]; };\n"
        "layout(location = 0) out vec4 v0;\n"
        "layout(location = 1) out vec4 v1;\n"
        "void main(){v0=v1=vec4(0); gl_Position=vec4(0,0,0,1);}\n";
    assert(ray_capture_slots(0x36be4e67b917a52eull,3)==2);
    assert(ray_capture_slots(0x950f4f0e19af878eull,3)==2);
    assert(ray_capture_slots(0x950f4f0e19af878eull,15)==0);
    assert(!ray_capture_vertex(vert,2));
    assert(!ray_capture_vertex(ground,4));
    assert(!ray_capture_geometry(2,3));
    assert(ray_capture_slots(0,15)==0);
    assert(ray_capture_slots(0x5621b8bfd60c963eull,15)==4);
    assert(ray_capture_slots(0x5621b8bfd60c963eull,63)==0);
    assert(ray_capture_slots(0x8417f840e720289cull,63)==6);
    assert(ray_capture_slots(0xc379d7e56be71f36ull,15)==4);
    assert(ray_capture_slots(0xc379d7e56be71f36ull,63)==0);
    assert(ray_mixed_pass(0x985783b0d6337f30ull));
    assert(!ray_mixed_pass(0x5621b8bfd60c963eull));
    assert(ray_solid_material(0x1d03a43bd8bd857aull));
    assert(!ray_solid_material(0));
    assert(!ray_solid_material(0xcf607a223af291ddull));
    assert(!ray_capture_vertex(vert,6));
    assert(!ray_capture_vertex(NULL,4));
    assert(!ray_capture_geometry(7,0));
    assert(ray_capture_slots(0x7445a74eeafa92f0ull,31)==5);
    assert(ray_capture_slots(0x7445a74eeafa92f0ull,15)==0);
    assert(ray_capture_slots(0xf6336c19a7f82989ull,15)==4);
    assert(!ray_capture_geometry(6,-1));
    assert(!ray_capture_geometry(2,-1));
    assert(stone_slot(0xc379d7e56be71f36ull)==3);
    assert(stone_slot(0x9be7c13124892d4full)==5);
    assert(stone_slot(0)==0);
    assert(stone_height(3,0xaccd52c92c1bfb3cull)>0);
    assert(stone_height(5,0xe8527beec660be1eull)>0);
    assert(stone_height(5,0xaccd52c92c1bfb3cull)==0);
    assert(!ray_capture_geometry(6,5));
    assert(stone_height(3,0x8592a4810605abf8ull)==0.070f);
    assert(!ray_capture_geometry(4,4));
    assert(!world_vertex(NULL,false));
    assert(world_coverage("void main(){}",6)==(6|WORLD_SOLID));
    assert(world_coverage("if (a<.5)discard;",1)==1);
    assert(world_coverage("binding = 7) uniform CB7 ... < as_f(cb7[1][2])) ... discard;",4)==(4|WORLD_THRESHOLD));
    assert(!world_geometry(15,1,WORLD_THRESHOLD,true));
    assert(!world_geometry(15,1,WORLD_THRESHOLD|WORLD_SOLID|1,true));
    assert(!world_geometry(8192,0,0,false));
    assert(!world_geometry(2,1,4,false));
    assert(!world_geometry(15,1,-1,false));
    assert(!world_geometry(15,2,WORLD_PATH,false));
    assert(!world_geometry(63,1,WORLD_PATH,false));
    assert(!world_geometry(63,2,WORLD_RIDGE,false));
    assert(!world_geometry(0x3d,1,WORLD_RIDGE,false));
    assert(!world_ridge_fragment(NULL));
    assert(!world_ridge_fragment("out vec4 c2;"));
    static const char light[] =
        "#version 460\n"
        "layout(set=1,binding=18) uniform Scale {vec4 rscale[65];};\n"
        "layout(set=1,binding=5) uniform Camera {uvec4 cb5[32];};\n"
        "layout(set=1,binding=32) uniform sampler2D t0;\n"
        "layout(location=0) in vec4 v0;layout(location=1) in vec4 v1;\n"
        "layout(location=0) out vec4 c0;\n"
        "void main(){c0=uintBitsToFloat(cb5[15]);}\n";
    assert(!world_point(NULL) && !world_point(ground));
    static const char variant[] =
        "#version 460\n"
        "layout(set=1,binding=18) uniform Scale {vec4 rscale[65];};\n"
        "layout(set=1,binding=34) uniform sampler2D t2;\n"
        "layout(set=1,binding=40) uniform sampler2D t8;\n"
        "layout(set=1,binding=41) uniform sampler2DArray t9;\n"
        "layout(location=0) out vec4 c0;\n"
        "void main(){bool p6=false;uint tgt=0u;uint r34 = 0x3f800000u;\n"
        "if (!p6) {\n    tgt = 6768u;\n}\n"
        "if (tgt == 6768u) c0=vec4(uintBitsToFloat(r34));}\n";
    assert(!world_inline_sun(NULL) && !world_inline_sun(light));
    static const char diffuse[] =
        "#version 460\n"
        "layout(set=1,binding=18) uniform Scale {vec4 rscale[65];};\n"
        "layout(set=1,binding=33) uniform sampler2D t1;\n"
        "layout(set=1,binding=34) uniform sampler2D t2;\n"
        "layout(set=1,binding=41) uniform samplerCube t9;\n"
        "layout(set=1,binding=42) uniform samplerCube t10;\n"
        "layout(location=0) out vec4 c0;\n"
        "void main(){{ vec4 t = texelFetch(t1,ivec2(0),0); }\n"
        "vec4 t = textureLod(t9, vec3(0,1,0), 0.0f);\n"
        "c0=t+textureLod(t10, vec3(1,0,0), 1.0f);}\n";
    assert(!world_diffuse_probe(NULL,false) && !world_diffuse_probe(variant,true));
    assert(!world_diffuse_probe(diffuse,true));
    assert(!world_diffuse_probe("uniform samplerCube t9; vec4 rscale[65];"
        "vec4 t = textureLod(t9, n, 0.0f); vec4 t = textureLod(t9, n, 0.0f);",false));
    char *probe=world_diffuse_probe(diffuse,false);
    assert(probe && strstr(probe,"t.rgb *= 1.0-rscale[17].y;"));
    assert(strstr(probe,"rscale[17].z>0.") && strstr(probe,"texelFetch(t2,"));
    assert(strstr(probe,"c0=t+textureLod(t10, vec3(1,0,0), 1.0f);"));
    const char *window=
        "#version 460\n"
        "layout(set=1,binding=18) uniform Glass {vec4 rscale[65];};\n"
        "layout(set=1,binding=37) uniform sampler2D t5;\n"
        "layout(set=1,binding=38) uniform sampler2D t6;\n"
        "layout(set=1,binding=42) uniform samplerCube t10;\n"
        "layout(location=0) out vec4 c0;\n"
        "float as_f(uint x){return uintBitsToFloat(x);}\n"
        "void main() { uint r3=0u; c0=vec4(.5); c0[3] = as_f(r3); }\n";
    assert(!world_glass(NULL) && !world_glass(diffuse));
    char *glass=world_glass(window);
    assert(glass && strstr(glass,"c0[3] = as_f(r3);") && strstr(glass,"c0=glassMirror(c0.a)"));
    assert(!world_glass(glass));
    const char *rain =
        "#version 460\nlayout(set=1,binding=35) uniform sampler2D t3;\n"
        "layout(location=0) out vec4 c0;\n"
        "float as_f(uint x){return uintBitsToFloat(x);}\n"
        "void main() { uint r3=floatBitsToUint(.5); c0=vec4(1.); c0[3] = as_f(r3); }\n";
    char *drops = world_rain(rain);
    assert(drops && strstr(drops, "c0.a = dropCoverage") && !world_rain(drops));
    assert(!world_rain(NULL) && !world_rain(window));
    const char *path_input =
        "#version 460\nlayout(location=0) in vec4 v0; layout(location=0) out vec4 c0;\n"
        "layout(binding=0) uniform sampler2D t4;\n"
        "layout(binding=1) uniform M {uvec4 cb7[10]; uvec4 cb8[2];};\n"
        "#define as_u floatBitsToUint\n#define as_f uintBitsToFloat\n"
        "void main() { uint r2,r6,r23=0u;\n"
        "vec4 t = texture(t4,vec2(v0[1],as_f(cb8[1][3])));\n"
        "r2 = as_u(t[0]);\n"
        "r6 = as_u((as_f(r23) * as_f(cb7[9][3])));\n"
        "c0=vec4(as_f(r2),as_f(r6),t.gb); }\n";
    char *blend=world_path_blend(path_input);
    assert(blend && strstr(blend,"flat in float pathActive") && strstr(blend,"max(as_f(r6)"));
    assert(!world_path_blend(NULL) && !world_path_blend(rain) && !world_path_blend(blend));
    // A solid variant can share its coverage mask with a depth-only pass.
    // Read the native threshold only if CB7 exists on that draw.
    for (int i=0;i<2;++i) {
        int mask=i ? 31 : 15, slot=i ? 5 : 6;
        char *native=world_geometry(mask,1,WORLD_SOLID|slot,true);
        char *fallback=world_geometry(mask,1,WORLD_SOLID|slot,false);
        assert(native && fallback);
        assert(strstr(native,"uintBitsToFloat(cb7[1].z)") && !strstr(fallback,"uintBitsToFloat(cb7[1].z)"));
        // The separate mask must survive packing the leaf opacity. 507
        // selects cutout only. A solid part of a card must remain opaque.
        for (int j=0;j<2;j++) {
            const char *shader=j ? native : fallback;
            const char *mask=strstr(shader,"if(enabled[0]>=384u&&enabled[0]<=507u)");
            const char *sample=mask ? strstr(mask,"if(c.a>=threshold)") : NULL;
            const char *sheet=sample ? strstr(sample,"category==1&&any(notEqual(opacity,uvec2(~0u)))") : NULL;
            assert(sheet && strstr(sheet,"if(sheet&&enabled[0]>=384u&&enabled[0]<=506u)"));
        }
        free(native);
        free(fallback);
    }
    char *plume=world_geometry(0x2f,1,4|WORLD_THRESHOLD,true);
    assert(plume && strstr(plume,"binding=32) uniform sampler2D leaf") &&
           strstr(plume,"vec4 tr=uintBitsToFloat(cb8[1])") &&
           strstr(plume,"float threshold=uintBitsToFloat(cb7[1].z)") &&
           strstr(plume,"category=1;"));
    char *cliff=world_geometry(0x3d,2,WORLD_SOLID|5,false);
    assert(cliff && strstr(cliff,"binding=33) uniform sampler2D leaf") &&
           strstr(cliff,"vec4 tr=uintBitsToFloat(cb8[1])") &&
           strstr(cliff,"textureLod(leaf,vec2(uv.x,1.-uv.y),3.).rgb") &&
           !strstr(cliff,"float threshold="));
    char *sources[] = {ray_capture_vertex(vert,4), ray_capture_geometry(4,0), ray_capture_geometry(6,0),
                       ray_capture_geometry(4,3), ray_capture_geometry(4,5),
                       ray_capture_vertex(ground,2), ray_capture_geometry(2,0), ray_capture_geometry(6,3),
                       ray_capture_geometry(4,-1), ray_capture_geometry(5,-1),
                       world_vertex(vert,false), world_vertex(ground,true),
                       world_geometry(0x3d,2,0,false), world_geometry(0xff,1,1,false),
                       world_geometry(3,3,1|WORLD_THRESHOLD,true), world_geometry(15,1,6|WORLD_THRESHOLD,true), world_geometry(15,1,5|WORLD_SOLID,false),
                       world_geometry(0x3d,2,-3,false), world_geometry(63,4,0,false), world_geometry(15,5,1,false), world_point(light), world_inline_sun(variant),probe,glass,drops,world_geometry(0x1ef6,2,0,false),world_geometry(63,2,WORLD_PATH,false),blend,plume,cliff,world_ridge_vertex(vert),world_geometry(0x3d,2,WORLD_RIDGE,false),
                       world_ridge_fragment("#version 460\nlayout(location=1) out vec4 c1; layout(location=2) out vec4 c2;\nvoid main() { c1=c2=vec4(1); }\n")};
    const char *paths[] = {"test.vert","four.geom","six.geom","paving.geom","wall.geom","ground.vert","ground.geom","path.geom","branch.geom","canopy.geom",
                          "world.vert","world_ground.vert","world_sparse.geom","world_grass.geom",
                          "world_cascade.geom","world_canopy.geom","world_solid.geom",
                          "world_stone.geom","world_water.geom","world_blades.geom","world_local.frag","world_inline.frag","world_diffuse.frag","world_glass.frag","world_rain.frag","world_large.geom","world_path.geom","world_path.frag","world_plume.geom","world_cliff.geom","ridge.vert","ridge.geom","ridge.frag"};
    for (size_t i=0;i<sizeof paths/sizeof paths[0];i++) {
        FILE *f=fopen(paths[i],"wb");
        assert(sources[i] && f && fputs(sources[i],f)>=0);
        fclose(f);
        free(sources[i]);
    }
    return 0;
}

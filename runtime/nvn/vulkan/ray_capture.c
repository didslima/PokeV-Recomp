#include "world_query.h"
#include "world_normal_glsl.h"
#include "world_sky_glsl.h"
#include "world_cloud_glsl.h"
#include "ray_capture.h"
#include "grass.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Trees and pots share shaders with alpha-tested foliage. Only capture
// known solid materials (albedo in texture slot two) on these passes.
bool ray_mixed_pass(uint64_t hash) {
    return hash == 0x985783b0d6337f30ull || hash == 0x730dd5d8c2c19466ull;
}

bool ray_solid_material(uint64_t albedo) {
    switch (albedo) {
        case 0x2cac00cc84b8ab70ull:
        case 0xd0dd9aef80fda81bull:  // trunks and exposed roots
        case 0x0b3e768de153165bull:
        case 0x1d03a43bd8bd857aull:
        case 0x3e8bd6d09d8fc017ull:
        case 0x3fa45904347153f0ull:
        case 0x51cb54a7a797cb2aull:
        case 0x59911e9fd62f1580ull:
        case 0x6bba64f1a08dc1e2ull:
        case 0x94b90385dd421812ull:
        case 0x9eef97b402f931c7ull:
        case 0xd975d1e5d817db59ull:
        case 0x2232bd5b0b0f1663ull:  // pots and soil
        case 0x44ffac480fa298ecull:
        case 0x66ce3856bae2315aull:
        case 0xd154cc236267ed87ull:
        case 0xc353d0212cb26563ull:
            return true;
        default: return false;
    }
}

int ray_capture_slots(uint64_t hash, uint32_t outputs) {
    if (outputs == 3 && (hash == 0x36be4e67b917a52eull || hash == 0x950f4f0e19af878eull)) return 2;
    if (outputs == 61 && hash == 0x3d29d0c7102a6831ull) return 6; // rock faces, unused location 1
    if (outputs == 31 && hash == 0x7445a74eeafa92f0ull) return 5;
    if (outputs == 15) {
        if (hash == 0xf6336c19a7f82989ull) return 4;
        if (ray_mixed_pass(hash)) return 4;
        switch (hash) {
            case 0x5621b8bfd60c963eull:  // walls, roofs
            case 0xee7d179038ce407dull:  // doors, fences, lamps
            case 0xc379d7e56be71f36ull:  // paving, curbs, steps
            case 0x9be7c13124892d4full:  // exterior stonework
                return 4;
        }
    }
    if (hash == 0x8417f840e720289cull && outputs == 63) return 6;
    return 0;
}

// A vertex scale row is zero in z unless this draw is part of the selected frame.
static const char vertex_tail[] =
    "layout(std140,set=0,binding=18) uniform RayRow { vec4 rayRow; };\n"
    "layout(location=6) out vec4 rayWorld;\n"
    "layout(location=7) flat out uint rayEnabled;\n"
    "void main(){\n"
    "  shellOriginal();\n"
    "  rayEnabled=uint(rayRow.z); rayWorld=vec4(0);\n"
    "  if(rayEnabled!=0u){\n"
    "    mat4 vp=mat4(uintBitsToFloat(cb5[0]),uintBitsToFloat(cb5[1]),uintBitsToFloat(cb5[2]),uintBitsToFloat(cb5[3]));\n"
    "    rayWorld=inverse(vp)*gl_Position;\n"
    "  }\n"
    "}\n";

// Both terrain passes export their world coordinates directly. Avoid
// reconstructing distant slopes through the inverse view projection.
static const char terrain_tail[] =
    "layout(std140,set=0,binding=18) uniform RayRow { vec4 rayRow; };\n"
    "layout(location=6) out vec4 rayWorld;\n"
    "layout(location=7) flat out uint rayEnabled;\n"
    "void main(){\n"
    "  shellOriginal();\n"
    "  rayEnabled=uint(rayRow.z); rayWorld=vec4(v1.xyz,1.0);\n"
    "}\n";

char *ray_capture_vertex(const char *source, int slots) {
    if (!source || (slots != 2 && slots != 4 && slots != 5 && slots != 6) ||
        !strstr(source, slots == 2 ? "uvec4 cb5[32]" : "uvec4 cb5[16]") ||
        strstr(source, "binding = 18") || strstr(source, "gl_ClipDistance") || strstr(source, "gl_Layer")) return NULL;
    bool sparse = slots == 6 && !strstr(source, "layout(location = 1) out vec4 v1;") &&
                  !strstr(source, "layout(location = 1) out ");
    for (int i = 0; i < slots; ++i) {
        if (sparse && i == 1) continue;
        char decl[64];
        snprintf(decl, sizeof decl, "layout(location = %d) out vec4 v%d;", i, i);
        if (!strstr(source, decl)) return NULL;
    }
    // Fill the gap only for the known five-output rock variant.
    if (sparse) {
        char tail[sizeof vertex_tail + 128];
        snprintf(tail, sizeof tail, "layout(location=1) out vec4 unusedRock;\n%s", vertex_tail);
        return shell_wrap(source, tail);
    }
    return shell_wrap(source, slots == 2 || slots == 5 ? terrain_tail : vertex_tail);
}

int stone_slot(uint64_t hash) {
    if (hash == 0xc379d7e56be71f36ull || hash == 0x8417f840e720289cull) return 3;
    if (hash == 0x9be7c13124892d4full) return 5;
    return 0;
}

float stone_height(int slot, uint64_t albedo) {
    if (slot == 3 && albedo == 0x8592a4810605abf8ull) return 0.070f;
    if (slot == 3 && albedo == 0xaccd52c92c1bfb3cull) return 0.016f;
    if (slot == 5 && albedo == 0xe8527beec660be1eull) return 0.012f;
    return 0;
}

// The path spans one UV period across its width. The borders cross the
// wrap on bends. Interpolate UV first, then evaluate the shoulder in the
// fragment shader so the coarse crack seal and displaced strips agree.
#define PATH_EDGE "float pathEdge(float v){return 1.-smoothstep(.049,.163,abs(fract(v+.5)-.5));}\n"

char *world_path_blend(const char *source) {
    if (!source || strstr(source,"pathEdge(")) return NULL;
    const char *main=strstr(source,"void main() {");
    const char *sample=main ? strstr(main,"vec4 t = texture(t4,") : NULL;
    const char *color=sample ? strstr(sample,"r2 = as_u(t[0]);") : NULL;
    const char weight[]="r6 = as_u((as_f(r23) * as_f(cb7[9][3])));";
    const char *mix=color ? strstr(color,weight) : NULL;
    if (!mix || !strstr(source,"cb8[1][3]") || !strstr(source,"v0[1]")) return NULL;
    size_t size=strlen(source)+1024;
    char *result=malloc(size);
    if (!result) return NULL;
    snprintf(result,size,"%.*slayout(location=6) flat in float pathActive;\n"
        PATH_EDGE
        "%.*sif(pathActive>0.)t.rgb=min(vec3(1),t.rgb*vec3(1.25,1.08,1.02));\n"
        "%.*s%s\n"
        "if(pathActive>0.)r6=as_u(max(as_f(r6),pathEdge((v0.y-as_f(cb8[1][3]))*as_f(cb8[1][1]))));\n%s",
        (int)(main-source),source,(int)(color-main),main,(int)(mix-color),color,weight,mix+strlen(weight));
    return result;
}

// These passes share the UV transform and tangent basis. Use the same
// sampler as the material so replacement textures also drive the relief.
// Keep the original bottom face for the depth prepass and ray proxy.
// Six-varying paths use one invocation per strip to stay below the
// geometry output limit. Invocation zero alone emits the ray proxy.
static const char relief[] =
    "layout(set=0,binding=18,std140) uniform RayRow { vec4 rayRow; };\n"
    "layout(set=0,binding=5,std140) uniform Camera { uvec4 cb5[16]; };\n"
    "#ifndef WORLD_PATH_PATCH\n"
    "layout(set=1,binding=8,std140) uniform Material { uvec4 cb8[2]; };\n"
    "layout(set=1,binding=32+STONE) uniform sampler2D albedo;\n"
    "#endif\n"
    "#if SLOTS == 6\n"
    "layout(set=1,binding=7,std140) uniform Mix { uvec4 cb7[10]; };\n"
    "#ifdef WORLD_PATH_PATCH\n"
    "layout(location=6) flat out float pathActive;\n"
    PATH_EDGE
    "#define GRID 22\n"
    "#else\n"
    "#define GRID 15\n"
    "#endif\n"
    "#else\n"
    "#define GRID 5\n"
    "#endif\n"
    "#define BLEND(a) (a[0]*w.x+a[1]*w.y+a[2]*w.z)\n"
    "void stoneVertex(int x,int y){\n"
    "  vec3 w=vec3(GRID-x-y,x,y)/float(GRID);\n"
    "  b0=BLEND(a0); b1=BLEND(a1); b2=BLEND(a2); b3=BLEND(a3);\n"
    "  vec4 clip=gl_in[0].gl_Position*w.x+gl_in[1].gl_Position*w.y+gl_in[2].gl_Position*w.z;\n"
    "  vec4 tr=uintBitsToFloat(cb8[1]);\n"
    "  vec2 uv=(b0.xy-tr.zw)*tr.xy;\n"
    "  uv.y=1.0-uv.y;\n"
    "#if SLOTS == 6\n"
    "  b4=BLEND(a4); b5=BLEND(a5);\n"
    "  float sand=clamp(b5.w*uintBitsToFloat(cb7[9].w),0.0,1.0);\n"
    "  float height=textureLod(albedo,uv,1.0).a;\n"
    "#ifdef WORLD_PATH_PATCH\n"
    "  pathActive=rayRow.y-1.;\n"
    "  if(pathActive>0.)sand=max(sand,pathEdge(uv.y));\n"
    "  height=smoothstep(.10,.94,height);\n"
    "#endif\n"
    "  height*=1.0-sand;\n"
    "#else\n"
    "  vec3 rgb=textureLod(albedo,uv,2.0).rgb;\n"
    "  float lum=dot(rgb,vec3(0.2126,0.7152,0.0722));\n"
    "  float height=smoothstep(0.045,0.42,lum);\n"
    "#endif\n"
    "  float h=height*rayRow.w*(1.0-smoothstep(6.0,12.0,clip.w));\n"
    "  vec3 delta=b2.xyz*(h*inversesqrt(max(0.0001,dot(b2.xyz,b2.xyz))));\n"
    "  b1.xyz+=delta;\n"
    "#ifdef WORLD_PATH_PATCH\n"
    "  pathPoint(w,delta,uv,h);\n"
    "#endif\n"
    "  gl_Position=clip+uintBitsToFloat(cb5[0])*delta.x+uintBitsToFloat(cb5[1])*delta.y+uintBitsToFloat(cb5[2])*delta.z;\n"
    "  EmitVertex();\n"
    "}\n"
    "void stonePatch(){\n"
    "  if(rayRow.w<=0.0) return;\n"
    "  vec3 z=vec3(gl_in[0].gl_Position.w,gl_in[1].gl_Position.w,gl_in[2].gl_Position.w);\n"
    "  if(all(greaterThanEqual(z,vec3(12))) || all(lessThanEqual(z,vec3(0)))) return;\n"
    "#ifdef WORLD_PATH_PATCH\n"
    "  // Split long strips across two invocations, sharing their boundary edge.\n"
    "  int row=gl_InvocationID-1;\n"
    "  int x=row%GRID,first=row>=GRID?14:0;\n"
    "  int last=min(first+14,GRID-x);\n"
    "  for(int y=first;y<last;y++){stoneVertex(x,y);stoneVertex(x+1,y);}\n"
    "  stoneVertex(x,last);\n"
    "  if(last<GRID-x)stoneVertex(x+1,last);\n"
    "  EndPrimitive();\n"
    "#else\n"
    "#if SLOTS == 6\n"
    "  int x=gl_InvocationID-1;\n"
    "  {\n"
    "#else\n"
    "  for(int x=0;x<GRID;x++){\n"
    "#endif\n"
    "    for(int y=0;y<GRID-x;y++){\n"
    "      stoneVertex(x,y);\n"
    "      stoneVertex(x+1,y);\n"
    "    }\n"
    "    stoneVertex(x,GRID-x);\n"
    "    EndPrimitive();\n"
    "  }\n"
    "#endif\n"
    "}\n";

// The counter counts attempted writes. Consumers must clamp it to capacity.
// Exclude degenerate geometry and nonfinite positions before the AS build.
static const char leaves[] =
    "#define CANOPY\n"
    "#if SLOTS == 5\n"
    "layout(set=1,binding=33) uniform sampler2D leaf;\n"
    "#else\n"
    "layout(set=1,binding=34) uniform sampler2D leaf;\n"
    "#endif\n"
    "layout(set=1,binding=8,std140) uniform LeafMaterial { uvec4 cb8[2]; };\n"
    "// Raster triangles stay intact. Only opaque portions enter the ray proxy.\n"
    "void leafCell(vec3 p[3], vec2 uv[3], vec2 a, vec2 b, vec2 c){\n"
    "    vec2 mid=(a+b+c)/3.;\n"
    "    vec2 st=uv[0]+(uv[1]-uv[0])*mid.x+(uv[2]-uv[0])*mid.y;\n"
    "    if(textureLod(leaf,st,0.).a<.45)return;\n"
    "    uint first=atomicAdd(dst.count,1u);\n"
    "    if(first>=dst.capacity)return;\n"
    "    vec3 u=p[1]-p[0],v=p[2]-p[0];\n"
    "    dst.v[first*3+0]=vec4(p[0]+u*a.x+v*a.y,1.);\n"
    "    dst.v[first*3+1]=vec4(p[0]+u*b.x+v*b.y,1.);\n"
    "    dst.v[first*3+2]=vec4(p[0]+u*c.x+v*c.y,1.);\n"
    "}\n"
    "void leafProxy(vec3 p[3],float depth){\n"
    "    vec4 tr=uintBitsToFloat(cb8[1]);\n"
    "    vec2 uv[3];\n"
    "    for(int i=0;i<3;i++){\n"
    "        uv[i]=(a0[i].xy-tr.zw)*tr.xy;\n"
    "        uv[i].y=1.-uv[i].y;\n"
    "    }\n"
    "    int grid=depth<16.?6:depth<32.?3:1;\n"
    "    float stepSize=1./float(grid);\n"
    "    vec2 dx=vec2(stepSize,0),dy=dx.yx;\n"
    "    for(int i=0;i<grid;i++)for(int j=0;j<grid-i;j++){\n"
    "        vec2 a=vec2(i,j)*stepSize;\n"
    "        leafCell(p,uv,a,a+dx,a+dy);\n"
    "        if(i+j+1<grid)leafCell(p,uv,a+dx,a+dx+dy,a+dy);\n"
    "    }\n"
    "}\n";

static const char geometry[] =
    "#version 460\n"
    "#define SLOTS %d\n"
    "layout(triangles) in;\n"
    "#define STONE %d\n"
    "#if SLOTS == 6 && STONE\n"
    "layout(invocations=16) in;\n"
    "#endif\n"
    "layout(triangle_strip,max_vertices=%d) out;\n"
    "layout(set=0,binding=23,std430) buffer Triangles { uint count; uint capacity; vec4 v[]; } dst;\n"
    "layout(location=6) in vec4 world[];\n"
    "layout(location=7) flat in uint enabledIn[];\n"
    "layout(location=0) in vec4 a0[]; layout(location=0) out vec4 b0;\n"
    "layout(location=1) in vec4 a1[]; layout(location=1) out vec4 b1;\n"
    "#if SLOTS >= 4\n"
    "layout(location=2) in vec4 a2[]; layout(location=2) out vec4 b2;\n"
    "layout(location=3) in vec4 a3[]; layout(location=3) out vec4 b3;\n"
    "#endif\n"
    "#if SLOTS >= 5\n"
    "layout(location=4) in vec4 a4[]; layout(location=4) out vec4 b4;\n"
    "#endif\n"
    "#if SLOTS == 6\n"
    "layout(location=5) in vec4 a5[]; layout(location=5) out vec4 b5;\n"
    "#endif\n"
    "invariant gl_Position;\n"
    "%s"
    "void recordTriangle(){\n"
    "  if(enabledIn[0]==0u) return;\n"
    "  vec3 z=vec3(gl_in[0].gl_Position.w,gl_in[1].gl_Position.w,gl_in[2].gl_Position.w);\n"
    "  if(all(greaterThan(z,vec3(90))) || all(lessThan(z,vec3(-35)))) return;\n"
    "  vec3 p[3];\n"
    "  for(int i=0;i<3;i++){\n"
    "    p[i]=world[i].xyz/world[i].w;\n"
    "    if(!all(lessThan(abs(p[i]),vec3(100000.0)))) return;\n"
    "  }\n"
    "  vec3 n=cross(p[1]-p[0],p[2]-p[0]);\n"
    "  if(dot(n,n)<1e-14) return;\n"
    "#ifdef CANOPY\n"
    "  if(enabledIn[0]==2u){leafProxy(p,max(z.x,max(z.y,z.z)));return;}\n"
    "#endif\n"
    "  uint first=atomicAdd(dst.count,1u);\n"
    "  if(first<dst.capacity) for(uint i=0;i<3;i++) dst.v[first*3+i]=vec4(p[i],1);\n"
    "}\n"
    "%s"
    "void main(){\n"
    "#if SLOTS == 6 && STONE\n"
    "  if(gl_InvocationID!=0){stonePatch();return;}\n"
    "#endif\n"
    "  recordTriangle();\n"
    "  for(int i=0;i<3;i++){\n"
    "    gl_Position=gl_in[i].gl_Position;\n"
    "    b0=a0[i]; b1=a1[i];\n"
    "#if SLOTS >= 4\n"
    "    b2=a2[i]; b3=a3[i];\n"
    "#endif\n"
    "#if SLOTS >= 5\n"
    "    b4=a4[i];\n"
    "#endif\n"
    "#if SLOTS == 6\n"
    "    b5=a5[i];\n"
    "#endif\n"
    "    EmitVertex();\n"
    "  }\n"
    "  EndPrimitive();\n"
    "#if STONE && SLOTS == 4\n"
    "  stonePatch();\n"
    "#endif\n"
    "}\n";

char *ray_capture_geometry(int slots, int stone) {
    bool canopy = stone == -1 && (slots == 4 || slots == 5);
    if (canopy) stone = 0;
    if (stone && !(slots == 6 && stone == 3) && !(slots == 4 && (stone == 3 || stone == 5))) return NULL;
    if (slots != 2 && slots != 4 && slots != 5 && slots != 6) return NULL;
    size_t size = sizeof geometry + (canopy ? sizeof leaves + 32 : 0) + (stone ? sizeof relief : 0);
    char *result = malloc(size);
    if (result) snprintf(result, size, geometry, slots, stone, stone ? (slots == 6 ? 31 : 38) : 3, canopy ? leaves : "", stone ? relief : "");
    return result;
}

// Append the inverse camera transform *after* animation, skinning, wind and
// instancing. Terrain already exports world space at location 1.
static char *capture_vertex(const char *source, bool terrain, bool ridge) {
    if (!source || strstr(source, "binding = 18") || strstr(source, "gl_ClipDistance") ||
        strstr(source, "gl_Layer") || !strstr(source, terrain ? "out vec4 v1;" : "cb5[0]")) return NULL;
    static const char prefix[] =
        "layout(std140,set=0,binding=18) uniform RayRow {vec4 row;};\n"
        "layout(location=15) flat out uint objectKey;\n"
        "layout(location=13) out vec4 world;\n"
        "layout(location=14) flat out uint enabled;\n"
        "void main(){shellOriginal();enabled=uint(row.z);world=vec4(0);objectKey=row.x>0.?uint(row.x)+uint(gl_InstanceIndex)*2654435761u:0u;\n";
    static const char inverse_camera[] =
        " if(enabled!=0u){\n"
        "  mat4 vp=mat4(uintBitsToFloat(cb5[0]),uintBitsToFloat(cb5[1]),uintBitsToFloat(cb5[2]),uintBitsToFloat(cb5[3]));\n"
        "  mat3 basis=mat3(vp[0].xyw,vp[1].xyw,vp[2].xyw);\n"
        "  if(abs(determinant(basis))>.00001)world=vec4(inverse(basis)*(gl_Position.xyw-vp[3].xyw),1.);\n"
        "  else world=inverse(vp)*gl_Position;\n"
        " }\n";
    static const char projection[] =
        "layout(location=8) flat out mat3x4 project;\n";
    static const char columns[] =
        "project=mat3x4(uintBitsToFloat(cb5[0]),uintBitsToFloat(cb5[1]),uintBitsToFloat(cb5[2]));\n";
    char tail[sizeof prefix + sizeof inverse_camera + sizeof projection + sizeof columns + 64];
    snprintf(tail,sizeof tail,"%s%s%s%s}\n",ridge ? projection : "",prefix,
             terrain ? "world=vec4(v1.xyz,1.);\n" : inverse_camera,ridge ? columns : "");
    if(strstr(source,"meadowFlex") && strstr(source,"float cover=")){
        const char *key="objectKey=row.x>0.?";
        const char *m=strstr(tail,key);
        if(!m)return NULL;
        const char *marker="(uint(gl_InstanceIndex)&65536u)==0u&&";
        size_t pos=(size_t)(m-tail)+strlen("objectKey=");
        if(strlen(tail)+strlen(marker)>=sizeof tail)return NULL;
        memmove(tail+pos+strlen(marker),tail+pos,strlen(tail+pos)+1);
        memcpy(tail+pos,marker,strlen(marker));
    }
    return shell_wrap(source,tail);
}

char *world_vertex(const char *source, bool terrain) {
    return capture_vertex(source,terrain,false);
}

char *world_ridge_vertex(const char *source) {
    return capture_vertex(source,false,true);
}

// Preserve sparse varying locations. The raster triangle is always emitted,
// even for a rejected or inactive ray primitive.
int world_coverage(const char *source, int selector) {
    if (!strstr(source,"discard;")) return selector|WORLD_SOLID;
    if (strstr(source," < as_f(cb7[1][2]))") && strstr(source,"binding = 7) uniform CB7"))
        return selector|WORLD_THRESHOLD;
    return selector;
}

// Invocation zero keeps the original triangle as a crack seal and as the
// stable history proxy. The other strips contribute live displaced faces
// without publishing camera-dependent keys to the retention table.
static const char path_capture[] =
    "#define WORLD_PATH_PATCH\n"
    "#define SLOTS 6\n"
    "#define albedo leaf\n"
    "#define b0 v0\n"
    "#define b1 v1\n"
    "#define b2 v2\n"
    "#define b3 v3\n"
    "#define b4 v4\n"
    "#define b5 v5\n"
    "vec3 previousA=vec3(0),previousB=vec3(0);\n"
    "vec2 uvA=vec2(0),uvB=vec2(0);\n"
    "float ha=0.,hb=0.;\n"
    "int emitted=0;\n"
    "void pathPoint(vec3 w,vec3 delta,vec2 uv,float height){\n"
    "    if(enabled[0]==0u||mesh.stats[13]!=0u)return;\n"
    "    vec3 p=delta;\n"
    "    for(int k=0;k<3;k++)p+=w[k]*(world[k].xyz/world[k].w);\n"
    "    if(emitted>=2 && max(height,max(ha,hb))>0.){\n"
    "        vec3 a=(emitted&1)==0?previousA:previousB;\n"
    "        vec3 b=(emitted&1)==0?previousB:previousA;\n"
    "        vec3 n=cross(b-a,p-a);\n"
    "        if(dot(n,n)>1e-18 && all(lessThan(max(max(abs(a),abs(b)),abs(p)),vec3(100000.)))){\n"
    "            uint idx=atomicAdd(mesh.count,1u);\n"
    "            atomicAdd(mesh.stats[category],1u);\n"
    "            if(idx<mesh.cap){\n"
    "                vec3 rgb=textureLod(leaf,(uvA+uvB+uv)/3.,2.).rgb;\n"
    "                mesh.v[3*idx]=uvec4(floatBitsToUint(a),packUnorm4x8(vec4(rgb,1)));\n"
    "                mesh.v[3*idx+1]=uvec4(floatBitsToUint(b),~0u);\n"
    "                mesh.v[3*idx+2]=uvec4(floatBitsToUint(p),~0u);\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "    previousA=previousB;previousB=p;uvA=uvB;uvB=uv;ha=hb;hb=height;emitted++;\n"
    "}\n";

char *world_ridge_fragment(const char *source) {
    if(!source || !strstr(source,"out vec4 c1;") || !strstr(source,"out vec4 c2;") || strstr(source,"ridgePoint"))return NULL;
    static const char tail[] =
        WORLD_NORMAL_GLSL
        "layout(location=8) in vec4 ridgePoint;\n"
        "float grain(vec3 p){\n"
        "    vec3 i=floor(p),f=fract(p);\n"
        "    f=f*f*(3.-2.*f);\n"
        "    vec4 s=vec4(0.,1.,157.,158.)+dot(i,vec3(1.,157.,113.));\n"
        "    vec4 a=fract(s*.1031),b=fract((s+113.)*.1031);\n"
        "    a*=a+33.33;b*=b+33.33;\n"
        "    vec4 v=mix(fract(a*(a+a)),fract(b*(b+b)),f.z);\n"
        "    return dot(mix(v.xy,v.zw,f.y),vec2(1.-f.x,f.x))-.5;\n"
        "}\n"
        "void main(){\n"
        "    shellOriginal();\n"
        "    if(ridgePoint.w<=0.)return;\n"
        "    vec3 p=ridgePoint.xyz;\n"
        "    vec3 dx=dFdx(p),dy=dFdy(p);\n"
        "    float footprint=max(length(dx),length(dy));\n"
        "    float broad=grain(p*.042);\n"
        "    vec3 q=p+vec3(4.,7.,-4.)*broad;\n"
        "    float seam=grain(q*vec3(.034,.32,.034));\n"
        "    float outcrop=grain(q*vec3(.19,.064,.19));\n"
        "    float flake=grain(q*.62)*(1.-smoothstep(.45,1.9,footprint));\n"
        "    float strata=grain(q*vec3(.024,.135,.024)+.34*outcrop);\n"
        "    float relief=3.4*broad+1.6*outcrop+.76*seam+.19*flake+1.95*strata;\n"
        "    float mineral=clamp(.24*broad+.22*outcrop+.13*seam+.33*strata,-.28,.28);\n"
        "    vec2 h=vec2(dFdx(relief),dFdy(relief));\n"
        "    uvec3 b=uvec3(round(c2.rgb*255.));\n"
        "    vec3 n=normalOf(vec2(b.x*16u+(b.y>>4),(b.y&15u)*256u+b.z)*(2./4095.)-1.);\n"
        "    vec3 s=cross(dy,n),t=cross(n,dx);\n"
        "    float det=dot(dx,s);\n"
        "    vec3 grad=(s*h.x+t*h.y)*(sign(det)/max(abs(det),1e-6));\n"
        "    float amount=ridgePoint.w*(1.-smoothstep(1.5,6.,footprint));\n"
        "    n=normalize(n-grad*(amount/max(1.,length(grad)*1.5)));\n"
        "    c1.rgb=clamp(c1.rgb*(1.+amount*mineral),0.,1.);\n"
        "    vec2 e=n.xy/dot(abs(n),vec3(1));\n"
        "    if(n.z<0.)e=(1.-abs(e.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(e,vec2(0)));\n"
        "    uvec2 u=uvec2(round(clamp(e*.5+.5,0.,1.)*4095.));\n"
        "    c2.rgb=vec3(u.x>>4,((u.x&15u)<<4)|(u.y>>8),u.y&255u)/255.;\n"
        "}\n";
    return shell_wrap(source,tail);
}

// Each edge uses its two endpoints only. Neighbours may disagree on winding.
static const char ridge_patch[] =
    "vec3 ridgeOffset(vec3 a,vec3 b){\n"
    "    float span=distance(a,b);\n"
    "    vec3 q=(a+b)*.5;\n"
    "    float amp=min(1.15,.027*span)*smoothstep(8.,28.,span)*(.01*float((enabled[0]-512u)>>7));\n"
    "    vec3 phase=vec3(dot(q,vec3(.113,.041,.093)),dot(q,vec3(.074,-.052,-.132)),dot(q,vec3(.152,.028,-.071)));\n"
    "    return amp*(sin(phase)+.35*sin(phase.yzx*2.15))*vec3(1.,.72,1.);\n"
    "}\n"
    "bool ridgePatch(){\n"
    "    if(enabled[0]<640u)return false;\n"
    "    vec3 p[6];vec4 clip[6];vec3 weights[6];\n"
    "    for(int i=0;i<3;i++){\n"
    "        p[i]=world[i].xyz/world[i].w;\n"
    "        if(!all(lessThan(abs(p[i]),vec3(100000.))))return false;\n"
    "        clip[i]=gl_in[i].gl_Position;\n"
    "        weights[i]=mat3(1.)[i];\n"
    "    }\n"
    "    bool moved=false;\n"
    "    for(int i=0;i<3;i++){\n"
    "        int j=(i+1)%3;\n"
    "        vec3 d=ridgeOffset(p[i],p[j]);\n"
    "        moved=moved||dot(d,d)>0.;\n"
    "        p[i+3]=.5*(p[i]+p[j])+d;\n"
    "        clip[i+3]=.5*(clip[i]+clip[j])+project[0]*d;\n"
    "        weights[i+3]=.5*(weights[i]+weights[j]);\n"
    "    }\n"
    "    if(!moved)return false;\n"
    "    for(int k=0;k<4;k++){\n"
    "        ivec3 f=k==3?ivec3(3,4,5):ivec3(k,3+k,3+(k+2)%3);\n"
    "        vec3 c=(weights[f.x]+weights[f.y]+weights[f.z])/3.;\n"
    "        capture(p[f.x],p[f.y],p[f.z],a0[0].xy*c.x+a0[1].xy*c.y+a0[2].xy*c.z,uint(k+1));\n"
    "        for(int i=0;i<3;i++){\n"
    "            int t=f[i];vec3 w=weights[t];\n"
    "            gl_Position=clip[t];ridgePoint=vec4(p[t],.01*float(enabled[0]&127u));\n"
    "            v0=a0[0]*w.x+a0[1]*w.y+a0[2]*w.z;\n"
    "            v2=a2[0]*w.x+a2[1]*w.y+a2[2]*w.z;\n"
    "            v3=a3[0]*w.x+a3[1]*w.y+a3[2]*w.z;\n"
    "            v4=a4[0]*w.x+a4[1]*w.y+a4[2]*w.z;\n"
    "            v5=a5[0]*w.x+a5[1]*w.y+a5[2]*w.z;\n"
    "            EmitVertex();\n"
    "        }\n"
    "        EndPrimitive();\n"
    "    }\n"
    "    return true;\n"
    "}\n";

static const char paving_shader[]=
    "layout(set=0,binding=18,std140) uniform PavingControl { vec4 pavingRow; };\n"
    "layout(set=0,binding=5,std140) uniform PavingCamera { uvec4 pavingCamera[16]; };\n"
    "#define PAVE_INTERP(a) (a[0]*w.x+a[1]*w.y+a[2]*w.z)\n"
    "const int pavingSteps=12;\n"
    "void pavingVertex(int i,int j) {\n"
    "    // Equal integer edge weights divide by the same fixed grid size on both faces.\n"
    "    vec3 w=vec3(pavingSteps-i-j,i,j)/float(pavingSteps);\n"
    "    v0=PAVE_INTERP(a0); v1=PAVE_INTERP(a1); v2=PAVE_INTERP(a2); v3=PAVE_INTERP(a3);\n"
    "    vec4 clip=gl_in[0].gl_Position*w.x+gl_in[1].gl_Position*w.y+gl_in[2].gl_Position*w.z;\n"
    "    vec4 uvTransform=uintBitsToFloat(cb8[1]);\n"
    "    vec2 uv=(v0.xy-uvTransform.zw)*uvTransform.xy;\n"
    "    uv.y=1.-uv.y;\n"
    "    // The t5 stone atlas holds sides and caps below the two rows of stone tops.\n"
    "    // Fade before the islands, keep slopes and vertical fascia untouched.\n"
    "    vec2 st=fract(uv);\n"
    "    float island=min(min(st.x,1.-st.x),min(st.y,.458-st.y));\n"
    "    float mask=smoothstep(.002,.021,island);\n"
    "    mask*=smoothstep(.82,.98,v2.y/max(length(v2.xyz),.0001));\n"
    "    float fade=1.-smoothstep(5.,11.,length(clip.xyw));\n"
    "    // Classify stone/mortar in linear space at the source footprint. The two\n"
    "    // plateaux deliberately reject learned albedo grain on both surfaces.\n"
    "    vec3 rgb=textureLod(leaf,uv,4.).rgb;\n"
    "    float luma=dot(rgb,vec3(.2126,.7152,.0722));\n"
    "    float chroma=clamp(rgb.b-.25*rgb.r,-.032,.032);\n"
    "    float score=luma+.72*chroma;\n"
    "    float bevel=smoothstep(.123,.167,score);\n"
    "    float height=pavingRow.w*bevel*mask*fade;\n"
    "    vec3 delta=vec3(0.,height,0.);\n"
    "    v1.xyz+=delta;\n"
    "    gl_Position=clip+uintBitsToFloat(pavingCamera[1])*height;\n"
    "    pathPoint(w,delta,uv,height);\n"
    "    EmitVertex();\n"
    "}\n"
    "void pavingStrip(){\n"
    "    if(pavingRow.w<=0.)return;\n"
    "    vec3 z=vec3(gl_in[0].gl_Position.w,gl_in[1].gl_Position.w,gl_in[2].gl_Position.w);\n"
    "    if(all(greaterThan(z,vec3(11.)))||all(lessThanEqual(z,vec3(0.))))return;\n"
    "    int i=gl_InvocationID-1;\n"
    "    for(int j=0;j<pavingSteps-i;j++){pavingVertex(i,j);pavingVertex(i+1,j);}\n"
    "    pavingVertex(i,pavingSteps-i);\n"
    "    EndPrimitive();\n"
    "}\n"
    "\n";

static const char course_shader[]=
    "layout(set=0,binding=18,std140) uniform CourseControl { vec4 courseRow; };\n"
    "layout(set=0,binding=5,std140) uniform CourseCamera { uvec4 courseVP[16]; };\n"
    "#define COURSE(a) (a[0]*w.x+a[1]*w.y+a[2]*w.z)\n"
    "const float stagger[10]=float[10](.438,0.,.5755,.143,.7115,.585,.152,.7275,.296,.8635);\n"
    "vec2 originalUV;\n"
    "mat2 fromTile;\n"
    "vec2 cellScale=vec2(12.,20.);\n"
    "vec4 tilePoint(vec2 pos,float h){\n"
    "    vec2 k=fromTile*(pos-originalUV);\n"
    "    return vec4(1.-k.x-k.y,k,h);\n"
    "}\n"
    "void courseVertex(vec4 point){\n"
    "    vec3 w=max(point.xyz,vec3(0.));\n"
    "    w/=dot(w,vec3(1.));\n"
    "    v0=COURSE(a0); v1=COURSE(a1); v2=COURSE(a2); v3=COURSE(a3);\n"
    "    vec4 clip=gl_in[0].gl_Position*w.x+gl_in[1].gl_Position*w.y+gl_in[2].gl_Position*w.z;\n"
    "    vec4 tr=uintBitsToFloat(cb8[1]);\n"
    "    vec2 uv=(v0.xy-tr.zw)*tr.xy;\n"
    "    uv.y=1.-uv.y;\n"
    "    float h=point.w;\n"
    "    vec3 delta=vec3(0.,h,0.);\n"
    "    v1.xyz+=delta;\n"
    "    gl_Position=clip+uintBitsToFloat(courseVP[1])*h;\n"
    "    pathPoint(w,delta,uv,h);\n"
    "    EmitVertex();\n"
    "}\n"
    "// Clip the top and each bevel against all three guest triangle edges.\n"
    "// A convex quadrilateral clipped by three half-planes has at most seven corners.\n"
    "void facet(vec4 a,vec4 b,vec4 c,vec4 d,bool mirrored){\n"
    "    vec4 q[8],outp[8];\n"
    "    q[0]=a;q[1]=mirrored?d:b;q[2]=c;q[3]=mirrored?b:d;\n"
    "    int n=4;\n"
    "    for(int k=0;k<3;k++){\n"
    "        vec4 prev=q[n-1];\n"
    "        int m=0;\n"
    "        for(int t=0;t<n;t++){\n"
    "            vec4 cur=q[t];\n"
    "            if((prev[k]<0.)!=(cur[k]<0.)){\n"
    "                vec4 crossPoint=mix(prev,cur,prev[k]/(prev[k]-cur[k]));\n"
    "                crossPoint[k]=0.;\n"
    "                outp[m++]=crossPoint;\n"
    "            }\n"
    "            if(cur[k]>=0.)outp[m++]=cur;\n"
    "            prev=cur;\n"
    "        }\n"
    "        if(m<3)return;\n"
    "        n=m;\n"
    "        for(int t=0;t<n;t++)q[t]=outp[t];\n"
    "    }\n"
    "    emitted=0;\n"
    "    for(int t=0;t<n;t++){\n"
    "        int idx=t==0?0:((t&1)!=0?(t+1)/2:n-t/2);\n"
    "        courseVertex(q[idx]);\n"
    "    }\n"
    "    EndPrimitive();\n"
    "}\n"
    "void courseStrip(){\n"
    "    if(!(courseRow.w>0.))return;\n"
    "    vec3 a=gl_in[0].gl_Position.xyw,b=gl_in[1].gl_Position.xyw,c=gl_in[2].gl_Position.xyw;\n"
    "    vec3 nearBox=clamp(vec3(0.),min(a,min(b,c)),max(a,max(b,c)));\n"
    "    if(dot(nearBox,nearBox)>110.25||max(a.z,max(b.z,c.z))<-.05)return;\n"
    "    if(min(a2[0].y,min(a2[1].y,a2[2].y))<.96)return;\n"
    "    vec4 tr=uintBitsToFloat(cb8[1]);\n"
    "    vec2 tileScale=tr.xy*vec2(12.,-20.);\n"
    "    originalUV=(a0[0].xy-tr.zw)*tileScale+vec2(0.,20.);\n"
    "    vec2 u=(a0[1].xy-a0[0].xy)*tileScale,v=(a0[2].xy-a0[0].xy)*tileScale;\n"
    "    mat2 axes=mat2(u,v);\n"
    "    float det=determinant(axes);\n"
    "    if(!(abs(det)>.0001))return;\n"
    "    vec2 bot=originalUV+min(vec2(0.),min(u,v)),top=originalUV+max(vec2(0.),max(u,v));\n"
    "    if(top.x-bot.x>12.75||top.y-bot.y>33.75)return;\n"
    "    int id=int(enabled[0]>>8u)-65536;\n"
    "    float row=floor(bot.y)+float(id/14);\n"
    "    if(row>=top.y)return;\n"
    "    float phase=stagger[int(mod(row,10.))];\n"
    "    float col=floor(bot.x-phase)+phase+float(id%14);\n"
    "    if(col>=top.x)return;\n"
    "    fromTile=inverse(axes);\n"
    "    vec2 origin=vec2(col,row);\n"
    "    vec3 w=tilePoint(origin+.5,0.).xyz;\n"
    "    vec3 reach=vec3(abs(fromTile[0].x+fromTile[0].y)+abs(fromTile[1].x+fromTile[1].y),\n"
    "        abs(fromTile[0].x)+abs(fromTile[1].x),abs(fromTile[0].y)+abs(fromTile[1].y))*.5;\n"
    "    if(any(lessThan(w+reach,vec3(-.0001))))return;\n"
    "    vec3 center=a*w.x+b*w.y+c*w.z;\n"
    "    float h=courseRow.w*(1.-smoothstep(5.5,9.,length(center)));\n"
    "    if(h<.00008||center.z<-.5)return;\n"
    "    vec4 outerP[4],innerP[4];\n"
    "    for(int i=0;i<4;i++){\n"
    "        vec2 signXY=vec2(i==1||i==2?1.:-1.,i>=2?1.:-1.);\n"
    "        outerP[i]=tilePoint(origin+.5+signXY*(.5-cellScale*(.38/512.)),0.);\n"
    "        innerP[i]=tilePoint(origin+.5+signXY*(.5-cellScale*(1.85/512.)),h);\n"
    "    }\n"
    "    bool flip=det<0.;\n"
    "    facet(innerP[0],innerP[1],innerP[2],innerP[3],flip);\n"
    "    for(int i=0;i<4;i++){\n"
    "        int j=(i+1)&3;\n"
    "        facet(outerP[i],outerP[j],innerP[j],innerP[i],flip);\n"
    "    }\n"
    "}\n";

static const char harbor_shader[]=
    "layout(set=0,binding=18,std140) uniform CourseControl { vec4 courseRow; };\n"
    "layout(set=0,binding=5,std140) uniform CourseCamera { uvec4 courseVP[16]; };\n"
    "#define COURSE(a) (a[0]*w.x+a[1]*w.y+a[2]*w.z)\n"
    "const float stagger[10]=float[10](.438,0.,.5755,.143,.7115,.585,.152,.7275,.296,.8635);\n"
    "vec2 originalUV;\n"
    "mat2 fromTile;\n"
    "vec2 cellScale=vec2(8.,16.);\n"
    "vec4 tilePoint(vec2 pos,float h){\n"
    "    vec2 k=fromTile*(pos-originalUV);\n"
    "    return vec4(1.-k.x-k.y,k,h);\n"
    "}\n"
    "// Turn the entire normal-map basis with the displaced bevel. Use\n"
    "// local vectors to avoid subtracting two metre-scale world positions\n"
    "// for every millimetre of bevel. Top and substrate keep their basis.\n"
    "vec3 tiltAxis;\n"
    "float tiltInv;\n"
    "vec3 bevelVec(vec4 dp){\n"
    "    return (a1[1].xyz-a1[0].xyz)*dp.y+(a1[2].xyz-a1[0].xyz)*dp.z;\n"
    "}\n"
    "vec3 tilt(vec3 v){\n"
    "    vec3 e=cross(tiltAxis,v);\n"
    "    return v+e+cross(tiltAxis,e)*tiltInv;\n"
    "}\n"
    "void alignBevel(vec4 a,vec4 b,vec4 d){\n"
    "    tiltAxis=vec3(0);tiltInv=.5;\n"
    "    if(abs(d.w-a.w)<.00001)return;\n"
    "    vec3 u=bevelVec(b-a),v=bevelVec(d-a);\n"
    "    vec3 f=cross(u,v),n=cross(u,v+vec3(0.,d.w-a.w,0.));\n"
    "    if(min(dot(f,f),dot(n,n))<1.e-14)return;\n"
    "    f=normalize(f)*sign(f.y);n=normalize(n)*sign(n.y);\n"
    "    vec3 k=cross(f,n);\n"
    "    float m=length(k);\n"
    "    if(!(m>.0001))return;\n"
    "    // The donor normals already include a grout gradient, so soften\n"
    "    // this rotation, and keep it below sixteen degrees at all times.\n"
    "    float s=min(.27,.58*m);\n"
    "    mat3 vp=mat3(uintBitsToFloat(courseVP[0].xyw),uintBitsToFloat(courseVP[1].xyw),uintBitsToFloat(courseVP[2].xyw));\n"
    "    if(abs(determinant(vp))<.00001)return;\n"
    "    vec3 clip=gl_in[0].gl_Position.xyw*a.x+gl_in[1].gl_Position.xyw*a.y+gl_in[2].gl_Position.xyw*a.z;\n"
    "    vec3 V=normalize(-inverse(vp)*clip);\n"
    "    vec3 bent=f*sqrt(1.-s*s)+cross(k/m,f)*s;\n"
    "    s*=smoothstep(.06,.21,dot(bent,V));\n"
    "    tiltAxis=k*(s/m);tiltInv=1./(1.+sqrt(1.-s*s));\n"
    "}\n"
    "void courseVertex(vec4 point){\n"
    "    vec3 w=max(point.xyz,vec3(0.));\n"
    "    w/=dot(w,vec3(1.));\n"
    "    v0=COURSE(a0); v1=COURSE(a1); v2=COURSE(a2); v3=COURSE(a3);\n"
    "    v2.xyz=tilt(v2.xyz); v3.xyz=tilt(v3.xyz);\n"
    "    vec4 clip=gl_in[0].gl_Position*w.x+gl_in[1].gl_Position*w.y+gl_in[2].gl_Position*w.z;\n"
    "    vec4 tr=uintBitsToFloat(cb8[1]);\n"
    "    vec2 uv=(v0.xy-tr.zw)*tr.xy;\n"
    "    uv.y=1.-uv.y;\n"
    "    float h=point.w;\n"
    "    vec3 delta=vec3(0.,h,0.);\n"
    "    v1.xyz+=delta;\n"
    "    gl_Position=clip+uintBitsToFloat(courseVP[1])*h;\n"
    "    pathPoint(w,delta,uv,h);\n"
    "    EmitVertex();\n"
    "}\n"
    "// Clip the top and each bevel against all three guest triangle edges.\n"
    "// A convex quadrilateral clipped by three half-planes has at most seven corners.\n"
    "void facet(vec4 a,vec4 b,vec4 c,vec4 d,bool mirrored){\n"
    "    vec4 q[8],outp[8];\n"
    "    q[0]=a;q[1]=mirrored?d:b;q[2]=c;q[3]=mirrored?b:d;\n"
    "    int n=4;\n"
    "    for(int k=0;k<3;k++){\n"
    "        vec4 prev=q[n-1];\n"
    "        int m=0;\n"
    "        for(int t=0;t<n;t++){\n"
    "            vec4 cur=q[t];\n"
    "            if((prev[k]<0.)!=(cur[k]<0.)){\n"
    "                vec4 crossPoint=mix(prev,cur,prev[k]/(prev[k]-cur[k]));\n"
    "                crossPoint[k]=0.;\n"
    "                outp[m++]=crossPoint;\n"
    "            }\n"
    "            if(cur[k]>=0.)outp[m++]=cur;\n"
    "            prev=cur;\n"
    "        }\n"
    "        if(m<3)return;\n"
    "        n=m;\n"
    "        for(int t=0;t<n;t++)q[t]=outp[t];\n"
    "    }\n"
    "    alignBevel(a,b,d);\n"
    "    emitted=0;\n"
    "    for(int t=0;t<n;t++){\n"
    "        int idx=t==0?0:((t&1)!=0?(t+1)/2:n-t/2);\n"
    "        courseVertex(q[idx]);\n"
    "    }\n"
    "    EndPrimitive();\n"
    "}\n"
    "void courseStrip(){\n"
    "    int id=int(enabled[0]>>8u)-65536;\n"
    "    if(!(courseRow.w>0.)||mesh.stats[13]!=0u||mesh.cap<60000u)return;\n"
    "    vec3 a=gl_in[0].gl_Position.xyw,b=gl_in[1].gl_Position.xyw,c=gl_in[2].gl_Position.xyw;\n"
    "    vec3 nearBox=clamp(vec3(0.),min(a,min(b,c)),max(a,max(b,c)));\n"
    "    if(dot(nearBox,nearBox)>225.||max(a.z,max(b.z,c.z))<-.2)return;\n"
    "    vec3 n=cross(a1[1].xyz-a1[0].xyz,a1[2].xyz-a1[0].xyz);\n"
    "    if(!(abs(n.y)>.995*length(n)))return;\n"
    "    vec4 tr=uintBitsToFloat(cb8[1]);\n"
    "    vec2 tileScale=tr.xy*vec2(8.,-16.);\n"
    "    originalUV=(a0[0].xy-tr.zw)*tileScale+vec2(0.,16.);\n"
    "    vec2 u=(a0[1].xy-a0[0].xy)*tileScale,v=(a0[2].xy-a0[0].xy)*tileScale;\n"
    "    mat2 axes=mat2(u,v);\n"
    "    float det=determinant(axes);\n"
    "    if(!(abs(det)>.0001))return;\n"
    "    vec2 bot=originalUV+min(vec2(0.),min(u,v)),top=originalUV+max(vec2(0.),max(u,v));\n"
    "    fromTile=inverse(axes);\n"
    "    mat2x3 proj=mat2x3(b-a,c-a)*fromTile;\n"
    "    mat2 metric=transpose(proj)*proj;\n"
    "    if(!(determinant(metric)>1.e-10))return;\n"
    "    vec2 focus=originalUV-inverse(metric)*(transpose(proj)*a);\n"
    "    float row=floor(focus.y)-24.+float(id/32);\n"
    "    if(row>top.y || row+1.<bot.y)return;\n"
    "    float phase=.5*mod(row,2.);\n"
    "    float col=floor(focus.x-phase)-16.+phase+float(id%32);\n"
    "    if(col>top.x || col+1.<bot.x)return;\n"
    "    vec2 origin=vec2(col,row);\n"
    "    vec3 w=tilePoint(origin+.5,0.).xyz;\n"
    "    vec3 reach=vec3(abs(fromTile[0].x+fromTile[0].y)+abs(fromTile[1].x+fromTile[1].y),\n"
    "        abs(fromTile[0].x)+abs(fromTile[1].x),abs(fromTile[0].y)+abs(fromTile[1].y))*.5;\n"
    "    if(any(lessThan(w+reach,vec3(-.0001))))return;\n"
    "    vec3 center=a*w.x+b*w.y+c*w.z;\n"
    "    vec2 radius=abs(origin+.5-focus)/vec2(15.,23.);\n"
    "    float fade=1.-smoothstep(.72,1.,max(radius.x,radius.y));\n"
    "    float h=courseRow.w*fade*(1.-smoothstep(7.,12.,length(center)));\n"
    "    if(h<.00008||center.z<-.5)return;\n"
    "    if(atomicAdd(mesh.count,0u)>=mesh.cap-60000u)return;\n"
    "    vec4 outerP[4],innerP[4];\n"
    "    for(int i=0;i<4;i++){\n"
    "        vec2 signXY=vec2(i==1||i==2?1.:-1.,i>=2?1.:-1.);\n"
    "        outerP[i]=tilePoint(origin+.5+signXY*(.5-cellScale*(.3/256.)),0.);\n"
    "        innerP[i]=tilePoint(origin+.5+signXY*(.5-cellScale*(1.25/256.)),h);\n"
    "    }\n"
    "    bool flip=det<0.;\n"
    "    facet(innerP[0],innerP[1],innerP[2],innerP[3],flip);\n"
    "    for(int i=0;i<4;i++){\n"
    "        int j=(i+1)&3;\n"
    "        facet(outerP[i],outerP[j],innerP[j],innerP[i],flip);\n"
    "    }\n"
    "}\n";

char *world_geometry(uint32_t outputs, int kind, int cutout, bool hasCB7) {
    bool harbor=cutout==WORLD_HARBOR;
    if(harbor){
        if(outputs!=15 || kind!=1)return NULL;
        cutout=WORLD_SOLID|6;
    }
    bool course=cutout==WORLD_COURSE;
    if(course){
        if(outputs!=15 || kind!=2)return NULL;
        cutout=-3;
    }
    bool paving=cutout==WORLD_PAVING;
    if(paving){
        if (outputs!=15 || kind!=2)return NULL;
        cutout=-5;
    }
    bool ridge=cutout==WORLD_RIDGE;
    if(ridge){
        if(outputs!=0x3d || kind!=2)return NULL;
        cutout=WORLD_SOLID|5;
    }
    bool path=cutout==WORLD_PATH;
    if(path){
        if(outputs!=63 || kind!=2)return NULL;
        cutout=-3;
    }
    int mode=cutout>0 ? cutout&~7 : 0;
    if (mode && (mode!=WORLD_THRESHOLD && mode!=WORLD_SOLID)) return NULL;
    if (mode && !(cutout&7)) return NULL;
    if (mode) cutout&=7;
    if (outputs > 0x1fff || kind < 0 || kind > 5 || (cutout < 0 && cutout != -3 && cutout != -5) || cutout > 6 ||
        (cutout && !(outputs & 1))) return NULL;
    char *s = calloc(1, 16384);
    if (!s) return NULL;
    int pos = snprintf(s, 16384,
        "#version 460\n"
        "#extension GL_EXT_buffer_reference2 : require\n"
        "#extension GL_EXT_buffer_reference_uvec2 : require\n"
        "%s\n"
        "layout(buffer_reference,std430,buffer_reference_align=16) buffer Index {uvec4 entry[];};\n"
        // An erased slot may precede a still-live displaced key. Search
        // through it before reusing it, or one triangle can be retained twice.
        "bool publishTriangle(Index table,uint mask,uint key,uint src){\n"
        "    const uint deleted=0xffffffffu;\n"
        "    uint hole=40u;\n"
        "    for(uint k=0u;k<40u;k++){\n"
        "        uint slot=(key+k*(k+1u)/2u)&mask;\n"
        "        uint old=hole==40u?atomicCompSwap(table.entry[slot].x,0u,key):atomicAdd(table.entry[slot].x,0u);\n"
        "        if(old==key||(old==0u&&hole==40u)){\n"
        "            atomicExchange(table.entry[slot].y,src);\n"
        "            return true;\n"
        "        }\n"
        "        if(old==0u)break;\n"
        "        if(old==deleted)hole=min(hole,k);\n"
        "    }\n"
        "    for(uint k=hole;k<40u;k++){\n"
        "        uint slot=(key+k*(k+1u)/2u)&mask;\n"
        "        uint old=atomicCompSwap(table.entry[slot].x,deleted,key);\n"
        "        if(old==0u)old=atomicCompSwap(table.entry[slot].x,0u,key);\n"
        "        if(old==deleted||old==0u||old==key){\n"
        "            atomicExchange(table.entry[slot].y,src);\n"
        "            return true;\n"
        "        }\n"
        "    }\n"
        "    return false;\n"
        "}\n"
        "layout(location=15) flat in uint objectKey[];\n"
        "layout(location=13) in vec4 world[]; layout(location=14) flat in uint enabled[];\n"
        "layout(set=0,binding=23,std430) buffer Mesh {uint count,cap,stats[14];uvec4 v[];} mesh;\n"
        "const int category=%d;\n", path ?
            "layout(triangles,invocations=31) in; layout(triangle_strip,max_vertices=31) out;" :
            (course||harbor) ? "layout(triangles) in; layout(triangle_strip,max_vertices=35) out;" :
            paving ? "layout(triangles,invocations=13) in; layout(triangle_strip,max_vertices=25) out;" :
            ridge ? "layout(triangles) in; layout(triangle_strip,max_vertices=12) out; layout(location=8) flat in mat3x4 project[]; layout(location=8) out vec4 ridgePoint;" :
            "layout(triangles) in; layout(triangle_strip,max_vertices=3) out;", kind);
    for (int i=0;i<13;i++) if (outputs & (1u<<i))
        pos+=snprintf(s+pos,16384-pos,"layout(location=%d) in vec4 a%d[]; layout(location=%d) out vec4 v%d;\n",i,i,i,i);
    if (cutout)
        pos+=snprintf(s+pos,16384-pos,
            "layout(set=1,binding=%d) uniform sampler2D leaf;\n%s",
            32 + (cutout<0 ? -cutout : (cutout-1)%3), (cutout<0 || cutout>3) ? "layout(set=1,binding=8,std140) uniform Leaf {uvec4 cb8[2];};\n" : "");
    if(harbor){
        if(pos<0 || (size_t)pos+sizeof path_capture+sizeof harbor_shader+4200>=16384){free(s);return NULL;}
        pos+=snprintf(s+pos,16384-pos,"%s%s",path_capture,harbor_shader);
    }
    if(course){
        if(pos<0 || (size_t)pos+sizeof path_capture+sizeof course_shader+5500>=16384){free(s);return NULL;}
        pos+=snprintf(s+pos,16384-pos,"%s%s",path_capture,course_shader);
    }
    if(paving){
        if(pos<0 || (size_t)pos+sizeof path_capture+sizeof paving_shader+5500>=16384){free(s);return NULL;}
        pos+=snprintf(s+pos,16384-pos,"%s%s",path_capture,paving_shader);
    }
    if(ridge && (pos<0 || (size_t)pos+sizeof ridge_patch+6000>=16384)){free(s);return NULL;}
    if(path){
        if(pos<0 || (size_t)pos+sizeof path_capture+sizeof relief+5500>=16384){free(s);return NULL;}
        pos+=snprintf(s+pos,16384-pos,"%s%s",path_capture,relief);
    }
    bool separateMask=kind==1 && mode==WORLD_SOLID &&
                      ((outputs==15 && cutout==6) || (outputs==31 && cutout==5));
    // Split coverage draws retain the guest depth pass cutoff in CB7[1].z.
    bool nativeThreshold=mode==WORLD_THRESHOLD || (separateMask && hasCB7);
    if (nativeThreshold)
        pos+=snprintf(s+pos,16384-pos,
            "layout(set=1,binding=7,std140) uniform Coverage {uvec4 cb7[2];};\n");
    pos+=snprintf(s+pos,16384-pos,
        "void capture(vec3 da,vec3 db,vec3 dc,vec2 center,uint face){\n"
        " if(enabled[0]==0u||mesh.stats[13]!=0u)return;\n"
        " vec3 p[3];for(int i=0;i<3;i++){\n"
        "  p[i]=world[i].xyz/world[i].w;\n"
        "  if(!all(lessThan(abs(p[i]),vec3(100000.))))return;\n"
        " }\n"
        " if(face!=0u){p[0]=da;p[1]=db;p[2]=dc;}\n"
        " vec3 n=cross(p[1]-p[0],p[2]-p[0]); if(dot(n,n)<1e-18)return;\n"
        " uint rgb=packUnorm4x8(vec4(.27,.26,.23,1)); uvec2 opacity=uvec2(~0u);\n"
        );
    // The two orientations of each small triangle share a square grid.
    // Reflect the upper triangles into the otherwise unused half of the mask.
    const char *transform=(cutout<0 || cutout>3) ? "uintBitsToFloat(cb8[1])" : "vec4(1,1,0,0)";
    if (cutout<0 || mode==WORLD_SOLID)
        pos+=snprintf(s+pos,16384-pos,
            " vec4 tr=%s;\n"
            " vec2 uv=((face==0u?(a0[0].xy+a0[1].xy+a0[2].xy)/3.:center)-tr.zw)*tr.xy;\n"
            " rgb=packUnorm4x8(vec4(textureLod(leaf,vec2(uv.x,1.-uv.y),3.).rgb,1.));\n",transform);
    if(separateMask)pos+=snprintf(s+pos,16384-pos," if(enabled[0]>=384u&&enabled[0]<=507u){\n");
    if (separateMask || (cutout>0 && mode!=WORLD_SOLID))
        pos+=snprintf(s+pos,16384-pos,
            " vec4 tr=%s; vec2 uv[3];\n"
            " for(int i=0;i<3;i++){uv[i]=(a0[i].xy-tr.zw)*tr.xy; if(category!=3)uv[i].y=1.-uv[i].y;}\n"
            " float threshold=%s; opacity=uvec2(0); vec3 alb=vec3(0); float samples=0.;\n"
            " for(int j=0;j<64;j++){\n"
            "  ivec2 ij=ivec2(j&7,j>>3); bool flip=ij.x+ij.y>=8;\n"
            "  vec2 b=(vec2(ij)+1./3.)/8.; if(flip)b=1.-b;\n"
            "  vec4 c=textureLod(leaf,uv[0]+b.x*(uv[1]-uv[0])+b.y*(uv[2]-uv[0]),0.);\n"
            "  if(c.a>=threshold){opacity[j>>5]|=1u<<(j&31);alb+=c.rgb;samples++;}\n"
            " }\n"
            " %s\n",
            transform,nativeThreshold ? "uintBitsToFloat(cb7[1].z)" : ".5",
            separateMask ? "if(samples>0.)rgb=packUnorm4x8(vec4(alb/samples,1.)); }" :
                      "if(samples==0.)return; rgb=packUnorm4x8(vec4(alb/samples,1.));");
    pos+=snprintf(s+pos,16384-pos,
        " uint idx;\n"
        " if(category==4){\n"
        "  uint water=atomicAdd(mesh.stats[4],1u);if(water>=mesh.stats[10])return;\n"
        "  idx=mesh.cap+mesh.stats[10]+water;rgb=packUnorm4x8(vec4(.06,.18,.22,.07));\n"
        " }else{\n"
        "  idx=atomicAdd(mesh.count,1u);atomicAdd(mesh.stats[category==5?1:category],1u);\n"
        "  if(category==5)atomicAdd(mesh.stats[5],1u);\n"
        "  if(enabled[0]==4u||enabled[0]==5u)atomicAdd(mesh.stats[6],1u);\n"
        "  if(idx>=mesh.cap)return;\n"
        "  if(category!=3&&objectKey[0]!=0u&&mesh.stats[12]!=0u){\n"
        "   Index table=Index(uvec2(mesh.stats[8],mesh.stats[9]));\n"
        "   uvec3 cell=uvec3(ivec3(floor((p[0]+p[1]+p[2])/12.)));\n"
        "   uint key=objectKey[0]^(face*0x85ebca6bu)^(uint(gl_PrimitiveIDIn)*0x9e3779b9u)^(cell.x*73856093u)^(cell.y*19349663u)^(cell.z*83492791u);\n"
        "   key^=key>>16;key*=0x7feb352du;key^=key>>15;key*=0x846ca68bu;key^=key>>16;key=clamp(key,1u,0xfffffffeu);\n"
        "   if(!publishTriangle(table,mesh.stats[12],key,idx+1u))atomicAdd(mesh.stats[7],1u);\n"
        "  }\n"
        " }\n"
        " if((enabled[0]==4u||enabled[0]==5u)&&(rgb>>24)==255u)rgb=(rgb&0xffffffu)|((256u-enabled[0])<<24);\n"
        " if(enabled[0]==8u&&(rgb>>24)==255u)rgb=(rgb&0xffffffu)|0x7f000000u;\n"
        // Foliage and opaque props share programs. Require actual holes in
        // the cutout mask before treating a foliage triangle as a sheet.
        " bool sheet=category==5||(category==1&&any(notEqual(opacity,uvec2(~0u))));\n"
        " if(sheet&&enabled[0]>=384u&&enabled[0]<=506u)rgb=(rgb&0xffffffu)|(enabled[0]<<24);\n"
        " if(category==3)rgb=(rgb&0xffffffu)|0xfd000000u;\n"
        // A draw includes the stand, the bulb, two shells and trim.
        // Match only the outer fabric by its edge height. A zero-emission
        // opaque payload stays non-luminous until the night resolve.
        " if(enabled[0]==6u||enabled[0]==7u){\n"
        "  float dy=max(p[0].y,max(p[1].y,p[2].y))-min(p[0].y,min(p[1].y,p[2].y));\n"
        "  if(abs(dy-(enabled[0]==6u?.24855:.4194))<.001){\n"
        "   rgb=(rgb&0xffffffu)|0xfe000000u;opacity=uvec2(0,enabled[0]);\n"
        "  }\n"
        " }\n"
        " mesh.v[3*idx]=uvec4(floatBitsToUint(p[0]),rgb);\n"
        " mesh.v[3*idx+1]=uvec4(floatBitsToUint(p[1]),opacity.x);\n"
        " mesh.v[3*idx+2]=uvec4(floatBitsToUint(p[2]),opacity.y);\n"
        "}\n"
        "%s\n"
        "void main(){%scapture(vec3(0),vec3(0),vec3(0),vec2(0),0u);if(enabled[0]==3u)return;for(int i=0;i<3;i++){gl_Position=gl_in[i].gl_Position;\n",
        ridge ? ridge_patch : "",
        ridge ? "if(enabled[0]>512u && ridgePatch())return;" : paving ? "if(gl_InvocationID!=0){pavingStrip();return;}" : (course||harbor) ? "if(enabled[0]>=16777216u){courseStrip();return;}" : path ? "if(gl_InvocationID!=0){stonePatch();return;}" : "");
    for (int i=0;i<13;i++) if (outputs & (1u<<i))
        pos+=snprintf(s+pos,16384-pos,"v%d=a%d[i];\n",i,i);
    if(ridge)pos+=snprintf(s+pos,16384-pos,"ridgePoint=enabled[0]>512u && abs(world[i].w)>1e-6 ? vec4(world[i].xyz/world[i].w,.01*float(enabled[0]&127u)) : vec4(0);\n");
    if(path)pos+=snprintf(s+pos,16384-pos,"pathActive=rayRow.y-1.;\n");
    strcpy(s+pos,"EmitVertex();}EndPrimitive();}\n");
    return s;
}

// Local light volumes export their clip coordinates at v0, the light
// center at v1 and read scene depth from t0. Preserve the game's BRDF,
// spot cone and attenuation. Only multiply its RGB by light visibility.
char *world_point(const char *source) {
    if (!source || strncmp(source,"#version",8) || !strstr(source,"vec4 rscale[65]") ||
        !strstr(source,"in vec4 v0;") || !strstr(source,"in vec4 v1;") ||
        !strstr(source,"cb5[15]") || !strstr(source,"uniform sampler2D t0;") ||
        !strstr(source,"out vec4 c0;")) return NULL;
    static const char tail[] =
        "#define WORLD_MESH floatBitsToUint(rscale[3].zw)\n"
        "#define WORLD_SCENE floatBitsToUint(rscale[3].xy)\n"
        WORLD_QUERY
        "void main(){\n"
        "    if(rscale[4].x>0.)discard;\n"
        "    shellOriginal();\n"
        "    if(all(equal(floatBitsToUint(rscale[3].xy),uvec2(0)))||dot(c0.rgb,c0.rgb)<1e-10)return;\n"
        "    mat4 invVP=mat4(uintBitsToFloat(cb5[12]),uintBitsToFloat(cb5[13]),uintBitsToFloat(cb5[14]),uintBitsToFloat(cb5[15]));\n"
        "    float z=texelFetch(t0,clamp(ivec2(gl_FragCoord.xy),ivec2(0),textureSize(t0,0)-1),0).r;\n"
        "    vec4 h=invVP*vec4(v0.xy/v0.w,z,1.);\n"
        "    if(z<=0.||abs(h.w)<1e-6)return;\n"
        "    vec3 P=h.xyz/h.w;\n"
        "    vec3 delta=v1.xyz-P;\n"
        "    float dist=length(delta);\n"
        "    if(!(dist>.04))return;\n"
        "    vec3 L=delta/dist;\n"
        "    vec3 T=normalize(cross(L,abs(L.y)<.98?vec3(0,1,0):vec3(1,0,0)));\n"
        "    vec3 B=cross(L,T);\n"
        "    float phase=6.283185*fract(52.982*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));\n"
        "    float sum=0.;\n"
        "    for(int s=0;s<4;s++){\n"
        "        float theta=phase+float(s)*2.39996323;\n"
        "        vec3 D=normalize(delta+min(.045,.03*dist)*sqrt((float(s)+.5)*.25)*(cos(theta)*T+sin(theta)*B));\n"
        "        uint i;float d,visibility;\n"
        "        trace(P+.008*L,D,dist-.018,true,i,d,visibility);\n"
        "        sum+=visibility;\n"
        "    }\n"
        "    c0.rgb*=sum*.25;\n"
        "}\n";
    static const char ext[] =
        "#extension GL_EXT_ray_query : require\n"
        "#extension GL_EXT_buffer_reference2 : require\n"
        "#extension GL_EXT_buffer_reference_uvec2 : require\n";
    char *result=shell_wrap(source,tail);
    if (!result) return NULL;
    char *line=strchr(result,'\n');
    if (!line) { free(result); return NULL; }
    size_t off=(size_t)(line+1-result);
    char *full=malloc(strlen(result)+sizeof ext);
    if (full) {
        memcpy(full,result,off);
        strcpy(full+off,ext);
        strcat(full,result+off);
    }
    free(result);
    return full;
}

char *world_rain(const char *source) {
    if (!source || !strstr(source, "out vec4 c0;") || !strstr(source, "uniform sampler2D t3;") ||
        strstr(source, "dropCoverage") || !strstr(source, "c0[3] = as_f(r3);")) return NULL;
    const char *end = strrchr(source, '}');
    if (!end || end < strstr(source, "c0[3] = as_f(r3);")) return NULL;
    // Keep particle coverage, depth fade, motion and tint. The color attachment
    // uses SRC_ALPHA, so attenuate coverage only once. Preserve the bright core.
    static const char tail[] =
        "  float dropCoverage = clamp(c0.a, 0., 1.);\n"
        "  c0.a = dropCoverage * mix(.18, .46, smoothstep(.1, .95, dropCoverage));\n"
        "}\n";
    size_t n = (size_t)(end - source);
    char *result = malloc(n + sizeof tail);
    if (!result) return NULL;
    memcpy(result, source, n);
    memcpy(result + n, tail, sizeof tail);
    return result;
}

// The 16-texture lighting variant evaluates cascades inline. Its t7 is
// depth, not visibility. Only for the matched program, replace that block
// with a read from t8 and take its normal no-cascade continuation. The
// extra scale row is zero unless the draw actually bound a new mask.
// The forward window shader runs after opaque lighting and exposure.
// Keep the original coverage. A coated pane can pass underlying light.
// The two scalar shading inputs in slots 5/6 are rebound to the meter and
// sky on matching draws. Neither contributes to the material alpha.
char *world_glass(const char *source) {
    if (!source || strncmp(source,"#version 460\n",13) ||
        !strstr(source,"uniform sampler2D t5;") || !strstr(source,"uniform sampler2D t6;") ||
        !strstr(source,"uniform samplerCube t10;") || !strstr(source,"vec4 rscale[65]") ||
        strstr(source,"rscale[12]") || strstr(source,"discard")) return NULL;
    const char *entry=strstr(source,"void main() {");
    const char *alpha=strstr(source,"c0[3] = as_f(r3);");
    if (!entry || !alpha || alpha<entry || strstr(alpha+1,"c0[3] =")) return NULL;
    alpha+=strlen("c0[3] = as_f(r3);");
    static const char ext[] =
        "#extension GL_EXT_ray_query : require\n"
        "#extension GL_EXT_buffer_reference2 : require\n"
        "#extension GL_EXT_buffer_reference_uvec2 : require\n";
    static const char helper[] =
        "#define WORLD_MESH floatBitsToUint(rscale[19].zw)\n"
        "#define WORLD_SCENE floatBitsToUint(vec2(rscale[16].w,rscale[17].w))\n"
        WORLD_QUERY
        "#define scattered t6\n"
        WORLD_SKY_GLSL
        WORLD_CLOUD_DENSITY
        WORLD_CLOUD_VIEW
        "#undef scattered\n"
            "// Straight-alpha output. With layer coverage A and transmittance T,\n"
            "// reflect A*F and pass 1-A+A*(1-F)*T of the color behind the pane.\n"
            "vec4 glassLayer(vec3 incident,float F,float coverage,float transmission){\n"
            "    float opacity=1.-(1.-F)*transmission;\n"
            "    return vec4(incident*(F/max(opacity,1e-6)),coverage*opacity);\n"
            "}\n"
            "vec4 glassMirror(float coverage){\n"
            "    vec2 uv=gl_FragCoord.xy/rscale[20].xy;\n"
            "    mat4 relativeVP=mat4(rscale[12],rscale[13],rscale[14],rscale[15]);\n"
            "    vec4 h=relativeVP*vec4((uv*2.-1.)*vec2(1.,-1.),gl_FragCoord.z,1.);\n"
            "    vec3 localPos=h.xyz/h.w;\n"
            "    vec3 n=cross(dFdx(localPos),dFdy(localPos));\n"
            "    if(!(dot(n,n)>1e-20))return vec4(0);\n"
            "    n=normalize(n);\n"
            "    vec3 V=normalize(-localPos);\n"
            "    vec3 P=localPos+rscale[16].xyz;\n"
            "    if(dot(V,n)<0.)n=-n;\n"
            "    vec3 L=normalize(rscale[17].xyz),D=reflect(-V,n);\n"
            "    float F=.04+.96*pow(1.-clamp(dot(V,n),0.,1.),5.);\n"
            "    float gain=rscale[20].z>0.?exp2(texelFetch(t5,ivec2(0),0).r):1.;\n"
            "    uint i;float dist,vis;\n"
            "    vec3 origin=(localPos+.008*n)+rscale[16].xyz;\n"
            "    vec3 radiance=vec3(0);\n"
            "    vec3 audit=vec3(0,0,1);\n"
            "    if(!trace(origin,D,3000.,false,i,dist,vis)){\n"
            "        if(D.y>=0.)radiance=airLight(D,L);\n"
            "        float radius=rscale[19].x;\n"
            "        if(dot(D,L)>1.-.5*radius*radius)radiance+=rscale[18].rgb/(3.14159265*radius*radius);\n"
            "        radiance=cloudSky(P,D,L,rscale[18].rgb,radiance,rscale[21].zw,16);\n"
            "    }else{\n"
            "        Mesh mesh=Mesh(WORLD_MESH);\n"
            "        vec3 a=uintBitsToFloat(mesh.v[i].xyz);\n"
            "        vec3 N=normalize(cross(uintBitsToFloat(mesh.v[i+1].xyz)-a,uintBitsToFloat(mesh.v[i+2].xyz)-a));\n"
            "        if(dot(N,D)>0.)N=-N;\n"
            "        if(rscale[20].w>0.&&(mesh.v[i].w>>24)==254u&&(mesh.v[i+2].w&0x800000u)==0u){\n"
            "            uint g=hitGlow(mesh,i,floatBitsToUint(rscale[21].xy));\n"
            "            radiance=vec3(g&63u,(g>>6)&63u,(g>>12)&63u)*(exp2(float(g>>18)-32.)/63.);\n"
            "        }\n"
            "        audit=vec3(1,0,0);\n"
            "        vec3 pt=origin+D*dist+.008*N;\n"
            "        vec3 rho=unpackUnorm4x8(mesh.v[i].w).rgb;\n"
            "        float nl=dot(N,L);\n"
            "        if(nl>0.)radiance+=rho*rscale[18].rgb*\n"
            "            (nl*sunlit(pt,L)*cloudShadow(pt,L,rscale[21].zw)/3.14159265);\n"
            "        // Match the projected sky contribution on reflected water hits.\n"
            "        if(rscale[22].y>0.&&N.y>-.999){\n"
            "            vec3 wi=normalize(N+vec3(0,1,0));\n"
            "            float w=.5*(1.+N.y)*sunlit(pt,wi);\n"
            "            if(w>0.){\n"
            "                vec3 bounce=rho*w*cloudSky(pt,wi,L,rscale[18].rgb,airLight(wi,L),rscale[21].zw,8);\n"
            "                radiance+=bounce;\n"
            "                if(any(greaterThan(bounce,vec3(0))))audit=vec3(0,1,0);\n"
            "            }\n"
            "        }\n"
            "        float fog=reflectedHaze(localPos,D,dist);\n"
            "        if(fog>0.)radiance=mix(radiance,airHorizon(D,L),fog);\n"
            "    }\n"
            "    if(rscale[22].z>0.)return vec4(audit,1);\n"
            "    return glassLayer(radiance*gain,F,coverage,rscale[22].x);\n"
            "}\n";
    static const char finish[] =
        "\n  if(rscale[20].x>0.) c0=glassMirror(c0.a);\n";
    size_t len=strlen(source)+sizeof ext+sizeof helper+sizeof finish;
    char *result=malloc(len);
    if (!result) return NULL;
    snprintf(result,len,"%.13s%s%.*s%s%.*s%s%s",source,ext,(int)(entry-source-13),source+13,
             helper,(int)(alpha-entry),entry,finish,alpha);
    return result;
}

// Only attenuate the normal-indexed diffuse cube. The adjacent roughness-
// dependent reflection probe and all direct lighting remain untouched.
char *world_diffuse_probe(const char *source, bool inline_sun) {
    const char *lookup = inline_sun ? "vec4 t = textureLod(t13," : "vec4 t = textureLod(t9,";
    const char *decl = inline_sun ? "uniform samplerCube t13;" : "uniform samplerCube t9;";
    if (!source || !strstr(source,decl) || !strstr(source,"vec4 rscale[65]")) return NULL;
    const char *begin = strstr(source,lookup);
    if (!begin || strstr(begin+1,lookup)) return NULL;
    const char *end = strchr(begin,';');
    if (!end || end-begin>160 || !strstr(begin,", 0.0f);") || strstr(begin,", 0.0f);")+7!=end) return NULL;
    static const char code[] = " t.rgb *= 1.0-rscale[17].y;";
    // Keep the stencil rejection and the original background. The later
    // path pass owns every depth receiver and preserves alpha.
    static const char bypass[] =
        "if(rscale[17].z>0. && texelFetch(t2,ivec2(gl_FragCoord.xy),0).r>0.){c0=vec4(0,0,0,1);return;}\n";
    const char *entry=strstr(source,"{ vec4 t = texelFetch(t1,");
    char *result=malloc(strlen(source)+sizeof code+sizeof bypass);
    if (!result) return NULL;
    size_t n=(size_t)(end+1-source);
    memcpy(result,source,n);
    memcpy(result+n,code,sizeof code-1);
    strcpy(result+n+sizeof code-1,end+1);
    if (entry && entry<begin && strstr(source,"uniform sampler2D t2;") && strstr(source,"out vec4 c0;")) {
        char *pos=result+(entry-source);
        memmove(pos+sizeof bypass-1,pos,strlen(pos)+1);
        memcpy(pos,bypass,sizeof bypass-1);
    }
    return result;
}

char *world_inline_sun(const char *source) {
    const char *entry = "if (!p6) {\n    tgt = 6768u;";
    if (!source || !strstr(source,"vec4 rscale[65]") || !strstr(source,"uniform sampler2D t8;") ||
        !strstr(source,"uniform sampler2D t2;") || !strstr(source,"uniform sampler2DArray t9;") ||
        !strstr(source,"r34 = 0x3f800000u;") || !strstr(source,"if (tgt == 6768u)")) return NULL;
    const char *pos = strstr(source,entry);
    if (!pos || strstr(pos+1,entry)) return NULL;
    static const char branch[] =
        "if(rscale[17].x>0.){\n"
        "  vec2 uv=gl_FragCoord.xy/vec2(textureSize(t2,0));\n"
        "  r34=floatBitsToUint(textureLod(t8,uv,0.).r);\n"
        "  tgt=6768u;\n"
        "}else ";
    char *result=malloc(strlen(source)+sizeof branch);
    if (!result) return NULL;
    memcpy(result,source,pos-source);
    strcpy(result+(pos-source),branch);
    strcat(result,pos);
    return result;
}

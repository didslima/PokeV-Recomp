#pragma once

// Screen-visible illustration layers. The raw ray, guide and history buffers remain linear and untouched.

#define PAINT_INPUT_GLSL \
    "#extension GL_EXT_ray_query : require\n" \
    "#extension GL_EXT_buffer_reference2 : require\n" \
    "#extension GL_EXT_buffer_reference_uvec2 : require\n" \
    "layout(binding=0) uniform sampler2D hdr;\n" \
    "layout(binding=1) uniform sampler2D depthNow;\n" \
    "layout(binding=2) uniform sampler2D depthBefore;\n" \
    "layout(binding=3) uniform sampler2D profile;\n" \
    "layout(binding=4) uniform sampler2D blocks;\n" \
    "layout(binding=5) uniform usampler2D lateTags;\n" \
    "layout(binding=6) uniform sampler2D pigments;\n" \
    "layout(binding=7) uniform sampler2D stoneMap;\n" \
    "layout(binding=8) uniform sampler2D earthMap;\n" \
    "layout(binding=9) uniform sampler2D grassMap;\n" \
    "layout(push_constant) uniform Params {\n" \
    "    mat4 relative;\n" \
    "    vec4 eye;\n" \
    "    uvec2 scene;float time;float night;\n" \
    "    uvec2 mesh;float waterMix;float rock;\n" \
    "    vec4 options;\n" \
    "} pc;\n" \
    "#define WORLD_MESH pc.mesh\n" \
    "#define WORLD_SCENE pc.scene\n" \
    "#define WORLD_IGNORE_WATER\n"

#define PAINT_BLOCK_GLSL \
    "layout(binding=0) uniform sampler2D profile;\n" \
    "layout(binding=1) uniform sampler2D depth;\n" \
    "layout(binding=2) uniform sampler2D hdr;\n" \
    "layout(binding=3) uniform sampler2D depthNow;\n" \
    "layout(location=0) out vec4 result;\n" \
    "\n" \
    "void main(){\n" \
    "    ivec2 start=ivec2(gl_FragCoord.xy)*4;\n" \
    "    ivec2 size=textureSize(profile,0);\n" \
    "    // Keep moments premultiplied by rock coverage through the linear\n" \
    "    // filter. A thin branch or the sky cannot tint the shadow beside it.\n" \
    "    vec4 sum=vec4(0);\n" \
    "    for(int y=0;y<4;y++)for(int x=0;x<4;x++){\n" \
    "        ivec2 p=start+ivec2(x,y);\n" \
    "        if(any(greaterThanEqual(p,size)))continue;\n" \
    "        vec4 m=texelFetch(profile,p,0);\n" \
    "        if(abs(m.r-.25)>.02)continue;\n" \
    "        float z=texelFetch(depth,p,0).r;\n" \
    "        // Filter lit rock only. Reject forward water and bright FX\n" \
    "        // before gathering the broad value of the face.\n" \
    "        if(abs(texelFetch(depthNow,p,0).r-z)>max(.000001,z*.0001))continue;\n" \
    "        float y=dot(texelFetch(hdr,p,0).rgb,vec3(.2126,.7152,.0722));\n" \
    "        if(y<=.015625||y>1.55)continue;\n" \
    "        // The visibility-weighted triangle cosine is stable across normal-map grain.\n" \
    "        sum+=vec4(m.a,sqrt(y),1.,log2(max(z,1.e-7)));\n" \
    "    }\n" \
    "    result=sum*(1./16.);\n" \
    "}\n"

#define PAINT_PIGMENT_GLSL \
    "layout(binding=0) uniform sampler2D dep;\n" \
    "layout(binding=1) uniform sampler2D normals;\n" \
    "layout(binding=2) uniform sampler2D base;\n" \
    "layout(push_constant) uniform Params {mat4 relative;vec4 eye;vec4 sun;vec4 power;vec4 options;} pc;\n" \
    "layout(location=0) out vec4 result;\n" \
    "\n" \
    "void main(){\n" \
    "    ivec2 p=ivec2(gl_FragCoord.xy);\n" \
    "    vec3 a=texelFetch(base,p,0).rgb;\n" \
    "    vec2 uv=gl_FragCoord.xy/vec2(textureSize(dep,0));\n" \
    "    float z=texelFetch(dep,p,0).r;\n" \
    "    vec4 h=pc.relative*vec4((uv*2.-1.)*vec2(1,-1),z,1.);\n" \
    "    uvec3 b=uvec3(round(texelFetch(normals,p,0).rgb*255.));\n" \
    "    vec3 n=normalOf(vec2(b.x*16u+(b.y>>4),(b.y&15u)*256u+b.z)*(2./4095.)-1.);\n" \
    "    result=vec4(sqrt(clamp(a,vec3(0),vec3(1))),abs(dot(n,normalize(h.xyz))));\n" \
    "}\n"

#define PAINT_PROFILE_GLSL \
    "layout(binding=0) uniform sampler2D dep;\n" \
    "layout(binding=1) uniform sampler2D normals;\n" \
    "layout(binding=2) uniform sampler2D base;\n" \
    "layout(binding=3) uniform usampler2D tags;\n" \
    "layout(binding=4) uniform sampler2D material;\n" \
    "layout(binding=5) uniform sampler2D visibility;\n" \
    "layout(binding=6) uniform sampler2D accents;\n" \
    "layout(push_constant) uniform Params {mat4 invVP;vec4 eye;vec4 sun;vec4 power;vec4 options;} pc;\n" \
    "layout(location=0) out vec4 result;\n" \
    "\n" \
    "void main(){\n" \
    "    ivec2 p=ivec2(gl_FragCoord.xy), size=textureSize(dep,0);\n" \
    "    result=vec4(0);\n" \
    "    // Separate the broad triangle normal from the painted material's\n" \
    "    // normal map. Derivatives have to precede divergent early returns.\n" \
    "    vec2 uv=gl_FragCoord.xy/vec2(size);\n" \
    "    float z=texelFetch(dep,p,0).r;\n" \
    "    vec4 h=pc.invVP*vec4((uv*2.-1.)*vec2(1,-1),z,1.);\n" \
    "    vec3 dp=h.xyz/max(1.e-7,h.w);\n" \
    "    vec3 g=cross(dFdx(dp),dFdy(dp));\n" \
    "    if(z<=0.)return;\n" \
    "    if(dot(g,dp)>0.)g=-g;\n" \
    "    g/=max(length(g),1.e-10);\n" \
    "    uint tag=texelFetch(tags,p,0).r;\n" \
    "    vec4 a=texelFetch(base,p,0);\n" \
    "    float metal=texelFetch(material,p,0).g;\n" \
    "    vec4 nr=texelFetch(normals,p,0);\n" \
    "    uvec3 b=uvec3(round(nr.rgb*255.));\n" \
    "    vec3 n=normalOf(vec2(b.x*16u+(b.y>>4),(b.y&15u)*256u+b.z)*(2./4095.)-1.);\n" \
    "    float vis=textureLod(visibility,uv,0.).r;\n" \
    "    float key=clamp(dot(n,pc.sun.xyz)*vis,0.,1.);\n" \
    "    // The tags are shared by many meshes. Use separate actor tags and\n" \
    "    // avoid painting over smooth dielectric, metal and eye highlights.\n" \
    "    // Separate saturated luminous markings from eye highlights even\n" \
    "    // when both share stencil 6 and black base color. Use the authored\n" \
    "    // auxiliary texture, independent of PT exposure or weather.\n" \
    "    if(tag==6u && pc.options.w>0. && max(a.r,max(a.g,a.b))<.065){\n" \
    "        vec3 e=texelFetch(accents,p,0).rgb;\n" \
    "        float high=max(e.r,max(e.g,e.b)),low=min(e.r,min(e.g,e.b));\n" \
    "        if(high>.16 && low<high*.52)result=vec4(1.,0.,0.,0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if(metal>.12||a.a<.32)return;\n" \
    "    float kind=0.;\n" \
    "    if(tag==4u||tag==21u||tag==22u||tag==31u){\n" \
    "        kind=tag==21u?7.:6.;\n" \
    "    }else if(tag==1u||tag==0u){\n" \
    "        kind=1.;\n" \
    "        bool turf=a.g>max(a.r*1.04,a.b*1.16)&&a.g>.012;\n" \
    "        bool dirt=a.r>a.g*1.08&&a.g>a.b*1.12;\n" \
    "        if(round(nr.a*255.)==253.||round(nr.a*255.)==252.)kind=5.;\n" \
    "        else if(tag==1u&&round(nr.a*255.)==254.&&!turf&&(!dirt||abs(g.y)<.89))kind=2.;\n" \
    "        // Glossy fronds can share a solid draw with the palm trunk.\n" \
    "        // Match yellow-green pigment on glossy tag 1 dielectric draws. Keep\n" \
    "        // the roughness, pale mint paving, bark and neutral stone.\n" \
    "        else if(tag==1u&&turf&&a.g>.045&&a.b<.135*a.g&&a.r<.96*a.g&&a.a<=.56)kind=5.;\n" \
    "        else if(turf&&a.a>.56)kind=a.a>.985?3.:5.;\n" \
    "        else if(a.a>.985&&dirt)kind=4.;\n" \
    "    }\n" \
    "    // R material group, G perceptual reflectance, B visible direct\n" \
    "    // cosine, A geometric cosine on scenery or unshadowed facing on actors.\n" \
    "    float shape=kind>=6.?clamp(.5+.5*dot(n,pc.sun.xyz),0.,1.):clamp(dot(g,pc.sun.xyz)*vis,0.,1.);\n" \
    "    result=vec4(kind/8.,sqrt(dot(a.rgb,vec3(.2126,.7152,.0722))),key,shape);\n" \
    "}\n"

#define PAINT_WORLD_GLSL \
    "layout(location=0) out vec4 result;\n" \
    "const vec3 luma=vec3(.2126,.7152,.0722);\n" \
    "float sat(float v){return clamp(v,0.,1.);}\n" \
    "float luminance(vec3 c){return dot(c,luma);}\n" \
    "\n" \
    "// Keep cell corners identical when approached from either side. An\n" \
    "// all-float scramble can magnify FMA rounding into visible tile seams.\n" \
    "float hash2(vec2 cell){\n" \
    "    uvec2 v=uvec2(ivec2(cell))*1664525u+1013904223u;\n" \
    "    v.x+=v.y*1664525u;\n" \
    "    v.y+=v.x*1664525u;\n" \
    "    v^=v>>16u;\n" \
    "    v.x+=v.y*1664525u;\n" \
    "    return float(v.x>>8u)*(1./16777216.);\n" \
    "}\n" \
    "float wash(vec2 p){\n" \
    "    vec2 i=floor(p),f=fract(p);\n" \
    "    f=f*f*(3.-2.*f);\n" \
    "    return mix(mix(hash2(i),hash2(i+vec2(1,0)),f.x),\n" \
    "               mix(hash2(i+vec2(0,1)),hash2(i+1.),f.x),f.y);\n" \
    "}\n" \
    "\n" \
    "// A negative sentinel carries field strength and subpixel offsets only on\n" \
    "// the surface relief path. The default field value passes through untouched.\n" \
    "float fieldStrength(){\n" \
    "    return pc.options.y<=-4096.?floor(-pc.options.y/4096.-1.)/512.:pc.options.y;\n" \
    "}\n" \
    "vec2 groundOffset(){\n" \
    "    vec2 v=mod(floor(-pc.options.y/vec2(1.,64.)),64.);\n" \
    "    return (v-32.)/64.;\n" \
    "}\n" \
    "// An overlapping pile of curved blades. Project each blade's rise and\n" \
    "// lean back to the support through the eye ray. Cross-stroke filtering\n" \
    "// uses the projected pixel footprint; no change to traced depth.\n" \
    "vec3 napField(vec2 ground,vec3 look,float cosView,vec2 flow,float spacing,vec2 px,vec2 py){\n" \
    "    vec2 g=ground/spacing;\n" \
    "    vec2 lift=-look.xz*(.342/max(cosView,.20));\n" \
    "    vec2 grid=g-.5*(.74*flow+lift);\n" \
    "    vec2 home=floor(grid);\n" \
    "    vec3 profile=vec3(0.);\n" \
    "    for(int j=0;j<9;j++){\n" \
    "        vec2 cell=home+vec2(j%3-1,j/3-1);\n" \
    "        vec2 delta=grid-cell-.5;\n" \
    "        float fade=1.-smoothstep(1.25,1.5,max(abs(delta.x),abs(delta.y)));\n" \
    "        vec3 rnd=vec3(hash2(cell+5.),hash2(cell-47.),hash2(cell+123.));\n" \
    "        vec2 start=cell+.19+.62*rnd.xy;\n" \
    "        vec2 height=lift*(.72+.54*rnd.x);\n" \
    "        vec2 arm=flow*(.57+.32*rnd.z)+height;\n" \
    "        float len=max(.14,length(arm));\n" \
    "        vec2 a=arm/len, side=vec2(-a.y,a.x);\n" \
    "        vec2 rel=g-start;\n" \
    "        float u=dot(rel,a)/len;\n" \
    "        float w=dot(rel,side);\n" \
    "        if(u<-.50||u>1.5||abs(w)>.83)continue;\n" \
    "        float aa=clamp(.65*length(vec2(dot(side,px),dot(side,py)))/spacing,.012,.34);\n" \
    "        float group=fract(5.15*rnd.x+1.6*rnd.y);\n" \
    "        float arch=clamp(dot(side,height)*.21,-.205,.205);\n" \
    "        float bend=arch+.054*(rnd.z-.5);\n" \
    "        for(int i=0;i<4;i++){\n" \
    "            float s=float(i)-1.5;\n" \
    "            vec3 seed=fract((rnd.zxy+.8*group)*vec3(5.38,4.76,3.98)+s*vec3(.382,.565,.716));\n" \
    "            float t=(u-.5+(seed.x-.5)*.49)*(.86+.49*seed.y)+.5;\n" \
    "            float bell=max(0.,4.*t*(1.-t));\n" \
    "            float across=w-bell*(bend+.12*(seed.z-.5))-.195*s+.105*(seed.y-.5);\n" \
    "            across-=t*(.22*(seed.y-.5)+.028*s);\n" \
    "            float width=(.061+.041*seed.y)*(.24+.76*bell)*(1.36-.78*t);\n" \
    "            float mask=smoothstep(.00,.38,bell)*fade;\n" \
    "            float strand=(1.-smoothstep(width-aa,width+aa,abs(across)))*min(1.,width/aa)*mask;\n" \
    "            float fold=smoothstep(-aa-.02,aa+.02,across+.025);\n" \
    "            float head=smoothstep(.07,.59,t);\n" \
    "            float tint=(.77+.34*group)*(.52+.70*seed.z);\n" \
    "            // Soft bright ridge and a partly occluded lower half. Overlapping\n" \
    "            // strokes share a single shadow value to keep the surface matte.\n" \
    "            float highlight=strand*(.11+.95*head)*(.49+.51*fold)*tint;\n" \
    "            float shade=strand*(1.-head)*.46+mask*(1.-smoothstep(.064,.171+aa,abs(across+.084)))*.24;\n" \
    "            profile=max(profile,vec3(highlight,shade,strand));\n" \
    "        }\n" \
    "    }\n" \
    "    return profile;\n" \
    "}\n" \
    "// Irregular, gently leaning column boundaries. A long face can keep\n" \
    "// one uninterrupted value even when its original albedo has many flecks.\n" \
    "vec3 fold(vec3 p,float footprint){\n" \
    "    vec2 warp=vec2(wash(p.xz*.011+p.y*.021),wash(p.zx*.022-p.y*.014));\n" \
    "    vec2 q=(p.xz+warp*7.+p.y*vec2(.16,.095))/22.;\n" \
    "    vec2 cell=floor(q),f=fract(q);\n" \
    "    float first=10.,second=10.,id=0.,next=0.;\n" \
    "    for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){\n" \
    "        vec2 o=vec2(x,y);\n" \
    "        vec2 h=vec2(hash2(cell+o),hash2(cell+o+41.));\n" \
    "        vec2 delta=o+.17+.66*h-f;\n" \
    "        float d=dot(delta,delta);\n" \
    "        if(d<first){second=first;next=id;first=d;id=h.x;}\n" \
    "        else if(d<second){second=d;next=h.x;}\n" \
    "    }\n" \
    "    // A stroke belongs to the unordered pair of faces so its pressure,\n" \
    "    // height and width agree on either side. Taper the width and opacity.\n" \
    "    float gap=.5*(second-first);\n" \
    "    float seed=hash2(floor(vec2(min(id,next),max(id,next))*217.));\n" \
    "    float span=fract(p.y/(29.+seed*25.)+seed*4.);\n" \
    "    float pressure=smoothstep(.03,.46,span)*(1.-smoothstep(.59,.83,span));\n" \
    "    float taper=pressure*smoothstep(.25,.55,seed);\n" \
    "    float aa=clamp(footprint/22.,.001,.13);\n" \
    "    float width=mix(.004,.012,seed)*taper;\n" \
    "    float cut=(1.-smoothstep(max(0.,width-aa*.74),width+aa*1.1,gap))*min(1.,width*1.6/aa)*taper;\n" \
    "    float plane=mix(.5*(id+next),id,smoothstep(0.,aa*1.55,gap))-.5;\n" \
    "    float lip=(1.-smoothstep(0.,.11+seed*.13,gap))*plane*pressure;\n" \
    "    return vec3(plane,cut,lip)*(1.-smoothstep(.8,2.7,footprint));\n" \
    "}\n" \
    "\n" \
    "// Opaque brush dabs follow the ground plane. Derive a streak direction\n" \
    "// per cell and taper both ends, with a different scale for bare sand.\n" \
    "float brushPatch(vec2 p,float width,float footprint){\n" \
    "    // Stagger the strokes in two axes. Keep the taper asymmetric so the\n" \
    "    // pair reads as a brush drag instead of repeated leaves on the path.\n" \
    "    vec2 grid=p/width;\n" \
    "    grid+=vec2(.34*wash(.53*grid),.42*wash(.77*grid.yx+43.1));\n" \
    "    vec2 id=floor(grid);\n" \
    "    vec2 offset=fract(grid)-.5;\n" \
    "    float seed=hash2(id+21.);\n" \
    "    vec2 lean=vec2(1.,.52*(seed-.5));\n" \
    "    offset.y+=.36*(hash2(id+42.)-.5);\n" \
    "    float along=dot(offset,lean);\n" \
    "    float across=dot(offset,vec2(-lean.y,lean.x));\n" \
    "    float aa=clamp(footprint/width,.003,.20);\n" \
    "    float tip=smoothstep(-.40,-.28,along)*(1.-smoothstep(-.17,.23+.14*seed,along));\n" \
    "    float pressure=(.021+seed*.035)*tip;\n" \
    "    float fill=1.-smoothstep(max(0.,pressure-aa*.45),pressure+aa,abs(across));\n" \
    "    return tip*fill*min(1.,pressure/aa)*smoothstep(.25,.55,seed)*(1.-smoothstep(.08,.27,aa));\n" \
    "}\n" \
    "\n" \
    "\n" \
    "// The map is tileable with a constant half-texel guard. Each channel\n" \
    "// is a low-pass level to avoid thin painted creases sparkling far away.\n" \
    "float stoneSample(vec2 uv,float lod){\n" \
    "    vec3 level=textureLod(stoneMap,fract(uv),0.).rgb;\n" \
    "    float v=mix(level.x,level.y,smoothstep(.35,2.1,lod));\n" \
    "    return (mix(v,level.z,smoothstep(2.,4.,lod))*255.-128.)/127.;\n" \
    "}\n" \
    "float stonePattern(vec3 p,float footprint){\n" \
    "    // Two oblique projections, independent of screen derivatives. The\n" \
    "    // reconstructed normal at range can jump between axes on adjacent\n" \
    "    // quads, producing a stippled or striped face under a moving camera.\n" \
    "    float period=161.;\n" \
    "    float lod=log2(max(.01,footprint*float(textureSize(stoneMap,0).x)/period));\n" \
    "    vec3 q=p*vec3(1.,-.95,1.)/period;\n" \
    "    vec2 shift=vec2(wash(q.xz+.6*q.y),wash(q.zx-.7*q.y))*.14;\n" \
    "    vec2 axis=mat2(.8,-.6,.6,.8)*q.xz;\n" \
    "    float a=stoneSample(vec2(axis.x,q.y+.12*axis.y)+shift,lod);\n" \
    "    float b=stoneSample(vec2(axis.y,q.y-.24*axis.x)+shift+.4,lod);\n" \
    "    return mix(a,b,.19)*(1.-smoothstep(4.,5.3,lod));\n" \
    "}\n" \
    "float kindOf(vec4 m){return floor(m.r*8.+.5);}\n" \
    "// Two scales from the same quarter-resolution taps. A slanted triangle\n" \
    "// has an affine device-depth gradient. Compare with its predicted depth,\n" \
    "// then reject changes in geometric sun facing and cast visibility.\n" \
    "vec3 rockPlane(vec2 uv,float z,vec2 dz,float facing,float value){\n" \
    "    vec2 size=vec2(textureSize(blocks,0));\n" \
    "    vec2 center=uv*vec2(textureSize(profile,0))*.25;\n" \
    "    // The local guide limits 2x2 derivative steps on a triangle edge.\n" \
    "    // Do not fill holes in the guide with the adjacent cliff.\n" \
    "    vec4 core=textureLod(blocks,center/size,0.);\n" \
    "    float reliable=smoothstep(.55,.96,core.z);\n" \
    "    vec2 sample0=core.xy/max(.001,core.z);\n" \
    "    reliable*=1.-smoothstep(.07,.17,abs(sample0.y-value));\n" \
    "    reliable*=1.-smoothstep(.032,.10,abs(core.w/max(.001,core.z)-log2(max(z,1.e-7))));\n" \
    "    facing=mix(facing,sample0.x,reliable);\n" \
    "    vec3 wide=vec3(0),mid=vec3(0);\n" \
    "    float radius=clamp(size.y/228.,.8,1.34);\n" \
    "    for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){\n" \
    "        vec2 s=clamp(center+vec2(i,j)*radius,vec2(.5),size-.5);\n" \
    "        vec4 block=textureLod(blocks,s/size,0.);\n" \
    "        float inv=1./max(1.e-6,block.z);\n" \
    "        float expected=z+dot((s-center)*4.,dz);\n" \
    "        float error=abs(block.w*inv-log2(max(1.e-7,expected)));\n" \
    "        float turn=abs(block.x*inv-facing);\n" \
    "        float dy=abs(block.y*inv-value);\n" \
    "        float gate=(1.-smoothstep(.020,.072,error))*(1.-smoothstep(.098,.29,turn));\n" \
    "        gate*=1.-smoothstep(.080,.192,dy);\n" \
    "        float r2=float(i*i+j*j);\n" \
    "        wide+=block.xyz*(gate*exp2(-.25*r2));\n" \
    "        mid+=block.xyz*(gate*exp2(-.69*r2));\n" \
    "    }\n" \
    "    vec2 anchor=vec2(facing,value);\n" \
    "    vec2 local=mix(anchor,mid.xy/max(.0001,mid.z),smoothstep(.18,1.05,mid.z));\n" \
    "    local.x=mix(local.x,wide.x/max(.0001,wide.z),.38*smoothstep(1.,3.,wide.z));\n" \
    "    float broad=mix(local.y,wide.y/max(.0001,wide.z),smoothstep(.55,2.4,wide.z));\n" \
    "    return vec3(local,broad);\n" \
    "}\n" \
    "\n" \
    "float keyFor(vec4 m,float kind){\n" \
    "    // Cliff surfaces have high-frequency scanned normal detail. Shape\n" \
    "    // large planes with the triangle facing, retaining traced visibility.\n" \
    "    return kind==2.?mix(m.b,m.a,.86):m.b;\n" \
    "}\n" \
    "\n" \
    "vec4 gatherWash(ivec2 p,float z,float kind,float radius,vec3 c,float key){\n" \
    "    ivec2 hi=textureSize(hdr,0)-1;\n" \
    "    vec4 sum=vec4(c,key)*2.;\n" \
    "    float total=2.;\n" \
    "    for(int i=0;i<8;i++){\n" \
    "        vec2 dir=vec2(cos(float(i)*2.39996),sin(float(i)*2.39996));\n" \
    "        ivec2 q=clamp(p+ivec2(round(dir*radius*(.37+.09*float(i)))),ivec2(0),hi);\n" \
    "        vec4 m=texelFetch(profile,q,0);\n" \
    "        if(kindOf(m)!=kind)continue;\n" \
    "        float gate=1.-smoothstep(.005,.04,abs(texelFetch(depthNow,q,0).r-z)/max(z,1.e-7));\n" \
    "        vec3 t=texelFetch(hdr,q,0).rgb;\n" \
    "        if(kind==2.){\n" \
    "            gate*=1.-smoothstep(.075,.24,abs(keyFor(m,kind)-key));\n" \
    "            gate*=1.-smoothstep(.08,.18,abs(sqrt(max(0.,luminance(t)))-sqrt(max(0.,luminance(c)))));\n" \
    "        }else gate*=1.-smoothstep(.2,.8,abs(luminance(t)-luminance(c)));\n" \
    "        sum+=vec4(t,keyFor(m,kind))*gate;\n" \
    "        total+=gate;\n" \
    "    }\n" \
    "    return sum/total;\n" \
    "}\n" \
    "\n" \
    "// Only a confirmed steep water primitive receives a curtain of foam.\n" \
    "// A second short query in world units confines spray to the lower lip.\n" \
    "vec3 cascade(vec3 src,vec3 p,vec3 n,float footprint){\n" \
    "    vec3 outwards=vec3(n.x,0.,n.z);\n" \
    "    uint index;float t,vis;\n" \
    "    float height=18.;\n" \
    "    if(trace(p+.35*outwards,vec3(0,-1,0),height,false,index,t,vis))height=t;\n" \
    "    float time=pc.time;\n" \
    "    float band=wash(p.xz*.87+vec2(.02,.04)*p.y);\n" \
    "    float veil=wash(p.xz*1.7+(p.y+time*5.)*vec2(.034,.12));\n" \
    "    float spray=wash(p.xz*.25+vec2(time*.31,p.y*.19));\n" \
    "    float mist=1.-smoothstep(.0,6.+4.*spray,height);\n" \
    "    float strands=mix(band,veil,.33*(1.-smoothstep(.12,.6,footprint)));\n" \
    "    float foam=smoothstep(.22,.65,strands+.31*mist);\n" \
    "    float v=luminance(src);\n" \
    "    vec3 ink=mix(vec3(.58,.64,.68),vec3(1.,1.01,1.02),foam);\n" \
    "    ink=mix(ink,vec3(1.06,1.03,1.),mist*.72);\n" \
    "    ink*=v*(.83+.26*foam+.19*mist)/max(.01,luminance(ink));\n" \
    "    return mix(src,ink,.69);\n" \
    "}\n" \
    "\n" \
    "\n" \
    "// Shape the light that actually reached the actor. A painted shadow\n" \
    "// must stay on the same side of the model as the traced shadow.\n" \
    "vec3 paintActor(ivec2 p,ivec2 size,float z,vec4 m,vec3 src,float value,float distanceToEye){\n" \
    "    vec4 a=texelFetch(pigments,p,0);\n" \
    "    float skin=step(6.5,kindOf(m));\n" \
    "    float grey=max(.065,m.g);\n" \
    "    float intensity=value/grey;\n" \
    "    // The alpha plane on actors is the smooth sun-facing cosine before\n" \
    "    // shadowing. It can shape a cheek in shade but cannot turn on light.\n" \
    "    float field=m.a;\n" \
    "    float rim=a.a;\n" \
    "    float total=2.;\n" \
    "    vec3 guide=vec3(min(2.,intensity),field,rim)*total;\n" \
    "\n" \
    "    const ivec2 dirs[8]=ivec2[](ivec2(1,0),ivec2(-1,0),ivec2(0,1),ivec2(0,-1),\n" \
    "                               ivec2(1,1),ivec2(-1,1),ivec2(1,-1),ivec2(-1,-1));\n" \
    "    float pixels=float(size.y)/1080.;\n" \
    "    float pen=1.22*pixels;\n" \
    "    for(int i=0;i<8;i++){\n" \
    "        float len=i<4?1.:.7071;\n" \
    "        ivec2 q=clamp(p+dirs[i]*max(1,int(round(pen*len))),ivec2(0),size-1);\n" \
    "        vec4 mat=texelFetch(profile,q,0);\n" \
    "        float other=texelFetch(depthNow,q,0).r;\n" \
    "        vec4 b=texelFetch(pigments,q,0);\n" \
    "        float dz=(z-other)/max(1.e-7,z);\n" \
    "        float same=step(5.5,kindOf(mat));\n" \
    "        float edge=length(a.rgb-b.rgb);\n" \
    "        float gate=same*(1.-smoothstep(.002,.014,abs(dz)))*(1.-smoothstep(.06,.25,edge));\n" \
    "        float light=sqrt(max(0.,luminance(texelFetch(hdr,q,0).rgb)))/max(.065,mat.g);\n" \
    "        gate*=1.-smoothstep(.09,.31,abs(intensity-light));\n" \
    "        guide+=vec3(min(2.,light),mat.a,b.a)*gate;\n" \
    "        total+=gate;\n" \
    "    }\n" \
    "    // Estimate illumination over an area of the model, not just the\n" \
    "    // texel underneath the pen. Reject the background, other depths and\n" \
    "    // dark printed markings. Scale the radius down on distant actors.\n" \
    "    float radius=pixels*clamp(23./max(.6,distanceToEye),2.3,14.);\n" \
    "    vec3 wide=vec3(guide.xy/total,m.b)*2.;\n" \
    "    float mass=2.;\n" \
    "    for(int i=0;i<16;i++){\n" \
    "        float angle=float(i)*2.399963;\n" \
    "        vec2 dir=vec2(cos(angle),sin(angle));\n" \
    "        ivec2 offset=ivec2(round(dir*(radius*sqrt((float(i)+1.)*.0625))));\n" \
    "        ivec2 q=clamp(p+offset,ivec2(0),size-1);\n" \
    "        vec4 mat=texelFetch(profile,q,0);\n" \
    "        if(kindOf(mat)!=kindOf(m))continue;\n" \
    "        float dz=abs(texelFetch(depthNow,q,0).r-z)/max(1.e-7,z);\n" \
    "        float w=1.-smoothstep(.005,.042,dz);\n" \
    "        vec3 base=texelFetch(pigments,q,0).rgb;\n" \
    "        w*=1.-smoothstep(.06,.30,length(a.rgb-base));\n" \
    "        vec3 t=texelFetch(hdr,q,0).rgb;\n" \
    "        float bounce=sqrt(max(0.,luminance(t)))/max(.065,mat.g);\n" \
    "        // Keep traced occlusion and strong cast shadows attached.\n" \
    "        w*=1.-smoothstep(.28,.65,abs(intensity-bounce));\n" \
    "        wide+=vec3(min(2.,bounce),mat.a,mat.b)*w;\n" \
    "        mass+=w;\n" \
    "    }\n" \
    "    wide/=mass;\n" \
    "    guide/=total;\n" \
    "    float diffuse=mix(guide.x,wide.x,.76);\n" \
    "    float facing=mix(guide.y,wide.y,.72);\n" \
    "    float visibility=mix(m.b,wide.z,.51);\n" \
    "    // Keep distinct body and skin ramps. Both are anchored to the\n" \
    "    // incoming path energy. In shade the normal shapes the reflected\n" \
    "    // band without applying the sun a second time.\n" \
    "    float shade=1.-smoothstep(.04,.44,visibility);\n" \
    "    float key=diffuse+shade*(facing-.44)*mix(.26,.12,skin);\n" \
    "    float shadow=smoothstep(.327,.467,key);\n" \
    "    float halfTone=smoothstep(.502,.632,key);\n" \
    "    float sun=smoothstep(.68,.832,key);\n" \
    "    float peak=smoothstep(1.02,1.16,key);\n" \
    "    float plane=.321+.141*shadow+.182*halfTone+.238*sun+.285*peak;\n" \
    "    // Separate the two shaded body planes using the smooth normal.\n" \
    "    // Darken the turn away from the light without lifting the lit side\n" \
    "    // or changing the skin ramp. Never draw a band through a glint.\n" \
    "    float turnAway=(1.-smoothstep(.30,.53,facing))*shade;\n" \
    "    float form=(1.-skin)*turnAway*smoothstep(.22,.40,diffuse);\n" \
    "    float volume=mix(diffuse,plane,mix(.79,.58,skin))*(1.-.103*form);\n" \
    "    // The soft shoulder compresses the broad plastic-looking specular\n" \
    "    // lobe. Genuine eye surfaces are outside this material class.\n" \
    "    float creamy=mix(volume,diffuse,.2*skin);\n" \
    "    // Separate form from fine-scale surface noise. Keep a little\n" \
    "    // continuous falloff between the two painted shadow values.\n" \
    "    float factor=clamp(creamy/max(.08,intensity),.73,1.27);\n" \
    "    float level=value*factor;\n" \
    "    vec3 local=a.rgb/grey;\n" \
    "    vec3 incident=src/max(value,.001);\n" \
    "    float pastel=.027+.063*halfTone+.063*sun;\n" \
    "    // Shift shadow pigment toward warm reds, keeping cool local colors\n" \
    "    // on naturally blue subjects. Work at constant luminance.\n" \
    "    vec3 dye=mix(incident,local,mix(.82,.55,skin));\n" \
    "    float warm=smoothstep(.015,.39,a.r-a.b);\n" \
    "    vec3 hue=mix(vec3(.97,.991,1.019),vec3(1.026,.849,1.16),warm);\n" \
    "    hue.b+=.065*warm*(1.-skin)*shade;\n" \
    "    float furGreen=smoothstep(.025,.25,a.g-max(a.r,a.b));\n" \
    "    hue*=mix(vec3(1.),vec3(1.24,1.015,.87),furGreen);\n" \
    "    dye*=mix(hue,vec3(1.047,1.006,.927),.65*sun+.20*halfTone);\n" \
    "    dye=mix(dye,vec3(1.),pastel*(1.-.6*skin));\n" \
    "    // Select the light-facing part of a curved surface for a satin edge.\n" \
    "    // Avoid a uniform bright halo around the silhouette.\n" \
    "    float edgeLight=smoothstep(.225,.67,facing)*(1.-smoothstep(.14,.46,guide.z));\n" \
    "    float crest=smoothstep(.51,.68,facing)*(1.-smoothstep(.58,.88,guide.z));\n" \
    "    float silk=(.45*crest+.55*edgeLight)*smoothstep(.22,.62,diffuse);\n" \
    "    dye=mix(dye,vec3(1.09,1.0,.92),.29*silk);\n" \
    "    dye/=max(.12,sqrt(dot(dye*dye,luma)));\n" \
    "    // Controlled reflected pigment defines the roundness even on\n" \
    "    // the shadow side of a red coat. No emissive contribution.\n" \
    "    float bounceRim=(1.-smoothstep(.11,.48,guide.z))*shade*(1.-skin);\n" \
    "    dye=mix(dye,vec3(.90,.918,1.04),.19*bounceRim);\n" \
    "    // Warm canvas for pale faces, deeper red in the halftone.\n" \
    "    float pale=smoothstep(.50,.73,grey)*(1.-skin);\n" \
    "    dye*=mix(vec3(1),vec3(1.035,1.,.945),pale);\n" \
    "    float scarlet=smoothstep(.19,.42,a.r-max(a.g,a.b));\n" \
    "    dye*=mix(vec3(1),vec3(.995,.87,1.21),scarlet*(1.-skin));\n" \
    "    dye/=max(.12,sqrt(dot(dye*dye,luma)));\n" \
    "    // Use the existing traced diffuse and smoothed facing to turn the\n" \
    "    // terminator. Preserve fine textile and fur variation within each band.\n" \
    "    float coat=(1.-skin)*smoothstep(.078,.22,grey)*(1.-smoothstep(1.38,1.98,intensity));\n" \
    "    float bounce=(1.-smoothstep(.16,.42,guide.z))*shade;\n" \
    "    float band=mix(.36,.44,shade);\n" \
    "    float shape=smoothstep(band-.062,band+.048,key);\n" \
    "    float wash=smoothstep(.57,.72,key);\n" \
    "    float pocket=(1.-smoothstep(.18,.37,facing))*(1.-wash);\n" \
    "    vec3 hueShade=mix(vec3(.91,.957,1.16),vec3(1.08,.82,.99),scarlet);\n" \
    "    vec3 hueSun=vec3(1.075,1.,.884);\n" \
    "    vec3 color=dye*mix(hueShade,hueSun,.74*shape+.26*wash);\n" \
    "    color=mix(color,dye*vec3(1.12,.977,.956),.68*bounce);\n" \
    "    color/=max(.12,sqrt(dot(color*color,luma)));\n" \
    "    float cut=mix(-.087,.041,shape)-.064*pocket+.062*bounce;\n" \
    "    float tex=clamp(intensity/max(.12,diffuse)-1.,-.12,.12);\n" \
    "    float valueBand=1.+cut+.52*tex;\n" \
    "    vec3 brushed=color*level*(1.+.19*silk)*valueBand;\n" \
    "    vec3 painted=mix(dye*level*(1.+.26*silk),brushed,coat);\n" \
    "    return mix(src,painted,smoothstep(.041,.114,m.g)*(1.-smoothstep(1.78,2.77,intensity)));\n" \
    "}\n" \
    "\n" \
    "// Blend a paint layer back in scene-linear light. Keep the metered\n" \
    "// toe exactly, and limit how far a reflected-light shadow can lift.\n" \
    "// This includes the sky and spray, which otherwise raise black edges.\n" \
    "vec3 compose(vec3 scene,vec3 pigment,float strength,float direct){\n" \
    "    float y=luminance(scene);\n" \
    "    float mid=smoothstep(.015625,.039,y);\n" \
    "    vec3 outLight=max(vec3(0),pigment);\n" \
    "    outLight*=outLight;\n" \
    "    float ceiling=y*(1.+mid*mix(.12,.27,sat(direct)));\n" \
    "    float limit=ceiling/max(.00001,luminance(outLight));\n" \
    "    outLight*=min(1.,limit);\n" \
    "    return mix(scene,outLight,sat(strength)*mid);\n" \
    "}\n" \
    "\n" \
    "// The stencil is read again after the forward pass. Outlines belong\n" \
    "// to the visible side of a boundary, so they cannot spill onto the HUD,\n" \
    "// foreground grass, or an occluding non-character surface.\n" \
    "bool actorTag(uint t){\n" \
    "    return (t>=4u&&t<=7u)||t==21u||t==22u||t==31u;\n" \
    "}\n" \
    "// Some crests are rendered after the G-buffer, before depth is\n" \
    "// copied. Their final stencil can therefore cover a terrain profile\n" \
    "// even when both depths agree. Profile 8 holds chromatic accents.\n" \
    "// Neutral eye glints and glossy cutouts stay protected at profile 0.\n" \
    "bool bodyTag(uint tag,vec4 m){\n" \
    "    return tag==6u&&kindOf(m)==0.&&m.g>0.&&pc.options.w<8388608.;\n" \
    "}\n" \
    "bool lateActor(uint tag,float kind){\n" \
    "    return kind>0. && (tag==6u || (kind<6. && actorTag(tag)));\n" \
    "}\n" \
    "bool replaced(float z,float old){\n" \
    "    return abs(z-old)>max(.000001,z*.0001);\n" \
    "}\n" \
    "float inkCoverage(ivec2 p,ivec2 size,float z,vec4 m,float distanceToEye,bool late,float power,bool softPen){\n" \
    "    vec4 a=texelFetch(pigments,p,0);\n" \
    "    float px=float(size.y)/1080.;\n" \
    "    float pen=px*mix(1.23,.86,smoothstep(3.,16.,distanceToEye));\n" \
    "    if(kindOf(m)==8.)pen*=.78;\n" \
    "    float extent=0.,foldLine=0.,detail=0.,ring=0.;\n" \
    "    // A single rounded ring collapses to the same eight pixels at\n" \
    "    // 1080p. A lighter second ring gives a fractional inner edge on\n" \
    "    // diagonals. Both rings are evaluated only on the visible actor.\n" \
    "    for(int i=0;i<20;i++){\n" \
    "        bool inner=i<8;\n" \
    "        float theta=6.2831853*(inner?float(i)/8.:float(i-8)/12.);\n" \
    "        vec2 dir=vec2(cos(theta),sin(theta));\n" \
    "        float radius=inner?max(.90,pen*.83):max(1.24,pen*1.52);\n" \
    "        float weight=inner?1.31:.46;\n" \
    "        ivec2 q=clamp(p+ivec2(round(dir*radius)),ivec2(0),size-1);\n" \
    "        float other=texelFetch(depthNow,q,0).r;\n" \
    "        uint t=texelFetch(lateTags,q,0).r;\n" \
    "        float dz=(z-other)/max(1.e-7,z);\n" \
    "        if(softPen&&late&&kindOf(m)==0.&&m.g>0.&&t==6u&&dz<=.0008)continue;\n" \
    "        vec4 mat=texelFetch(profile,q,0);\n" \
    "        bool ahead=replaced(other,texelFetch(depthBefore,q,0).r);\n" \
    "        ahead=ahead||lateActor(t,kindOf(mat))||(late&&kindOf(m)==0.&&m.g>0.&&bodyTag(t,mat));\n" \
    "        bool covered=actorTag(t)||(!ahead&&kindOf(mat)>=6.);\n" \
    "        float fringe=covered?0.:smoothstep(-.002,.002,dz);\n" \
    "        ring+=weight*fringe;\n" \
    "        if(!covered)continue;\n" \
    "        float back=smoothstep(.007,.021,dz);\n" \
    "        float crossing=late!=ahead?1.:0.;\n" \
    "        foldLine+=weight*max(back,crossing*smoothstep(.0008,.009,dz));\n" \
    "        // No lines through catchlights or across glossy cutouts.\n" \
    "        if(late||ahead||kindOf(mat)==0.)continue;\n" \
    "        vec4 b=texelFetch(pigments,q,0);\n" \
    "        float pigment=length(a.rgb-b.rgb);\n" \
    "        // Trace the darker side of color changes, and use normal\n" \
    "        // changes for internal seams between similarly colored limbs.\n" \
    "        float line=smoothstep(.139,.32,pigment)*mix(.045,1.,smoothstep(-.045,.056,mat.g-m.g));\n" \
    "        float turn=smoothstep(.23,.48,abs(m.a-mat.a)+.55*abs(a.a-b.a));\n" \
    "        detail+=weight*max(line,.72*turn)*smoothstep(-.018,.001,dz);\n" \
    "    }\n" \
    "    extent=.96*smoothstep(.11,6.5,ring);\n" \
    "    // A colored luminous crest keeps its authored interior. A narrow\n" \
    "    // stroke belongs only at its edge against the environment.\n" \
    "    if(kindOf(m)==8.)return power*.72*extent;\n" \
    "    float crease=.86*smoothstep(1.07,5.65,foldLine);\n" \
    "    float thin=.68*smoothstep(1.47,6.44,detail);\n" \
    "    if(late&&kindOf(m)==0.&&m.g>0.){\n" \
    "        // Use wider symmetric taps than the silhouette nib. Do not mark\n" \
    "        // linear lighting gradients or trace a cast shadow by itself.\n" \
    "        float base=luminance(a.rgb);\n" \
    "        float value=sqrt(max(.0,luminance(texelFetch(hdr,p,0).rgb)));\n" \
    "        if(softPen){\n" \
    "            // Bound the centre correction so an eye or a lit edge cannot\n" \
    "            // pull the contour into the adjacent material. The output RGB\n" \
    "            // is never averaged, only the scalar used to find each trough.\n" \
    "            const ivec2 step4[4]=ivec2[4](ivec2(1,0),ivec2(0,1),ivec2(-1,0),ivec2(0,-1));\n" \
    "            vec2 deltaInk=vec2(0.);\n" \
    "            for(int j=0;j<4;j++){\n" \
    "                ivec2 tap=clamp(p+step4[j],ivec2(0),size-1);\n" \
    "                if(texelFetch(lateTags,tap,0).r!=6u)continue;\n" \
    "                float col=luminance(texelFetch(pigments,tap,0).rgb);\n" \
    "                float lit=sqrt(max(.0,luminance(texelFetch(hdr,tap,0).rgb)));\n" \
    "                deltaInk+=vec2(clamp(col-base,-.045,.045),clamp(lit-value,-.023,.023));\n" \
    "            }\n" \
    "            base+=.145*deltaInk.x;\n" \
    "            value+=.145*deltaInk.y;\n" \
    "        }\n" \
    "        float trough=0.,seam=0.;\n" \
    "        for(int j=0;j<4;j++){\n" \
    "            float theta=float(j)*.785398163;\n" \
    "            ivec2 offset=ivec2(round(vec2(cos(theta),sin(theta))*max(2.,2.25*px)));\n" \
    "            ivec2 l=clamp(p-offset,ivec2(0),size-1);\n" \
    "            ivec2 r=clamp(p+offset,ivec2(0),size-1);\n" \
    "            if(texelFetch(lateTags,l,0).r!=6u||texelFetch(lateTags,r,0).r!=6u)continue;\n" \
    "            vec4 al=texelFetch(pigments,l,0),ar=texelFetch(pigments,r,0);\n" \
    "            float left=luminance(al.rgb)-base,right=luminance(ar.rgb)-base;\n" \
    "            float vl=sqrt(max(.0,luminance(texelFetch(hdr,l,0).rgb)))-value;\n" \
    "            float vr=sqrt(max(.0,luminance(texelFetch(hdr,r,0).rgb)))-value;\n" \
    "            float dark=(softPen?smoothstep(.001,.025,min(vl,vr)):smoothstep(.002,.026,min(vl,vr)));\n" \
    "            float tint=(softPen?smoothstep(.001,.043,min(left,right)):smoothstep(.005,.046,min(left,right)));\n" \
    "            float turn=smoothstep(.13,.5,max(abs(al.a-a.a),abs(ar.a-a.a)));\n" \
    "            float trace=dark*(.11+.54*turn+.35*tint);\n" \
    "            trough+=max(tint*(.48+.52*dark),trace);\n" \
    "            float jump=smoothstep(.12,.27,max(left,right));\n" \
    "            seam+=jump*smoothstep(.014,.093,max(vl,vr));\n" \
    "        }\n" \
    "        // Thin interior accents, softer outer contour. Keep minor\n" \
    "        // oscillations under the threshold on almost uniform surfaces.\n" \
    "        float fold=(softPen?.44*smoothstep(.20,2.4,trough):.49*smoothstep(.28,1.88,trough));\n" \
    "        float join=(softPen?.37*smoothstep(.60,2.9,seam):.41*smoothstep(.75,2.7,seam));\n" \
    "        if(softPen){\n" \
    "            // Preserve the contour. Only bring weak, coherent interior folds\n" \
    "            // towards the previous line density. No new edge at the silhouette.\n" \
    "            float outer=power*.79*extent;\n" \
    "            float body=power*max(.84*crease,max(fold,join));\n" \
    "            float gain=.29*(1.-sat((body-.30)/.25));\n" \
    "            return max(outer,body*(1.+gain*(1.-smoothstep(.0,.08,outer))));\n" \
    "        }\n" \
    "        return power*max(.79*extent,max(.84*crease,max(fold,join)));\n" \
    "    }\n" \
    "    return power*max(extent,max(crease,thin));\n" \
    "}\n" \
    "vec3 layInk(vec3 c,float ink){\n" \
    "    // Mix in optical density. Nearly black even against a white shirt,\n" \
    "    // with warm reflected pigment along the softer inner edge.\n" \
    "    vec3 coal=min(c,vec3(.0026,.0014,.0020));\n" \
    "    return mix(c,coal,ink*(2.-ink));\n" \
    "}\n" \
    "\n" \
    "\n" \
    "// Pen strokes on structures follow real occlusion boundaries and\n" \
    "// large reflectance changes. No full-frame edge filter; omit sky,\n" \
    "// cast, cutout clusters, and draw only on the closer surface.\n" \
    "float landEdge(ivec2 p,ivec2 size,float z,vec4 m,float kind,float d,bool ridge){\n" \
    "    float px=clamp(float(size.y)/1080.,.75,3.);\n" \
    "    float reach=max(1.,px*mix(1.13,.91,smoothstep(4.,65.,d)));\n" \
    "    // Broaden only the rock-side pen at a real break in depth.\n" \
    "    if(ridge)reach=max(1.,px*mix(1.45,1.79,smoothstep(12.,68.,d)));\n" \
    "    float lip=0.,face=0.,color=0.,separation=0.;\n" \
    "    vec2 depthAxis=vec2(0.),faceAxis=vec2(0.);\n" \
    "    vec3 dye=texelFetch(pigments,p,0).rgb;\n" \
    "    for(int i=0;i<8;i++){\n" \
    "        float theta=float(i)*.78539816;\n" \
    "        vec2 dir=vec2(cos(theta),sin(theta));\n" \
    "        ivec2 q=clamp(p+ivec2(round(dir*reach)),ivec2(0),size-1);\n" \
    "        float other=texelFetch(depthNow,q,0).r;\n" \
    "        vec4 mat=texelFetch(profile,q,0);\n" \
    "        float dz=(z-other)/max(1.e-7,z);\n" \
    "        float qKind=kindOf(mat);\n" \
    "        if(qKind>=6.||qKind==5.||qKind==3.||dz<-.025)continue;\n" \
    "        float hard=ridge?smoothstep(.019,.066,dz):smoothstep(.008,.045,dz);\n" \
    "        lip+=hard;\n" \
    "        if(ridge)depthAxis+=dir*hard;\n" \
    "        if(qKind<1.||qKind>4.)continue;\n" \
    "        // Only a broad tonal break where two materials actually meet.\n" \
    "        // Narrow albedo variations on grass should stay free of wire marks.\n" \
    "        vec3 pigment=texelFetch(pigments,q,0).rgb;\n" \
    "        if(kind==4.){\n" \
    "            // A paving stone may be painted into the soil texture.\n" \
    "            // Trace the chroma crossing at the less saturated side,\n" \
    "            // not every small variation in the dirt's luminance.\n" \
    "            float here=(dye.r-dye.b)/max(.10,dye.g);\n" \
    "            float there=(pigment.r-pigment.b)/max(.10,pigment.g);\n" \
    "            float line=(1.-smoothstep(.340,.402,here))*smoothstep(.34,.402,there);\n" \
    "            separation+=line*smoothstep(.038,.11,there-here);\n" \
    "        }\n" \
    "        float side=smoothstep(.017,.168,mat.g-m.g);\n" \
    "        float change=smoothstep(.091,.22,length(dye-pigment));\n" \
    "        float facet=abs(mat.a-m.a);\n" \
    "        color+=change*side;\n" \
    "        float turn=smoothstep(.19,.62,facet)*step(m.a,mat.a);\n" \
    "        face+=turn;\n" \
    "        if(ridge)faceAxis+=dir*turn;\n" \
    "    }\n" \
    "    float silhouette=.73*smoothstep(.41,2.95,lip);\n" \
    "    float seam=(kind==1.?.42:.30)*smoothstep(1.48,4.05,color);\n" \
    "    float crease=.25*smoothstep(1.65,4.2,face);\n" \
    "    if(ridge){\n" \
    "        // A silhouette has farther samples on one side. Dithered\n" \
    "        // geometry puts them all around an isolated near pixel.\n" \
    "        float edgeSide=smoothstep(.46,.79,length(depthAxis)/max(lip,.001));\n" \
    "        float faceSide=smoothstep(.45,.78,length(faceAxis)/max(face,.001));\n" \
    "        float contour=.883*smoothstep(.51,2.91,lip)*edgeSide;\n" \
    "        float foldInk=.37*smoothstep(1.82,3.8,face)*faceSide;\n" \
    "        float line=max(contour,max(.39*seam,foldInk));\n" \
    "        if(line>.001){\n" \
    "            // Require a connected front surface in the inner ring.\n" \
    "            float support=0.;\n" \
    "            for(int i=0;i<8;i++){\n" \
    "                float angle=float(i)*.78539816;\n" \
    "                ivec2 uv=clamp(p+ivec2(round(vec2(cos(angle),sin(angle)))),ivec2(0),size-1);\n" \
    "                float rz=texelFetch(depthNow,uv,0).r;\n" \
    "                support+=1.-smoothstep(.008,.027,abs(z-rz)/max(1.e-7,z));\n" \
    "            }\n" \
    "            line*=smoothstep(2.6,4.95,support);\n" \
    "        }\n" \
    "        return line*(1.-.17*smoothstep(170.,520.,d));\n" \
    "    }\n" \
    "    seam=max(seam,.56*smoothstep(.67,2.62,separation));\n" \
    "    return max(silhouette,max(seam,crease))*(1.-.37*smoothstep(90.,400.,d));\n" \
    "}\n" \
    "// Keep the shape and exposure of the traced sky. Group the silver\n" \
    "// lining, body and underbelly into broad washes on the same cloud.\n" \
    "vec3 cloudWash(vec3 src,float value){\n" \
    "    float chroma=(src.b-src.r)/max(.1,value);\n" \
    "    float blue=smoothstep(.03,.20,chroma);\n" \
    "    vec3 shade=mix(vec3(.958,.984,1.044),vec3(.894,.999,1.087),blue);\n" \
    "    vec3 cream=vec3(1.025,1.012,.975);\n" \
    "    float sun=smoothstep(.606,.85,value);\n" \
    "    float edge=smoothstep(.85,1.16,value);\n" \
    "    float ink=.79+sun*.16+edge*.05;\n" \
    "    float band=value*5.7;\n" \
    "    float tone=(floor(band)+smoothstep(.24,.76,fract(band)))/5.7;\n" \
    "    vec3 tint=mix(shade,cream,sun*(1.-blue));\n" \
    "    vec3 c=mix(src,value*tint,mix(.37,.23,blue));\n" \
    "    return c*mix(1.,clamp(tone/max(.13,value),.84,1.12),.77*(1.-blue)*ink);\n" \
    "}\n" \
    "\n" \
    "bool barkArea(ivec2 p,ivec2 size,vec3 dye,float d,float depth){\n" \
    "    // Full material pigment, independent of how dark the PT shadow is.\n" \
    "    // In particular reject warm planks, signs and saturated fence posts.\n" \
    "    if(dye.r-dye.g>.038 || abs(dye.r-dye.b)>.061)return false;\n" \
    "    int across=int(clamp(.105*float(size.y)/max(1.,d),3.,30.));\n" \
    "    ivec2 edge=ivec2(across,0);\n" \
    "    int above=max(1,across/2);\n" \
    "    ivec2 center=p-ivec2(0,above);\n" \
    "    if(center.y<0||p.x<across||p.x+across>=size.x)return false;\n" \
    "    // At least one shoulder should continue on the same broad surface,\n" \
    "    // with an intermediate tap to reject gaps and pickets.\n" \
    "    for(int dir=-1;dir<=1;dir+=2){\n" \
    "        ivec2 q=center+edge*dir;\n" \
    "        vec4 m=texelFetch(profile,q,0);\n" \
    "        if(kindOf(m)!=1. || m.g>.345)continue;\n" \
    "        float z=texelFetch(depthNow,q,0).r;\n" \
    "        if(abs(z-depth)*d>.36*max(depth,.000001))continue;\n" \
    "        vec3 c=texelFetch(pigments,q,0).rgb;\n" \
    "        if(abs(c.r-c.b)>.070 || abs(c.r-c.g)>.045)continue;\n" \
    "        if(kindOf(texelFetch(profile,(center+q)/2,0))==1.)return true;\n" \
    "    }\n" \
    "    return false;\n" \
    "}void main(){\n" \
    "    ivec2 p=ivec2(gl_FragCoord.xy), size=textureSize(hdr,0);\n" \
    "    vec3 scene=texelFetch(hdr,p,0).rgb;\n" \
    "    float z=texelFetch(depthNow,p,0).r,opaque=texelFetch(depthBefore,p,0).r;\n" \
    "    vec2 uv=gl_FragCoord.xy/vec2(size);\n" \
    "    vec4 h=pc.relative*vec4((uv*2.-1.)*vec2(1,-1),z,1.);\n" \
    "    vec3 delta=h.xyz/max(1.e-7,h.w);\n" \
    "    vec3 point=delta+pc.eye.xyz;\n" \
    "    vec3 dx=dFdx(delta),dy=dFdy(delta);\n" \
    "    vec2 depthSlope=vec2(dFdx(z),dFdy(z));\n" \
    "    float d=length(delta);\n" \
    "    float footprint=max(length(dx),length(dy));\n" \
    "    vec3 ng=cross(dx,dy);\n" \
    "    ng/=max(length(ng),1.e-9);\n" \
    "    vec4 m=texelFetch(profile,p,0);\n" \
    "    float kind=kindOf(m);\n" \
    "    float night=sat(pc.night),day=1.-night;\n" \
    "    float skyMix=pc.options.x;\n" \
    "    bool preserve=pc.eye.w>0.;\n" \
    "    float strength=abs(pc.eye.w);\n" \
    "    float y=luminance(scene);\n" \
    "    bool water=abs(z-opaque)>max(.000001,z*.0001);\n" \
    "    // Kind 7 blending uses alpha as the amount of the previous image to keep.\n" \
    "    result=vec4(scene,1.);\n" \
    "    vec3 fallNormal=vec3(0);\n" \
    "    bool sheet=water&&day>0.&&pc.waterMix>0.&&z>0.&&h.w>0.&&\n" \
    "        capturedWater(point,-normalize(delta),fallNormal);\n" \
    "    bool fall=sheet&&fallNormal.y*fallNormal.y<=.96;\n" \
    "    if(pc.options.w==-1.){\n" \
    "        result=vec4(z<=0.?0.:log2(1.+d)/11.,abs(ng.y),fall?1.:sheet?.78:water?.55:0.,1.);\n" \
    "        return;\n" \
    "    }\n" \
    "    uint tag=texelFetch(lateTags,p,0).r;\n" \
    "    bool late=!water&&(lateActor(tag,kind)||bodyTag(tag,m));\n" \
    "    // A forward white accent can overwrite scenery without changing\n" \
    "    // depth. Protect its neutral core even when the opaque profile is\n" \
    "    // still the path. Saturated crests keep their contour.\n" \
    "    float low=min(scene.r,min(scene.g,scene.b));\n" \
    "    float high=max(scene.r,max(scene.g,scene.b));\n" \
    "    bool glint=late&&tag==6u&&low>.72&&low>.49*high;\n" \
    "    bool actor=(!water&&kind>=6.&&kind<=7.)||late;\n" \
    "    bool inkAudit=pc.options.w<=-2.;\n" \
    "    float weights=inkAudit?-pc.options.w-2.:pc.options.w;\n" \
    "    bool originalPaint=weights>=8388608.;\n" \
    "    if(originalPaint)weights-=8388608.;\n" \
    "    bool enabledMeadow=!originalPaint && !inkAudit && !actor && !water && textureSize(grassMap,0).x==2048;    // Wood foot facing the grass. Only bridge two surfaces in physical contact.\n" \
    "    if(enabledMeadow && kind==1. && z>0. && h.w>0. && d<82. && day>0.){\n" \
    "        vec3 bark=texelFetch(pigments,p,0).rgb;\n" \
    "        if(m.g<.315 && bark.r>.117 && bark.r<.338 && bark.g<=bark.r+.018 && abs(ng.y)<.93){\n" \
    "            float pitch=max(.003,min(length(dx),length(dy)));\n" \
    "            int endY=min(size.y-p.y-1,int(clamp(.68/pitch,4.,96.)));\n" \
    "            int lo=0,hi=endY;\n" \
    "            if(hi>0 && kindOf(texelFetch(profile,p+ivec2(0,hi),0))==3.){\n" \
    "                for(int j=0;j<7 && hi>lo+1;j++){\n" \
    "                    int mid=(hi+lo)/2;\n" \
    "                    if(kindOf(texelFetch(profile,p+ivec2(0,mid),0))==3.)hi=mid;\n" \
    "                    else lo=mid;\n" \
    "                }\n" \
    "                ivec2 q=p+ivec2(0,hi);\n" \
    "                vec3 turf=texelFetch(pigments,q,0).rgb;\n" \
    "                float tz=texelFetch(depthNow,q,0).r;\n" \
    "                if(tz>0. && abs(tz-texelFetch(depthBefore,q,0).r)<max(.000001,tz*.0001) && turf.g>turf.b*1.35 && turf.g>turf.r-.01){\n" \
    "                    vec4 rel=pc.relative*vec4(((vec2(q)+.5)/vec2(size)*2.-1.)*vec2(1,-1),tz,1.);\n" \
    "                    vec3 span=rel.xyz/max(rel.w,1.e-7)-delta;\n" \
    "                    float y0=float(hi)*pitch;\n" \
    "                    float root=(1.-smoothstep(.41,1.05,length(span)))*(1.-smoothstep(.22,.62,y0));\n" \
    "                    root*=1.-smoothstep(.264,.315,m.g);\n" \
    "                    float t=root*sat(day*strength*fieldStrength());\n" \
    "                    if(t>.001 && barkArea(p,size,bark,d,z)){\n" \
    "                        vec2 foot=point.xz+span.xz;\n" \
    "                        vec2 u=point.xz+vec2(.21,-.05)*y0;\n" \
    "                        float ridge=wash(u*vec2(3.1,4.6)+wash(u*1.6)*.53);\n" \
    "                        float grain=wash(u*vec2(14.,21.));\n" \
    "                        float vein=smoothstep(.40,.81,.74*ridge+.26*grain);\n" \
    "                        float flute=.37*vein-.43*smoothstep(.06,.68,1.-ridge)-.23*(1.-smoothstep(0.,.18,y0));\n" \
    "                        vec3 wood=scene*(1.+flute*t);\n" \
    "                        vec3 turfLight=texelFetch(hdr,q,0).rgb;\n" \
    "                        // Tips curl along the bark, shading their own stems.\n" \
    "                        // Paint overlapping little clusters rather than a fringe.\n" \
    "                        // A blade's attachment is fixed to a 3D foot, with a wider\n" \
    "                        // silhouette when its stalk is viewed from the side.\n" \
    "                        float spread=wash(foot*vec2(2.2,1.7)+.42);\n" \
    "                        float clump=smoothstep(.22,.62,spread);\n" \
    "                        float plant=.069+.30*clump;\n" \
    "                        float v=y0/plant;\n" \
    "                        float line=dot(foot,vec2(.65,1.47));\n" \
    "                        float tuft=0.;\n" \
    "                        float crown=.0;\n" \
    "                        for(int k=-1;k<=1;k++){\n" \
    "                            float id=floor(line)+float(k);\n" \
    "                            float seed=hash2(vec2(id,3.8));\n" \
    "                            float lean=.22+.17*seed;\n" \
    "                            for(int j=0;j<5;j++){\n" \
    "                                float i=float(j)-2.;\n" \
    "                                float f=hash2(vec2(id,i));\n" \
    "                                float h1=v/(.57+.58*f);\n" \
    "                                float centre=id+.38+i*.122+seed*.25+(f-.5)*.084;\n" \
    "                                centre+=h1*(i*.052+.045)+h1*h1*lean;\n" \
    "                                float offset=abs(line-centre);\n" \
    "                                float w=(.052+.034*seed)*(.45+.65*sin(3.14*min(1.,h1)))*(1.-h1*h1);\n" \
    "                                float aa=clamp(.97*pitch,.008,.075);\n" \
    "                                float tip=(1.-smoothstep(w-aa,w+aa,offset))*(1.-smoothstep(.75,1.,h1));\n" \
    "                                if(tip>tuft){\n" \
    "                                    tuft=tip;\n" \
    "                                    crown=(.41+1.53*smoothstep(.04,.77,h1))*(.8+.43*f);\n" \
    "                                }\n" \
    "                            }\n" \
    "                        }\n" \
    "                        tuft*=smoothstep(.04,.32,spread);\n" \
    "                        vec3 tips=turfLight*vec3(1.09,1.23,.66)*crown;                        result=vec4(mix(wood,tips,tuft*t),0.);\n" \
    "                        return;\n" \
    "                    }\n" \
    "                }\n" \
    "            }\n" \
    "        }\n" \
    "    }    \n" \
    "    bool flatLawn=false;\n" \
    "    if(enabledMeadow && kind==5. && tag==1u && abs(ng.y)>.96 && z>0. && h.w>0. && day>0.){\n" \
    "        // A wide, flat patch must support the plane across multiple samples.\n" \
    "        // Tolerate one obstruction such as a nearby taller grass blade.\n" \
    "        const ivec2 offset[4]=ivec2[4](ivec2(4,0),ivec2(-4,0),ivec2(0,4),ivec2(0,-4));\n" \
    "        int votes=0;\n" \
    "        for(int i=0;i<4;i++){\n" \
    "            ivec2 q=clamp(p+offset[i],ivec2(0),size-1);\n" \
    "            float dz=texelFetch(depthNow,q,0).r-z-dot(vec2(q-p),depthSlope);\n" \
    "            votes+=int(abs(dz)*d<.042*z);\n" \
    "        }\n" \
    "        flatLawn=votes>=3;\n" \
    "    }\n" \
    "    if(enabledMeadow && (kind==3. || flatLawn) && z>0. && h.w>0. && day>0.){\n" \
    "        vec3 base=texelFetch(pigments,p,0).rgb;\n" \
    "        float grass=smoothstep(.22,.44,1.-base.b/max(.05,base.g))*smoothstep(-.02,.04,base.g-base.r);\n" \
    "        grass*=smoothstep(.32,.68,abs(ng.y));\n" \
    "        if(grass>0.){\n" \
    "            // No mesh-local UV or screen-space rotation. Both paths sample\n" \
    "            // exactly the same hand at a boundary. Slope stays in world units.\n" \
    "            vec2 ground=vec2(point.z,-point.x);\n" \
    "            \n" \
    "            // The brushes always have the same size in the world. The fine\n" \
    "            // layer falls away as it becomes smaller than a screen pixel.\n" \
    "            vec2 site=mat2(.5592,.8290,-.8290,.5592)*ground;\n" \
    "            site+=1.46*(vec2(wash(ground*.043),wash(ground*.051+31.7))-.5);\n" \
    "            vec2 px=mat2(.5592,.8290,-.8290,.5592)*vec2(dx.z,-dx.x);\n" \
    "            vec2 py=mat2(.5592,.8290,-.8290,.5592)*vec2(dy.z,-dy.x);\n" \
    "            vec2 major=dot(px,px)>dot(py,py)?px:py;\n" \
    "            float radius=max(min(length(px),length(py)),length(major)*.31);\n" \
    "            float small=1.-smoothstep(6.5,15.,d);\n" \
    "            float tall=smoothstep(18.,39.,d);\n" \
    "            vec3 bands=vec3(small,1.-small-tall,tall);\n" \
    "            bands/=max(.80,length(bands));\n" \
    "            \n" \
    "            float fibre=0., support=0.;\n" \
    "            for(int k=0;k<3;k++){\n" \
    "                if(bands[k]<.001)continue;\n" \
    "                float period=k==0?2.16:(k==1?5.9:15.2);\n" \
    "                float lod=log2(max(.001,radius*2046./period));\n" \
    "                vec3 f=clamp(vec3(lod)-vec3(.2,1.6,3.0),0.,1.);\n" \
    "                vec4 weight=vec4(1.-f.x,f.x-f.y,f.y-f.z,f.z);\n" \
    "                vec4 levels=vec4(0.);\n" \
    "                for(int j=0;j<3;j++){\n" \
    "                    vec2 uv=fract((site+major*float(j-1)*.32)/period);\n" \
    "                    levels+=textureLod(grassMap,(uv*2046.+1.)/2048.,0.);\n" \
    "                }\n" \
    "                float cover=bands[k]*(1.-smoothstep(4.05,5.55,lod));\n" \
    "                fibre+=(dot(levels/3.,weight)-.50)*cover;\n" \
    "                \n" \
    "                support+=cover;\n" \
    "            }\n" \
    "            float amount=grass*sat(fieldStrength()*strength*day)*(1.-smoothstep(68.,126.,d));\n" \
    "            // Keep the traced light, GI, contact and existing relief. Attenuate\n" \
    "            // only the source albedo's own contrasting stipple on the turf.\n" \
    "            float grain=clamp((luminance(base)-.302)*2.65,-.26,.26)*sat(support);\n" \
    "            // Find a local foot of dark bark. Never project an actor's outline or a\n" \
    "            // distant trunk onto foreground meadow, even when silhouettes overlap.\n" \
    "            float pitch=max(.002,min(length(dx),length(dy)));\n" \
    "            float nearBark=0., flare=0.;\n" \
    "            float footRadius=clamp(.54/pitch,4.,48.);\n" \
    "            if(d<80.){\n" \
    "                for(int i=0;i<5;i++){\n" \
    "                    vec2 dir=vec2(float(i-2)*.49,-1.);\n" \
    "                    ivec2 q=p+ivec2(round(dir*footRadius*.59));\n" \
    "                    if(any(lessThan(q,ivec2(0)))||any(greaterThanEqual(q,size)))continue;\n" \
    "                    if(kindOf(texelFetch(profile,q,0))!=1.)continue;\n" \
    "                    vec3 bark=texelFetch(pigments,q,0).rgb;\n" \
    "                    if(bark.r<.117||bark.r>.338||bark.g>bark.r+.018||texelFetch(profile,q,0).g>=.315)continue;\n" \
    "                    float tz=texelFetch(depthNow,q,0).r;\n" \
    "                    if(tz<=0.||abs(tz-texelFetch(depthBefore,q,0).r)>max(.000001,tz*.0001))continue;\n" \
    "                    vec4 rel=pc.relative*vec4(((vec2(q)+.5)/vec2(size)*2.-1.)*vec2(1,-1),tz,1.);\n" \
    "                    vec3 span=rel.xyz/max(rel.w,1.e-7)-delta;\n" \
    "                    float supportBark=(1.-smoothstep(.20,.99,length(span)))*smoothstep(-.05,.095,span.y);\n" \
    "                    if(supportBark<=0.||!barkArea(q,size,bark,d,tz))continue;\n" \
    "                    nearBark=max(nearBark,supportBark);\n" \
    "                    flare+=supportBark*.24;\n" \
    "                }\n" \
    "            }\n" \
    "            float socket=sat(nearBark*.67+flare*.94);\n" \
    "            float buttress=socket*smoothstep(.31,.77,wash(point.xz*4.9+point.y*.9));\n" \
    "            // Project a short curved grass segment from its rooted position in\n" \
    "            // the turf tangent plane. World-space roots persist across camera\n" \
    "            // motion. No raster offset outside the visible receiving surface.\n" \
    "            mat2 groundBasis=mat2(dx.xz,dy.xz);\n" \
    "            vec3 v=-delta/max(.001,d);\n" \
    "            vec3 face=ng*sign(ng.y);\n" \
    "            float den=dot(v,face);\n" \
    "            float strokes=0.,shins=0.;\n" \
    "            if(abs(determinant(groundBasis))>.00000001&&den>.028&&d<81.){\n" \
    "                mat2 toPixel=inverse(groundBasis);\n" \
    "                const float S=.39;\n" \
    "                vec2 roots=point.xz/S;\n" \
    "                \n" \
    "                float growth=.72+.38*wash(point.xz*.84)+.6*socket;\n" \
    "                vec2 sweep=normalize(vec2(.12+.88*(wash(point.xz*.61)-.5),1.));\n" \
    "                for(int j=0;j<4;j++){\n" \
    "                    vec2 cell=floor(roots-.5)+vec2(j&1,j>>1);\n" \
    "                    float seed=hash2(cell+61.);\n" \
    "                    vec2 pos=cell+vec2(.5)+vec2(hash2(cell+97.),seed)*.72-.36;\n" \
    "                    float rise=(.053+.066*hash2(cell+47.))*growth;\n" \
    "                    vec2 lay=sweep*(.143+.15*seed);\n" \
    "                    vec2 lift=-v.xz*(rise*face.y/max(.119,den));\n" \
    "                    vec2 axis=toPixel*(lift+lay);\n" \
    "                    float length1=max(.01,length(axis));\n" \
    "                    vec2 axisX=axis/length1;\n" \
    "                    vec2 axisY=vec2(-axisX.y,axisX.x);\n" \
    "                    vec2 loc=toPixel*((roots-pos)*S);\n" \
    "                    float shift=dot(loc,axisX)/length1;\n" \
    "                    float y1=dot(loc,axisY);\n" \
    "                    float act=1.-smoothstep(.73,.98,max(abs(roots.x-cell.x-.5),abs(roots.y-cell.y-.5)));\n" \
    "                    float brush=min(4.,.017/pitch)*(.67+.53*hash2(cell+83.));\n" \
    "                    float cut=dot(toPixel*lift,axisY)*.23;\n" \
    "                    for(int i=0;i<3;i++){\n" \
    "                        float f=float(i)-1.;\n" \
    "                        float u=(shift-.13*f+.04)*(.85+.42*hash2(cell+float(i)*17.));\n" \
    "                        float bell=max(0.,1.-4.*(u-.5)*(u-.5));\n" \
    "                        float bend=bell*(cut+f*.72*brush+brush*(seed-.33)*1.44);\n" \
    "                        float sep=abs(y1-f*brush*(2.85+1.3*seed+u)-bend);\n" \
    "                        float width=brush*(.11+.77*bell)*(1.32-.81*u);\n" \
    "                        float tip=smoothstep(.02,.30,bell)*(1.-smoothstep(width-.68,width+.68,sep));\n" \
    "                        float mark=tip*act*min(1.,brush*1.8)*smoothstep(1.3,4.2,length1);\n" \
    "                        strokes=max(strokes,mark*(.72+.35*seed)*(.45+.65*u));\n" \
    "                        shins=max(shins,mark*(1.-u)*(1.-u));\n" \
    "                    }\n" \
    "                }\n" \
    "            }\n" \
    "            float lip=strokes*(.52+.32*wash(point.xz*.78)+.43*socket)-.20*shins;\n" \
    "            float body=(1.-1.04*grain)-.21*socket-.39*buttress;\n" \
    "            vec3 tint=vec3(body)+vec3(1.25,1.,.71)*(clamp(fibre*.62,-.13,.32)+lip);\n" \
    "            tint*=vec3(1.018,1.006,1.018);\n" \
    "if(pc.options.y<=-4096. && den>.018 && d<106.){\n" \
    "                float correction=dot(groundOffset(),depthSlope);\n" \
    "                vec4 supportH=h+pc.relative[2]*correction;\n" \
    "                vec2 rooted=pc.eye.xz+supportH.xz/max(supportH.w,1.e-7);\n" \
    "                vec2 flow=normalize(vec2(.20+1.03*(wash(rooted*.54)-.5),1.));\n" \
    "                vec3 pile=vec3(0.);\n" \
    "                float closeWeight=1.-smoothstep(6.5,13.,d);\n" \
    "                float farWeight=smoothstep(21.,41.,d);\n" \
    "                vec3 share=vec3(closeWeight,1.-closeWeight-farWeight,farWeight);\n" \
    "                for(int tier=0;tier<3;tier++){\n" \
    "                    if(share[tier]<.001)continue;\n" \
    "                    float spacing=tier==0?.152:tier==1?.352:.72;\n" \
    "                    pile+=share[tier]*napField(rooted,v,den,flow,spacing,dx.xz,dy.xz);\n" \
    "                }\n" \
    "                float brightness=clamp(.98*pile.x-.59*pile.y+.024*pile.z,-.29,.66);\n" \
    "                vec3 tuft=vec3(body)+vec3(1.04,.99,.87)*clamp(.15*fibre,-.06,.12);\n" \
    "                tuft+=vec3(1.13,1.02,.76)*brightness+.17*lip;\n" \
    "                float cover=smoothstep(.018,.083,den)*(1.-smoothstep(72.,106.,d));\n" \
    "                tint=mix(tint,tuft,cover);\n" \
    "            }\n" \
    "            result=vec4(scene*mix(vec3(1.),max(tint,vec3(.30)),amount),0.);            return;\n" \
    "        }\n" \
    "    }\n" \
    "    float inkPower=mod(weights,256.)/255.;\n" \
    "    float landPower=mod(floor(weights/256.),256.)/255.;\n" \
    "    float scrubPower=mod(floor(weights/65536.),64.)/63.;\n" \
    "    bool ridge=kind==2.&&weights>=4194304.;\n" \
    "    float ink=0.;\n" \
    "    // Leave the night exposure and light pools alone. Only put ink\n" \
    "    // on lit edges, never raise the shadow floor to reveal a line.\n" \
    "    float nightInk=preserve?.52*night*smoothstep(.018,.11,y)*(1.-smoothstep(.48,.91,y)):0.;\n" \
    "    if(actor&&!glint&&z>0.&&h.w>0.&&y>.015625&&inkPower>0.)\n" \
    "        ink=inkCoverage(p,size,z,m,d,late,sat(inkPower*strength*pc.options.z*(day+nightInk)),!originalPaint);\n" \
    "    if(inkAudit){\n" \
    "        result=vec4(ink,float(tag)/255.,late?1.:actor?.6:water?.31:0.,1.);\n" \
    "        if(actor||water||z<=0.)return;\n" \
    "    }\n" \
    "    if(glint||(h.w<=0.&&z>0.)||y<=.015625)return;\n" \
    "    if(day<=0.){\n" \
    "        if(water||z<=0.||nightInk<=0.)return;\n" \
    "        if(actor){result=vec4(layInk(scene,ink),0.);return;}\n" \
    "        if(landPower<=0.||(kind!=1.&&kind!=2.&&kind!=4.))return;\n" \
    "        float penWeight=kind==1.?1.:kind==2.?pc.rock:.86*fieldStrength();\n" \
    "        float line=landEdge(p,size,z,m,kind,d,ridge)*penWeight*landPower;\n" \
    "        float cover=sat(line*nightInk*strength);\n" \
    "        if(inkAudit){result.r=cover;return;}\n" \
    "        if(cover>0.)result=vec4(scene*(1.-cover)*(1.-cover),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if(kind==8.&&!water){\n" \
    "        if(late)result=vec4(layInk(scene,ink),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if(late){\n" \
    "        // Work from the actual forward color. In particular, never\n" \
    "        // apply the ground albedo or its brush strokes to a crest.\n" \
    "        float value=sqrt(y);\n" \
    "        float b=value*5.5;\n" \
    "        float plane=(floor(b)+smoothstep(.26,.74,fract(b)))/5.5;\n" \
    "        vec3 hue=max(vec3(0),mix(vec3(y),scene,1.11));\n" \
    "        hue*=y/max(.001,luminance(hue));\n" \
    "        float w=sat(pc.options.z*day*strength)*(1.-smoothstep(.94,1.15,value));\n" \
    "        vec3 layer=mix(scene,hue*clamp(plane/value,.90,1.065),w);\n" \
    "        result=vec4(layInk(layer,ink),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    float air=sat(skyMix);\n" \
    "    // Work in square-root light. These anchors include the display shoulder\n" \
    "    // of the daylight PT pipeline. Keep metering and all later passes intact.\n" \
    "    vec3 src=sqrt(max(scene,vec3(0)));\n" \
    "    if(water){\n" \
    "        if(!sheet)return;\n" \
    "        // Transfer reflected sky and terrain into the same daylight\n" \
    "        // palette without replacing their traced silhouettes or glints.\n" \
    "        float value=luminance(src);\n" \
    "        float sky=smoothstep(.02,.18,src.b-src.r);\n" \
    "        float lit=smoothstep(.40,.98,value);\n" \
    "        vec3 blue=mix(vec3(.12,.25,.36),vec3(.39,.89,.98),smoothstep(.0,.69,value));\n" \
    "        vec3 glaze=mix(blue,vec3(1.13,1.08,1.04),lit);\n" \
    "        vec3 pool=mix(src,glaze,(.29+.17*sky)*smoothstep(.01,.19,value));\n" \
    "        vec3 c=fall?cascade(src,point,fallNormal,footprint):mix(src,pool,.29);\n" \
    "        float hold=1.-smoothstep(.91,1.24,value);\n" \
    "        result=vec4(compose(scene,c,strength*day*pc.waterMix*hold,1.),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if(z<=0.){\n" \
    "        vec3 sky=cloudWash(src,sqrt(y));\n" \
    "        result=vec4(compose(scene,sky,strength*day*air,1.),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if(kind==0.||(kind<6.&&y>1.8))return;\n" \
    "    vec3 c=src;\n" \
    "    float value=sqrt(max(y,0.));\n" \
    "    float keep=1.-smoothstep(.94,1.30,value);\n" \
    "    if(kind>=6.){\n" \
    "        c=paintActor(p,size,z,m,src,value,d);\n" \
    "        float actorWeight=pc.options.z*day*strength*(1.-smoothstep(1.02,1.30,value));\n" \
    "        // Bound local contrast around PT, including in the darkest\n" \
    "        // diffuse bands. Do not feed the result back to the light meter.\n" \
    "        float mid=smoothstep(.015625,.037,y);\n" \
    "        vec3 band=c*c;\n" \
    "        band*=min(1.,y*(1.+.71*mid)/max(.00001,luminance(band)));\n" \
    "        result=vec4(layInk(mix(scene,band,mid*sat(actorWeight)),ink),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    float fog=smoothstep(24.,296.,d);\n" \
    "    float slope=1.-smoothstep(.65,.97,abs(ng.y));\n" \
    "    float stone=kind==2.?(.75+.25*slope)*smoothstep(2.,11.,d)*pc.rock:0.;\n" \
    "    float field=(kind==3.||kind==4.||kind==5.)?fieldStrength():0.;\n" \
    "    vec3 dye=texelFetch(pigments,p,0).rgb;\n" \
    "    // Let close masonry keep its normal-map grain. Favor horizontal\n" \
    "    // caps and pavers, with a gentler correction on vertical faces.\n" \
    "    float nearFinish=kind==1.?(1.-smoothstep(9.,19.,d))*mix(.32,1.,smoothstep(.62,.91,abs(ng.y))):0.;\n" \
    "    // The ground class also includes snow and far silhouettes. Only\n" \
    "    // reduce the repeating strokes on nearby warm earth and sand.\n" \
    "    float earthFinish=kind==4.?smoothstep(.035,.14,dye.r-dye.b)*(1.-smoothstep(14.,42.,d)):0.;\n" \
    "    if(preserve&&field>0.&&kind!=4.&&dye.g>max(dye.r,dye.b)){\n" \
    "        // The turf fallback also accepts glazed mint tiles. Use their\n" \
    "        // authored blue/green balance, independent of PT and weather.\n" \
    "        // Keep the original label so we never draw leaf outlines.\n" \
    "        float green=(dye.g-dye.b)/max(.04,dye.g);\n" \
    "        field*=max(smoothstep(.19,.33,green),smoothstep(68.,100.,d));\n" \
    "    }\n" \
    "    float key=keyFor(m,kind);\n" \
    "    if(stone>0.||field>0.||kind==1.){\n" \
    "        float radius=mix(4.5,9.,smoothstep(18.,130.,d))*float(size.y)/1080.;\n" \
    "        vec4 avg=gatherWash(p,z,kind,radius,scene,key);\n" \
    "        // Keep broad rock and ground values together. The material and\n" \
    "        // depth tests in both rings protect narrow objects in front.\n" \
    "        if(stone>0.||field>0.){\n" \
    "            vec4 broad=gatherWash(p,z,kind,radius*2.7,scene,key);\n" \
    "            avg=mix(avg,broad,.51*stone+.31*field);\n" \
    "        }\n" \
    "        float washAmount=sat(.98*stone+.88*field+(kind==1.?.57:0.));\n" \
    "        washAmount*=1.-.78*nearFinish-.27*earthFinish;\n" \
    "        c=sqrt(max(vec3(0),mix(scene,avg.rgb,washAmount)));\n" \
    "        key=mix(key,avg.a,washAmount);\n" \
    "    }\n" \
    "    float stroke=0.;\n" \
    "    // Measure what the depth- and material-aware wash removed before\n" \
    "    // grading. Retain the source texture separately from the brushwork.\n" \
    "    vec3 washed=c;\n" \
    "    float light=smoothstep(.06,.64,key);\n" \
    "    float diffuse=luminance(c);\n" \
    "    // Give timber, masonry and chalk a common cast, keeping their own value.\n" \
    "    float grey=max(.085,m.g);\n" \
    "    float irradiance=diffuse/grey;\n" \
    "    float tone=.415+.237*smoothstep(.43,.62,irradiance)\n" \
    "                    +.385*smoothstep(.82,.99,irradiance)\n" \
    "                    +.29*smoothstep(1.12,1.29,irradiance);\n" \
    "    float colorWeight=smoothstep(.08,.26,m.g)*(1.-smoothstep(1.5,2.,irradiance));\n" \
    "    // Retain PT chromaticity and local shadow exposure. Group variations\n" \
    "    // of a single material without imposing a common bright grade.\n" \
    "    vec3 surface=mix(c,dye*irradiance,.19*colorWeight);\n" \
    "    float ratio=clamp(tone/max(.10,irradiance),.80,1.13);\n" \
    "    float finish=nearFinish*smoothstep(.24,.48,diffuse);\n" \
    "    ratio=mix(ratio,1.,.75*finish);\n" \
    "    vec3 matte=surface*mix(1.,ratio,.55*colorWeight);\n" \
    "    matte*=mix(vec3(1.01,.993,.983),vec3(1.016,1.,.981),light);\n" \
    "    if(stone>0.){\n" \
    "        vec3 cut=fold(point,footprint);\n" \
    "        float bank=wash(point.xz*.016+point.y*vec2(.015,-.012));\n" \
    "        float facets=(.46*cut.x+.31*cut.z+.19*(bank-.5))*slope;\n" \
    "        vec3 planes=rockPlane(uv,z,depthSlope,m.a,diffuse);\n" \
    "        key=mix(key,planes.x,.97);\n" \
    "        float distant=smoothstep(8.,65.,d);\n" \
    "        // Retain a bounded band of traced structure. No raw detail or\n" \
    "        // screen-space sharpening gets added back to the distant rock.\n" \
    "        float structure=clamp(planes.y-planes.z,-.047,.047);\n" \
    "        float broadValue=mix(diffuse,planes.y+structure*.10,mix(.65,.94,distant));\n" \
    "        // On nearby iron-rich walls, the low-poly face normal draws a\n" \
    "        // second, false shadow across continuous sunlit sandstone. Use\n" \
    "        // the traced light relative to the local rock reflectance.\n" \
    "        float sandstone=smoothstep(.08,.19,dye.r-dye.b)*smoothstep(.045,.12,dye.r-dye.g)\n" \
    "                        *(1.-smoothstep(80.,160.,d));\n" \
    "        key=mix(key,.60*smoothstep(.57,1.58,broadValue/grey),sandstone);\n" \
    "        float paintLight=key+.10*(broadValue-.44)+facets;\n" \
    "        float face=smoothstep(.187,.279,paintLight);\n" \
    "        float sun=smoothstep(.49,.57,paintLight);\n" \
    "        // A slate face keeps its grey, sandstone keeps its iron reds.\n" \
    "        // Separate the paint value from the stone hue so the lines can\n" \
    "        // read clearly without recolouring the whole cliff into shadow.\n" \
    "        vec3 nativeHue=mix(c/max(.001,diffuse),dye/grey,.08*colorWeight);\n" \
    "        vec3 lightHue=mix(vec3(1.012,.979,.954),vec3(1.173,1.013,.823),sun);\n" \
    "        vec3 pigment=mix(nativeHue,lightHue,.34+.21*face);\n" \
    "        // A broken, shadowed plane beside each fissure, broadening\n" \
    "        // near the foot. The cut is world-locked, like the texture.\n" \
    "        float relief=.32*cut.x+.38*cut.z+.058*(bank-.5);\n" \
    "        stroke=sat(stone)*slope*mix(.16,.49,distant)*cut.y;\n" \
    "        float reliefLight=.837+.155*face+.128*sun+relief;\n" \
    "        float pigmentValue=broadValue*clamp(reliefLight,.755,1.18);\n" \
    "        float band=floor(pigmentValue*6.4);\n" \
    "        float terrace=(band+smoothstep(.20,.80,fract(pigmentValue*6.4)))/6.4;\n" \
    "        vec3 stoneColor=pigment*mix(pigmentValue,terrace,.52);\n" \
    "        if(textureSize(stoneMap,0).x>1){\n" \
    "            // Nearby walls need shorter planes than a distant ridge.\n" \
    "            // Crossfade *values*, never move UVs as the camera travels.\n" \
    "            float pixel=1.35*d/float(size.y);\n" \
    "            float nearWall=1.-smoothstep(42.,92.,d);\n" \
    "            float shape=stonePattern(point,pixel);\n" \
    "            if(nearWall>0.)shape=mix(shape,stonePattern(point*3.6,pixel*3.6),.85*nearWall);\n" \
    "            float faceValue=smoothstep(-.47,-.28,shape)*.43+.32*smoothstep(-.11,.07,shape)+.25*smoothstep(.31,.43,shape);\n" \
    "            float tone=mix(shape,(faceValue-.64)*1.46,.69);\n" \
    "            // Group local pigment by the visible light on the face. Keep\n" \
    "            // cast-shadow boundaries and the hue of ochre and iron rock.\n" \
    "            float valuePlane=.258+.109*face+.132*sun;\n" \
    "            float grouped=mix(broadValue,clamp(valuePlane,.79*broadValue,1.18*broadValue),.65);\n" \
    "            float warm=smoothstep(.043,.195,nativeHue.r-nativeHue.b);\n" \
    "            vec3 tint=mix(vec3(1.014,.996,.993),vec3(1.18,1.,.817),face);\n" \
    "            tint=mix(tint,vec3(1.30,.945,.702),warm*.52);\n" \
    "            vec3 hue=mix(nativeHue,tint,.62);\n" \
    "            hue/=max(.1,luminance(hue));\n" \
    "            float planeLight=(.982+.46*relief+.09*sun)*(1.+tone*.345);\n" \
    "            if(ridge){\n" \
    "                // Tie mineral colour to the same broad shapes as the ink.\n" \
    "                // Keep lit and shadowed stone at their own traced values.\n" \
    "                float planeMask=smoothstep(-.24,.25,tone);\n" \
    "                float shoulder=mix(-.11,.092,planeMask);\n" \
    "                float longFace=smoothstep(14.,55.,d)*(1.-smoothstep(.85,2.4,footprint));\n" \
    "                float amount=longFace*smoothstep(.22,.78,slope);\n" \
    "                vec3 mineralTint=mix(vec3(.949,.981,1.08),vec3(1.09,1.,.876),planeMask);\n" \
    "                vec3 colored=hue*mineralTint;\n" \
    "                hue=mix(hue,colored/max(.12,luminance(colored)),amount);\n" \
    "                float fissure=smoothstep(.57,.84,-shape);\n" \
    "                stroke=max(stroke,.38*fissure*amount);\n" \
    "                planeLight*=1.+amount*shoulder;\n" \
    "            }\n" \
    "            stoneColor=mix(stoneColor,hue*grouped*planeLight,.92);\n" \
    "            stroke=max(stroke,.29*smoothstep(.68,.87,-shape)*slope);\n" \
    "        }\n" \
    "        if(ridge){\n" \
    "            // Vary pigment across broad, world-locked rock planes. The\n" \
    "            // traced face determines whether they read as warm ochre,\n" \
    "            // iron or neutral umber. Preserve the local light value.\n" \
    "            float mineral=wash(vec2(point.x*.032+point.z*.018,point.y*.041-point.z*.009));\n" \
    "            float vein=smoothstep(.33,.69,.64*mineral+.36*bank+cut.x*.24);\n" \
    "            float exposure=smoothstep(.16,.60,.58*key+.42*broadValue+.075*cut.x);\n" \
    "            vec3 umber=mix(vec3(1.008,.985,1.034),vec3(1.126,.973,.919),vein);\n" \
    "            vec3 chalk=mix(vec3(1.146,1.015,.853),vec3(1.32,.971,.681),vein);\n" \
    "            vec3 hue=mix(umber,chalk,exposure);\n" \
    "            float value=luminance(stoneColor);\n" \
    "            float earth=smoothstep(.025,.184,nativeHue.r-nativeHue.b);\n" \
    "            float gain=(.26+.42*earth)*smoothstep(3.,28.,d);\n" \
    "            stoneColor=mix(stoneColor,hue*(value/luminance(hue)),gain);\n" \
    "        }\n" \
    "        // Keep the brushwork within the lit or shaded value family.\n" \
    "        // Leave the stronger plane grouping on distant ridges intact.\n" \
    "        float value=max(.001,luminance(stoneColor));\n" \
    "        vec3 localHue=mix(stoneColor/value,nativeHue,.66);\n" \
    "        float change=value/max(.01,broadValue)-1.;\n" \
    "        float localValue=broadValue*(1.+.65*change/(1.+3.*abs(change)));\n" \
    "        if(preserve){\n" \
    "            // Return a bounded part of the detail removed by the wash.\n" \
    "            // Fade before the fine strata become subpixel at range.\n" \
    "            float detail=clamp(luminance(src)-broadValue,-.050,.050);\n" \
    "            localValue+=.52*detail*(1.-smoothstep(54.,104.,d));\n" \
    "        }\n" \
    "        stoneColor=mix(stoneColor,localHue*localValue,sandstone);\n" \
    "        c=mix(matte,stoneColor,sat(stone));\n" \
    "    }else if(field>0.){\n" \
    "        float grass=kind==4.?0.:1.;\n" \
    "        float leaf=kind==5.?1.:0.;\n" \
    "        vec2 ground=mat2(.84,.543,-.543,.84)*point.xz;\n" \
    "        float daub=wash(ground*vec2(.55,.88)+point.y*.23);\n" \
    "        float fine=wash(ground*vec2(1.7,4.2)+daub*1.1+point.y*.7);\n" \
    "        float brush=mix(.50,smoothstep(.40,.60,daub*.61+.39*fine),mix(.46,1.,grass));\n" \
    "        brush=mix(brush,.50,smoothstep(.15,.55,footprint));\n" \
    "        float width=mix(.236,.47,grass);\n" \
    "        float marks=brushPatch(ground,width,footprint);\n" \
    "        marks+=.37*brushPatch(ground.yx-vec2(.11,.095),width*.71,footprint);\n" \
    "        marks*=mix(.42,.91,grass)*smoothstep(.048,.276,abs(fine-.49));\n" \
    "        // Use the game's local soil and grass hue. Keep broad groups of\n" \
    "        // dabs coherent as the camera moves by anchoring them in world space.\n" \
    "        vec3 green=mix(vec3(.665,1.,.594),vec3(1.065,1.,.414),brush);\n" \
    "        vec3 sand=mix(vec3(1.01,.895,.795),vec3(1.22,1.,.765),brush);\n" \
    "        vec3 pigment=mix(sand,green,grass);\n" \
    "        pigment*=diffuse/max(.08,luminance(pigment));\n" \
    "        // Cutout shaders include autumn leaves, petals and orange\n" \
    "        // berries. Never convert warm vegetation to green.\n" \
    "        float foliageGreen=smoothstep(.00,.09,dye.g-max(dye.r,dye.b));\n" \
    "        vec3 groundColor=mix(c,pigment,mix(.47,.67,grass)*mix(1.,foliageGreen,leaf));\n" \
    "        float dab=(brush-.5)*mix(.34,.48,grass);\n" \
    "        float group=wash(point.xz*.87+point.y*.39);\n" \
    "        float valueBand=diffuse*.66+.24*key+.10*group;\n" \
    "        float paintBand=.8+.24*smoothstep(.22,.31,valueBand)+.14*smoothstep(.49,.57,valueBand);\n" \
    "        dab+=grass*(paintBand-1.)*.60;\n" \
    "        float strokeSign=mix(-.36,.21,smoothstep(.35,.52,brush));\n" \
    "        // Keep the shapes large as the camera retreats across a meadow.\n" \
    "        float tuft=wash(ground*vec2(1.26,.87)+fine*.19);\n" \
    "        float base=diffuse*7.2;\n" \
    "        float stepTone=(floor(base)+smoothstep(.28,.72,fract(base)))/7.2;\n" \
    "        float pop=clamp(stepTone/max(.11,diffuse),.87,1.12);\n" \
    "        groundColor*=1.+(dab+strokeSign*marks*(1.-leaf))*(1.-.55*earthFinish);\n" \
    "        groundColor*=mix(1.,pop,mix(.36,.68,grass)*(1.-.54*earthFinish));\n" \
    "        groundColor*=1.+(smoothstep(.38,.595,tuft)-.5)*grass*.104;\n" \
    "        groundColor*=mix(vec3(1.),vec3(.93,.905,.815),grass*mix(1.,foliageGreen,leaf));\n" \
    "        if(kind==4.){\n" \
    "            // Sunlit earth can carry a golden wash without lifting\n" \
    "            // the actor or the ambient floor in a cast shadow.\n" \
    "            float dry=smoothstep(.055,.185,dye.r-dye.b)*smoothstep(.18,.62,key);\n" \
    "            vec3 ochre=vec3(1.21,1.02,.746)*diffuse;\n" \
    "            groundColor=mix(groundColor,ochre,.56*dry);\n" \
    "            // Keep the value of the brush marks but recover the traced\n" \
    "            // chroma before adding the independent gravel and turf.\n" \
    "            float tint=.86*earthFinish*smoothstep(.035,.16,diffuse);\n" \
    "            groundColor=mix(groundColor,washed*(luminance(groundColor)/max(.02,diffuse)),tint);\n" \
    "            if(!originalPaint&&textureSize(earthMap,0).x>1&&d<68.){\n" \
    "                float warm=smoothstep(.130,.245,dye.r-dye.b)*smoothstep(.043,.120,dye.r-dye.g);\n" \
    "                float body=smoothstep(.36,.52,dye.r)*(1.-smoothstep(.748,.858,dye.r));\n" \
    "                float amount=warm*body*smoothstep(.49,.81,abs(ng.y))*(1.-smoothstep(37.,68.,d));\n" \
    "                if(amount>0.){\n" \
    "                    vec2 site=ground/9.3;\n" \
    "                    vec4 pigment4=textureLod(earthMap,fract(site),0.)-vec4(128./255.);\n" \
    "                    float lod=clamp(log2(max(.001,footprint*2048./9.3)),0.,3.);\n" \
    "                    vec3 f=clamp(vec3(lod)-vec3(0.,1.,2.),0.,1.);\n" \
    "                    float rock=mix(mix(mix(pigment4.r,pigment4.g,f.x),pigment4.b,f.y),pigment4.a,f.z);\n" \
    "                    float band=amount*(1.-smoothstep(.028,.085,footprint));\n" \
    "                    groundColor*=1.+band*clamp(rock*1.48,-.34,.32);\n" \
    "                }\n" \
    "            }\n" \
    "            // A white alpha channel leaves soil unchanged. Filter short\n" \
    "            // pigment marks out at grazing incidence and at distance.\n" \
    "            if(textureSize(stoneMap,0).x>1&&dry>0.){\n" \
    "                vec2 flow=vec2(wash(ground*.075),wash(ground.yx*.073));\n" \
    "                vec2 coord=fract(ground*vec2(.068,.086)+.18*flow);\n" \
    "                if(scrubPower>0.)coord=fract(ground*vec2(.105,.129)+.22*flow)*vec2(1.,.5);\n" \
    "                float speck=1.-textureLod(stoneMap,coord,0.).a;\n" \
    "                float clear=1.-smoothstep(.056,.245,footprint);\n" \
    "                float density=wash(ground*.17+point.y*.115);\n" \
    "                float cover=dry*clear*smoothstep(.22,.57,density)*(1.-.48*earthFinish);\n" \
    "                groundColor*=1.-vec3(.22,.29,.34)*cover*speck;\n" \
    "                // Optional split alpha. The lower half holds a second\n" \
    "                // seamless field of painted tufts. Keep it anchored in\n" \
    "                // the soil and let distant marks merge into broad patches.\n" \
    "                if(scrubPower>0.){\n" \
    "                    float soil=(1.-smoothstep(.435,.54,grey))*smoothstep(.17,.28,grey);\n" \
    "                    vec2 bankUV=vec2(ground.y,-ground.x-.68*point.y);\n" \
    "                    vec2 turfUV=fract(bankUV*vec2(.143,.079)+flow.yx*.115);\n" \
    "                    float blades=1.-textureLod(stoneMap,vec2(turfUV.x,.5+.5*turfUV.y),0.).a;\n" \
    "                    float scatter=wash(ground*.392+flow+point.y*.13);\n" \
    "                    float broad=smoothstep(.55,.74,.56*scatter+.44*density);\n" \
    "                    float clump=blades*(1.-smoothstep(.029,.125,footprint))*smoothstep(.32,.54,density);\n" \
    "                    float soilMix=scrubPower*dry*soil*(1.-smoothstep(.16,.42,footprint));\n" \
    "                    float mottling=smoothstep(.38,.62,.65*daub+.35*fine);\n" \
    "                    float moss=broad*(.22+.41*mottling)*(.5+.5*slope);\n" \
    "                    vec3 straw=vec3(.928,.883,.465)*diffuse;\n" \
    "                    groundColor=mix(groundColor,straw,soilMix*sat(1.4*clump+moss));\n" \
    "                    groundColor*=1.-.25*soilMix*clump;\n" \
    "                }\n" \
    "            }\n" \
    "        }\n" \
    "        // Shape the existing leaf pigment with a scalar. A separate shadow\n" \
    "        // palette would tint the whole shaded side of sunlit evergreens.\n" \
    "        if(leaf>0.&&foliageGreen>0.){\n" \
    "            float body=max(.08,diffuse);\n" \
    "            float lightRatio=body/max(.12,grey);\n" \
    "            float level=.66*body+.19*min(1.,lightRatio*.57)+.15*key;\n" \
    "            float broken=(brush-.5)*(1.-smoothstep(.032,.15,footprint));\n" \
    "            float plane=level+broken*.085;\n" \
    "            float lightBand=smoothstep(.251,.329,plane);\n" \
    "            float sunBand=smoothstep(.431,.508,plane);\n" \
    "            float stepLight=body*5.7;\n" \
    "            float brushValue=(floor(stepLight)+smoothstep(.23,.77,fract(stepLight)))/5.7;\n" \
    "            float ratio=clamp(brushValue/body,.83,1.14);\n" \
    "            float shaped=mix(1.,ratio,.73)*(.874+.086*lightBand+.049*sunBand);\n" \
    "            float gate=foliageGreen*(1.-smoothstep(.6,.95,body));\n" \
    "            groundColor*=mix(1.,shaped,.68*gate);\n" \
    "        }\n" \
    "        c=mix(matte,groundColor,sat(field));\n" \
    "        // Fade pigment, not the wash that filters distant LOD dithering.\n" \
    "        if(preserve)c=mix(c,washed,smoothstep(90.,260.,d));\n" \
    "    }else{\n" \
    "        float stepValue=diffuse*9.;\n" \
    "        float plane=(floor(stepValue)+smoothstep(.305,.695,fract(stepValue)))/9.;\n" \
    "        c=matte*mix(1.,clamp(plane/max(.09,diffuse),.86,1.09),mix(.69,.09,finish)*colorWeight);\n" \
    "    }\n" \
    "    vec3 horizon=vec3(1.01,.99,.968)*luminance(c);\n" \
    "    c=mix(c,horizon,.16*fog*air);\n" \
    "    c=max(c,vec3(0));\n" \
    "    // Dark pressure strokes are applied after the highlight limit so\n" \
    "    // they are still legible across both lit and shaded planes.\n" \
    "    vec3 painted=compose(scene,c,strength*keep*day,smoothstep(.03,.72,key));\n" \
    "    // Filtering may restore a dark texel next to a brighter texel\n" \
    "    // of the same rock. Keep the shadow toe and the scene meter.\n" \
    "    if(stone>0.){\n" \
    "        vec3 washLight=c*c;\n" \
    "        washLight*=min(1.,1.64*y/max(.00001,luminance(washLight)));\n" \
    "        float weight=sat(strength*day*keep*stone)*smoothstep(.016,.052,y);\n" \
    "        painted=mix(painted,washLight,weight);\n" \
    "    }\n" \
    "    if(preserve && day>0.){\n" \
    "        // Transfer relative contrast around the painted value. Do not\n" \
    "        // sharpen the final image or differentiate the contour itself.\n" \
    "        float loss=luminance(src)-luminance(washed);\n" \
    "        float distanceFade=1.-smoothstep(15.,kind==2.?116.:74.,d);\n" \
    "        float retain=kind==1.?mix(.91,.42,finish):kind==2.?.72:kind==4.?.86:kind==5.?.34:.54;\n" \
    "        float gate=1.-smoothstep(.085,.20,abs(loss));\n" \
    "        float amount=retain*distanceFade*gate*sat(strength*day*keep)*smoothstep(.018,.055,y);\n" \
    "        vec3 delta=src-washed;\n" \
    "        vec3 residual=clamp(mix(vec3(loss),delta,.48)/max(washed,vec3(.18)),vec3(-.16),vec3(.16));\n" \
    "        vec3 relief=1.+amount*residual;\n" \
    "        vec3 restored=painted*relief*relief;\n" \
    "        // Respect the original contrast ceiling at highlights and in\n" \
    "        // dark joints. Limit only the increment, not the broad planes.\n" \
    "        vec3 limit=max(scene,painted);\n" \
    "        painted=clamp(restored,min(scene,painted),limit);\n" \
    "    }\n" \
    "    float boundary=0.;\n" \
    "    if(landPower>0.&&(kind==1.||kind==2.||kind==4.)){\n" \
    "        float penWeight=kind==1.?1.:kind==2.?pc.rock:fieldStrength();\n" \
    "        boundary=landEdge(p,size,z,m,kind,d,ridge)*penWeight;\n" \
    "        if(kind==4.)boundary*=.86;\n" \
    "    }\n" \
    "    float mixPaint=strength*(day+nightInk)*keep*smoothstep(.015625,.045,y);\n" \
    "    boundary*=landPower;\n" \
    "    if(inkAudit){\n" \
    "        result.r=sat(max(stroke*landPower,boundary)*mixPaint);\n" \
    "        return;\n" \
    "    }\n" \
    "    float pressure=sat(max(stroke*landPower,boundary)*mixPaint);\n" \
    "    result=vec4(painted*(1.-pressure)*(1.-pressure),0.);\n" \
    "}\n" \
    "\n"

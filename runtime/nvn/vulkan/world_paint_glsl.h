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
    "layout(push_constant) uniform Params {\n" \
    "    mat4 relative;\n" \
    "    vec4 eye;\n" \
    "    uvec2 scene;float time;float night;\n" \
    "    uvec2 mesh;float spare;float rock;\n" \
    "    vec4 options;\n" \
    "} pc;\n" \
    "#define WORLD_MESH pc.mesh\n" \
    "#define WORLD_SCENE pc.scene\n" \
    "#define WORLD_IGNORE_WATER\n"

#define PAINT_PROFILE_GLSL \
    "layout(binding=0) uniform sampler2D dep;\n" \
    "layout(binding=1) uniform sampler2D normals;\n" \
    "layout(binding=2) uniform sampler2D base;\n" \
    "layout(binding=3) uniform usampler2D tags;\n" \
    "layout(binding=4) uniform sampler2D material;\n" \
    "layout(binding=5) uniform sampler2D visibility;\n" \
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
    "    if(metal>.12||a.a<.32)return;\n" \
    "    float kind=0.;\n" \
    "    if(tag==4u||tag==21u||tag==22u||tag==31u){\n" \
    "        kind=tag==21u?7.:6.;\n" \
    "    }else if(tag==1u||tag==0u){\n" \
    "        kind=1.;\n" \
    "        bool turf=a.g>max(a.r*1.04,a.b*1.16)&&a.g>.012;\n" \
    "        bool dirt=a.r>a.g*1.08&&a.g>a.b*1.12;\n" \
    "        if(tag==1u&&round(nr.a*255.)==254.&&!turf&&(!dirt||abs(g.y)<.89))kind=2.;\n" \
    "        else if(turf&&a.a>.56)kind=a.a>.985?3.:5.;\n" \
    "        else if(a.a>.985&&dirt)kind=4.;\n" \
    "    }\n" \
    "    // R material group, G perceptual reflectance, B visible direct\n" \
    "    // cosine, A visible geometric cosine.\n" \
    "    result=vec4(kind/8.,sqrt(dot(a.rgb,vec3(.2126,.7152,.0722))),key,clamp(dot(g,pc.sun.xyz)*vis,0.,1.));\n" \
    "}\n"

#define PAINT_WORLD_GLSL \
    "layout(location=0) out vec4 result;\n" \
    "const vec3 luma=vec3(.2126,.7152,.0722);\n" \
    "float sat(float v){return clamp(v,0.,1.);}\n" \
    "float luminance(vec3 c){return dot(c,luma);}\n" \
    "\n" \
    "float hash2(vec2 p){\n" \
    "    vec3 v=fract(p.xyx*vec3(.1031,.1030,.0973));\n" \
    "    v+=dot(v,v.yzx+33.33);\n" \
    "    return fract((v.x+v.y)*v.z);\n" \
    "}\n" \
    "float wash(vec2 p){\n" \
    "    vec2 i=floor(p),f=fract(p);\n" \
    "    f=f*f*(3.-2.*f);\n" \
    "    return mix(mix(hash2(i),hash2(i+vec2(1,0)),f.x),\n" \
    "               mix(hash2(i+vec2(0,1)),hash2(i+1.),f.x),f.y);\n" \
    "}\n" \
    "\n" \
    "// Irregular, gently leaning column boundaries. A long face can keep\n" \
    "// one uninterrupted value even when its original albedo has many flecks.\n" \
    "vec3 fold(vec3 p,float footprint){\n" \
    "    vec2 warp=vec2(wash(p.xz*.011+p.y*.021),wash(p.zx*.022-p.y*.014));\n" \
    "    vec2 q=(p.xz+warp*9.+p.y*vec2(.16,.095))/17.;\n" \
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
    "    float seed=hash2(vec2(min(id,next),max(id,next))*103.);\n" \
    "    float span=fract(p.y/(29.+seed*25.)+seed*4.);\n" \
    "    float pressure=smoothstep(.03,.46,span)*(1.-smoothstep(.59,.83,span));\n" \
    "    float taper=pressure*smoothstep(.25,.55,seed);\n" \
    "    float aa=clamp(footprint/17.,.001,.13);\n" \
    "    float width=mix(.005,.022,seed)*taper;\n" \
    "    float cut=(1.-smoothstep(max(0.,width-aa*.5),width+aa*.65,gap))*min(1.,width*1.6/aa)*taper;\n" \
    "    float plane=mix(.5*(id+next),id,smoothstep(0.,aa*1.3,gap))-.5;\n" \
    "    float lip=(1.-smoothstep(0.,.11+seed*.13,gap))*plane*pressure;\n" \
    "    return vec3(plane,cut,lip)*(1.-smoothstep(.8,2.7,footprint));\n" \
    "}\n" \
    "\n" \
    "float kindOf(vec4 m){return floor(m.r*8.+.5);}\n" \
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
    "        gate*=1.-smoothstep(.2,.8,abs(luminance(t)-luminance(c)));\n" \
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
    "    vec3 ink=mix(vec3(.59,.66,.92),vec3(1.05,1.02,.93),foam);\n" \
    "    ink=mix(ink,vec3(1.06,1.03,1.),mist*.72);\n" \
    "    ink*=.65+.35*smoothstep(0.,.56,v);\n" \
    "    return mix(src,ink,.80);\n" \
    "}\n" \
    "\n" \
    "\n" \
    "void main(){\n" \
    "    ivec2 p=ivec2(gl_FragCoord.xy), size=textureSize(hdr,0);\n" \
    "    vec3 scene=texelFetch(hdr,p,0).rgb;\n" \
    "    float z=texelFetch(depthNow,p,0).r,opaque=texelFetch(depthBefore,p,0).r;\n" \
    "    vec2 uv=gl_FragCoord.xy/vec2(size);\n" \
    "    vec4 h=pc.relative*vec4((uv*2.-1.)*vec2(1,-1),z,1.);\n" \
    "    vec3 delta=h.xyz/max(1.e-7,h.w);\n" \
    "    vec3 point=delta+pc.eye.xyz;\n" \
    "    vec3 dx=dFdx(delta),dy=dFdy(delta);\n" \
    "    float d=length(delta);\n" \
    "    float footprint=max(length(dx),length(dy));\n" \
    "    vec3 ng=cross(dx,dy);\n" \
    "    ng/=max(length(ng),1.e-9);\n" \
    "    vec4 m=texelFetch(profile,p,0);\n" \
    "    float kind=kindOf(m);\n" \
    "    float night=sat(pc.night),day=1.-night;\n" \
    "    float skyMix=pc.options.x;\n" \
    "    float strength=pc.eye.w;\n" \
    "    float y=luminance(scene);\n" \
    "    bool water=abs(z-opaque)>max(.000001,z*.0001);\n" \
    "    // Kind 7 blending uses alpha as the amount of the previous image to keep.\n" \
    "    result=vec4(scene,1.);\n" \
    "    vec3 fallNormal=vec3(0);\n" \
    "    bool fall=water&&z>0.&&h.w>0.&&abs(ng.y)<.99&&\n" \
    "        capturedWater(point,-normalize(delta),fallNormal)&&fallNormal.y*fallNormal.y<=.96;\n" \
    "    if(pc.options.w>0.){\n" \
    "        result=vec4(z<=0.?0.:log2(1.+d)/11.,abs(ng.y),fall?1.:water?.55:0.,1.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if((h.w<=0.&&z>0.)||day<=0.)return;\n" \
    "    float air=sat(skyMix);\n" \
    "    // Work in square-root light. These anchors include the display shoulder\n" \
    "    // of the daylight PT pipeline. Keep metering and all later passes intact.\n" \
    "    vec3 src=sqrt(max(scene,vec3(0)));\n" \
    "    if(water){\n" \
    "        if(fall&&air>0.){\n" \
    "            vec3 c=cascade(src,point,fallNormal,footprint);\n" \
    "            result=vec4(mix(scene,c*c,sat(strength*day*air)),0.);\n" \
    "        }\n" \
    "        return;\n" \
    "    }\n" \
    "    if(z<=0.){\n" \
    "        float vapor=smoothstep(.33,.86,sqrt(max(y,0.)));\n" \
    "        vec3 paper=mix(vec3(.68,.84,1.07),vec3(1.14,1.085,.99),vapor);\n" \
    "        vec3 sky=mix(src,paper,.80);\n" \
    "        result=vec4(mix(scene,sky*sky,sat(strength*day*air)),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    if(kind==0.||y>1.8)return;\n" \
    "    vec3 c=src;\n" \
    "    float value=sqrt(max(y,0.));\n" \
    "    float keep=1.-smoothstep(.80,1.3,value);\n" \
    "    if(kind>=6.){\n" \
    "        // Pivot the shadow ramp around the visibly lit side, not a screen\n" \
    "        // brightness threshold. Preserve specular eyes and dark markings.\n" \
    "        float lit=smoothstep(.035,.43,m.b);\n" \
    "        vec3 cool=vec3(.95,.96,1.12),warm=vec3(1.07,1.,.92);\n" \
    "        float plane=smoothstep(.18,.37,m.b)-smoothstep(.0,.68,m.b);\n" \
    "        float anchor=smoothstep(.03,.24,value)*(1.-smoothstep(.51,.91,value));\n" \
    "        float skin=kind==7.?1.:0.;\n" \
    "        vec3 tinted=src*mix(cool,warm,lit);\n" \
    "        tinted=mix(tinted,vec3(value),.045);\n" \
    "        vec3 shade=mix(vec3(.073,.080,.116),vec3(.111,.083,.061),skin);\n" \
    "        tinted+=anchor*mix(shade,vec3(.087,.077,.042),lit);\n" \
    "        tinted+=anchor*vec3(.029,.020,.014)*skin;\n" \
    "        c=tinted*(1.+mix(.22,.12,skin)*plane);\n" \
    "        result=vec4(mix(scene,c*c,sat(pc.options.z*day*strength)*keep),0.);\n" \
    "        return;\n" \
    "    }\n" \
    "    float fog=smoothstep(28.,370.,d);\n" \
    "    float slope=1.-smoothstep(.65,.97,abs(ng.y));\n" \
    "    float stone=kind==2.?(.75+.25*slope)*smoothstep(2.,11.,d)*pc.rock:0.;\n" \
    "    float field=(kind==3.||kind==4.||kind==5.)?pc.options.y:0.;\n" \
    "    float key=keyFor(m,kind);\n" \
    "    if(stone>0.||field>0.){\n" \
    "        float radius=mix(2.5,8.,smoothstep(18.,130.,d))*float(size.y)/1080.;\n" \
    "        vec4 avg=gatherWash(p,z,kind,radius,scene,key);\n" \
    "        float washAmount=sat(.90*stone+.54*field);\n" \
    "        c=sqrt(max(vec3(0),mix(scene,avg.rgb,washAmount)));\n" \
    "        key=mix(key,avg.a,washAmount);\n" \
    "    }\n" \
    "    float light=smoothstep(.06,.64,key);\n" \
    "    float diffuse=luminance(c);\n" \
    "    // Give timber, masonry and chalk a common cast, keeping their own value.\n" \
    "    float shade=smoothstep(.02,.29,diffuse)*(1.-smoothstep(.62,1.,diffuse));\n" \
    "    vec3 washColor=mix(vec3(.135,.145,.213),vec3(.148,.122,.082),light);\n" \
    "    vec3 matte=c*mix(vec3(.96,.95,1.07),vec3(1.05,1.,.97),light)+washColor*shade;\n" \
    "    if(stone>0.){\n" \
    "        vec3 cut=fold(point,footprint);\n" \
    "        float bank=wash(point.xz*.016+point.y*vec2(.015,-.012));\n" \
    "        float facets=(.36*cut.x+.37*cut.z+.21*(bank-.5))*slope;\n" \
    "        float paintLight=key+.10*(diffuse-.44)+facets;\n" \
    "        float face=smoothstep(.02,.58,paintLight);\n" \
    "        float sun=smoothstep(.50,.73,paintLight);\n" \
    "        vec3 stoneColor=mix(vec3(.516,.505,.763),vec3(.81,.731,.975),face);\n" \
    "        stoneColor=mix(stoneColor,vec3(1.10,.906,.69),sun);\n" \
    "        float relief=.16*(diffuse-.4)+.145*cut.x+.23*cut.z+.08*(bank-.5);\n" \
    "        stoneColor+=relief;\n" \
    "        float detail=fold(point*2.7+17.3,footprint*2.7).y;\n" \
    "        stoneColor*=1.-slope*(.32*cut.y+.21*detail);\n" \
    "        // Keep light-coloured/snow caps visibly separate from dark stone.\n" \
    "        float chalk=smoothstep(.48,.79,m.g);\n" \
    "        stoneColor=mix(stoneColor,vec3(.89,.88,1.06)+.16*relief,.72*chalk);\n" \
    "        // Deep crevices and shadow boundaries still come from the ray pass.\n" \
    "        stoneColor*=.55+.45*smoothstep(.0,.155,diffuse);\n" \
    "        c=mix(matte,mix(c,stoneColor,.88),sat(stone));\n" \
    "    }else if(field>0.){\n" \
    "        float daub=wash(point.xz*.45+point.y*.10);\n" \
    "        float blade=wash(point.xz*vec2(2.1,5.6)+daub*1.5);\n" \
    "        float brush=smoothstep(.32,.68,daub*.78+.22*blade);\n" \
    "        float grass=kind==4.?0.:1.;\n" \
    "        float leaf=kind==5.?1.:0.;\n" \
    "        vec3 green=mix(vec3(.56,.74,.39),vec3(.96,.85,.46),brush);\n" \
    "        vec3 sand=mix(vec3(.89,.755,.483),vec3(1.11,.978,.714),brush);\n" \
    "        vec3 cold=mix(vec3(.394,.413,.60),vec3(.23,.38,.38),grass);\n" \
    "        vec3 pigment=mix(cold,mix(sand,green,grass),light);\n" \
    "        pigment+=.52*(diffuse-mix(.24,.59,light))-.047*leaf;\n" \
    "        pigment*=.46+.54*smoothstep(.01,.20,diffuse);\n" \
    "        c=mix(matte,pigment,sat(field)*mix(.54,.44,leaf));\n" \
    "    }else c=matte;\n" \
    "    vec3 horizon=mix(vec3(.82,.83,1.03),vec3(1.09,.94,.87),smoothstep(.6,.95,key));\n" \
    "    c=mix(c,horizon,.34*fog*air);\n" \
    "    c=max(c,vec3(0));\n" \
    "    result=vec4(mix(scene,c*c,strength*keep*day),0.);\n" \
    "}\n"

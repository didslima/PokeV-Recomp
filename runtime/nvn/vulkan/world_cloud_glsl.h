#pragma once

// World-space cloud slab. cfg contains coverage and wind time in seconds.
#define WORLD_CLOUD_DENSITY \
            "float cloudRand(vec3 p){\n" \
            "    p=fract(p*vec3(.1031,.1030,.0973));\n" \
            "    p+=dot(p,p.yzx+33.33);\n" \
            "    return fract((p.x+p.y)*p.z);\n" \
            "}\n" \
            "float cloudNoise(vec3 p){\n" \
            "    vec3 i=floor(p),u=fract(p);\n" \
            "    u=u*u*(3.-2.*u);\n" \
            "    vec4 a=vec4(cloudRand(i),cloudRand(i+vec3(1,0,0)),cloudRand(i+vec3(0,1,0)),cloudRand(i+vec3(1,1,0)));\n" \
            "    i.z+=1.;\n" \
            "    vec4 b=vec4(cloudRand(i),cloudRand(i+vec3(1,0,0)),cloudRand(i+vec3(0,1,0)),cloudRand(i+vec3(1,1,0)));\n" \
            "    vec4 t=mix(a,b,u.z);\n" \
            "    return mix(mix(t.x,t.y,u.x),mix(t.z,t.w,u.x),u.y);\n" \
            "}\n" \
            "const float cloudBase=980.,cloudDepth=420.;\n" \
            "// A lattice of offset, round lobes. Radius plus jitter is below one\n" \
            "// cell so the same four neighbors suffice across cell boundaries.\n" \
            "float cloudLobes(vec2 p,float h){\n" \
            "    vec2 cell=floor(p),uv=fract(p);\n" \
            "    float field=0.;\n" \
            "    for(int i=0;i<4;i++){\n" \
            "        vec2 corner=vec2(i&1,i>>1);\n" \
            "        vec2 id=cell+corner;\n" \
            "        vec2 shift=vec2(cloudRand(vec3(id,9.)),cloudRand(vec3(id,17.)))-.5;\n" \
            "        float seed=cloudRand(vec3(id,31.));\n" \
            "        vec2 d=uv-corner-shift*.48;\n" \
            "        float dy=(h-.30-.32*seed)*1.45;\n" \
            "        float cap=max(0.,1.-(dot(d,d)+dy*dy)/(.32+.23*seed));\n" \
            "        // Round the saddle where billows meet, without inflating the\n" \
            "        // footprint at a cell boundary or lifting an empty parcel.\n" \
            "        float hi=max(field,cap),lo=min(field,cap);\n" \
            "        field=hi+.18*lo*(1.-hi)*(1.-smoothstep(0.,.34,hi-lo));\n" \
            "    }\n" \
            "    return field;\n" \
            "}\n" \
            "float cloudMass(vec3 p,vec2 cfg,float span){\n" \
            "    float h=(p.y-cloudBase)/cloudDepth;\n" \
            "    if(h<=0.||h>=1.)return 0.;\n" \
            "    vec3 q=vec3(p.x+cfg.y*6.,p.y,p.z+cfg.y*2.)/vec3(710.,580.,710.);\n" \
            "    vec3 r=vec3(.8*q.x+.6*q.z,q.y,.8*q.z-.6*q.x);\n" \
            "    // Two scales of organization leave clear lanes between cloud banks.\n" \
            "    float bank=cloudNoise(q*.33);\n" \
            "    float broad=.49*bank+.27*cloudNoise(q*.91);\n" \
            "    float resolved=1.-smoothstep(12.,64.,span);\n" \
            "    float puff=cloudNoise(r.zxy*6.8+17.);\n" \
            "    float rim=.5;\n" \
            "    if(resolved>0.)rim=mix(.5,cloudNoise((q.yzx+.042*puff)*19.4+3.),resolved);\n" \
            "    float cap=cloudLobes(r.xz*1.03+.072*(puff-.5),h);\n" \
            "    // Large lobes share a bank. Smaller lobes interrupt the contour.\n" \
            "    float shoulder=cloudLobes(r.xz*2.85+vec2(.71,.34),h);\n" \
            "    float shape=broad+.205*cap+.099*shoulder+.054*puff+.024*rim;\n" \
            "    float edge=.15*pow(abs(2.*h-1.),2.)+.018*h;\n" \
            "    // Stretch small scallops vertically to resolve overhead silhouettes.\n" \
            "    float detail=1.-smoothstep(5.,29.,span);\n" \
            "    if(detail>0. && abs(shape+.42*(cfg.x-.5)-.604-edge)<.08){\n" \
            "        vec3 st=r*vec3(46.,12.,46.)+vec3(rim,-puff,rim)*.85;\n" \
            "        float flake=cloudNoise(st);\n" \
            "        shape+=detail*(.026*(flake-.5)+.021*(rim-.5));\n" \
            "    }\n" \
            "    float width=.016+.009*(1.-detail)+.03*(1.-resolved);\n" \
            "    float body=smoothstep(-width,width,shape+.42*(cfg.x-.5)-.604-edge);\n" \
            "    return body*smoothstep(0.,.11,h)*(1.-smoothstep(.88,1.,h));\n" \
            "}\n" \
            "float cloudDensity(vec3 p,vec2 cfg){return cloudMass(p,cfg,0.);}\n" \
            "float cloudLight(vec3 p,vec3 l,vec2 cfg,int taps){\n" \
            "    if(cfg.x<=0.||l.y<.015||p.y>=cloudBase+cloudDepth)return 1.;\n" \
            "    p+=l*max(0.,(cloudBase-p.y)/l.y);\n" \
            "    // At low elevations three fixed taps produce stripes on cloud walls.\n" \
            "    // Add fractional intervals so the last sample enters continuously.\n" \
            "    float path=max(0.,cloudBase+cloudDepth-p.y)/l.y;\n" \
            "    float intervals=float(taps)+min(15.,max(0.,path-860.)/130.);\n" \
            "    float stepLen=path/intervals;\n" \
            "    float optical=0.;\n" \
            "    for(int j=0;j<int(ceil(intervals));j++){\n" \
            "        float span=min(1.,intervals-float(j));\n" \
            "        vec3 q=p+l*((float(j)+.5*span)*stepLen);\n" \
            "        optical+=cloudDensity(q,cfg)*stepLen*span*.009;\n" \
            "        if(optical>8.)break;\n" \
            "    }\n" \
            "    return exp(-optical);\n" \
            "}\n" \
            "float cloudShadow(vec3 p,vec3 l,vec2 cfg){return cloudLight(p,l,cfg,6);}\n"

#define WORLD_CLOUD_VIEW \
            "vec3 cloudSky(vec3 p,vec3 d,vec3 l,vec3 beam,vec3 skyRGB,vec2 cfg,int steps){\n" \
            "    if(cfg.x<=0.||d.y<=.01||p.y>=cloudBase+cloudDepth)return skyRGB;\n" \
            "    // Oblique primary rays traverse several kilometers of the slab.\n" \
            "    // Keep sample counts continuous across the horizon transition.\n" \
            "    float intervals=float(steps);\n" \
            "    if(steps>=28)intervals*=1.5+1.3*(1.-smoothstep(.06,.64,d.y));\n" \
            "    float start=max(0.,(cloudBase-p.y)/d.y);\n" \
            "    float stepLen=((cloudBase+cloudDepth-p.y)/d.y-start)/intervals;\n" \
            "    float mu=clamp(dot(d,l),-1.,1.);\n" \
            "    float phase=.055+.035/pow(1.25-mu,1.5);\n" \
            "    vec3 ambient=airLight(vec3(0,1,0),l)*.72+airLight(vec3(.8,.6,0),l)*.26;\n" \
            "    float visibility=1.;\n" \
            "    vec3 result=vec3(0);\n" \
            "    for(int j=0;j<int(ceil(intervals));j++){\n" \
            "        float span=min(1.,intervals-float(j));\n" \
            "        vec3 q=p+d*(start+(float(j)+.5*span)*stepLen);\n" \
            "        float density=cloudMass(q,cfg,stepLen*length(d.xz));\n" \
            "        if(density<.001)continue;\n" \
            "        float scatter=1.-exp(-density*stepLen*span*.009);\n" \
            "        float sun=cloudLight(q,l,cfg,3);\n" \
            "        float altitude=clamp((q.y-cloudBase)/cloudDepth,0.,1.);\n" \
            "        float skyAccess=mix(1.,.58+.42*altitude,density);\n" \
            "        // Shape the direct lobe without introducing an unlit emission term.\n" \
            "        float lit=smoothstep(.18,.69,sun);\n" \
            "        // Cool lower, sheltered parcels. Tint the transmitted beam at\n" \
            "        // thin sunward edges using only quantities shared by all rays.\n" \
            "        float shelter=(1.-lit)*(1.-smoothstep(.15,.72,altitude));\n" \
            "        vec3 tint=mix(vec3(.67,.98,1.31),vec3(1.,.99,.91),lit);\n" \
            "        tint*=mix(vec3(1),vec3(.95,.94,1.03),shelter);\n" \
            "        vec3 lighting=ambient*tint*(1.55*skyAccess);\n" \
            "        float key=mix(sun,lit,.64);\n" \
            "        float fringe=smoothstep(.42,.91,sun)*(1.-smoothstep(.16,.88,density));\n" \
            "        float warmth=fringe*(.55+.45*smoothstep(-.4,.85,mu));\n" \
            "        vec3 direct=mix(vec3(1.,.975,.90),vec3(1.13,.97,.72),warmth);\n" \
            "        lighting+=beam*direct*(phase*key+.053*sqrt(sun));\n" \
            "        result+=visibility*scatter*lighting;\n" \
            "        visibility*=1.-scatter;\n" \
            "        if(visibility<.005)break;\n" \
            "    }\n" \
            "    return mix(skyRGB,result+visibility*skyRGB,smoothstep(.01,.18,d.y));\n" \
            "}\n"

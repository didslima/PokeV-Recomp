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
            "const float cloudBase=980.,cloudDepth=340.;\n" \
            "float cloudDensity(vec3 p,vec2 cfg){\n" \
            "    float h=(p.y-cloudBase)/cloudDepth;\n" \
            "    if(h<=0.||h>=1.)return 0.;\n" \
            "    vec3 q=vec3(p.x+cfg.y*6.,p.y,p.z+cfg.y*2.)/520.;\n" \
            "    // Rotate the detail grid away from the prevailing wind. Two\n" \
            "    // smaller bands shape the rim without adding another noise lookup.\n" \
            "    vec3 r=vec3(.8*q.x+.6*q.z,q.y,.8*q.z-.6*q.x);\n" \
            "    float broad=.32*cloudNoise(q*.42)+.45*cloudNoise(q);\n" \
            "    float puff=cloudNoise(r.zxy*3.65+17.);\n" \
            "    float rim=cloudNoise((q.yzx+.042*puff)*9.4+3.);\n" \
            "    float shape=broad+.155*puff+.075*rim;\n" \
            "    float edge=.19*pow(abs(2.*h-1.),2.)+.07*h;\n" \
            "    float body=smoothstep(.502,.588,shape+.42*(cfg.x-.5)-edge);\n" \
            "    return body*smoothstep(0.,.11,h)*(1.-smoothstep(.88,1.,h));\n" \
            "}\n" \
            "float cloudLight(vec3 p,vec3 l,vec2 cfg,int taps){\n" \
            "    if(cfg.x<=0.||l.y<.015||p.y>=cloudBase+cloudDepth)return 1.;\n" \
            "    p+=l*max(0.,(cloudBase-p.y)/l.y);\n" \
            "    float stepLen=max(0.,cloudBase+cloudDepth-p.y)/(float(taps)*l.y);\n" \
            "    float depth=0.;\n" \
            "    for(int j=0;j<taps;j++)depth+=cloudDensity(p+l*((float(j)+.5)*stepLen),cfg);\n" \
            "    return exp(-depth*stepLen*.009);\n" \
            "}\n" \
            "float cloudShadow(vec3 p,vec3 l,vec2 cfg){return cloudLight(p,l,cfg,6);}\n"

#define WORLD_CLOUD_VIEW \
            "vec3 cloudSky(vec3 p,vec3 d,vec3 l,vec3 beam,vec3 skyRGB,vec2 cfg,int steps){\n" \
            "    if(cfg.x<=0.||d.y<=.01||p.y>=cloudBase+cloudDepth)return skyRGB;\n" \
            "    float start=max(0.,(cloudBase-p.y)/d.y);\n" \
            "    float stepLen=((cloudBase+cloudDepth-p.y)/d.y-start)/float(steps);\n" \
            "    float mu=clamp(dot(d,l),-1.,1.);\n" \
            "    float phase=.055+.035/pow(1.25-mu,1.5);\n" \
            "    vec3 ambient=airLight(vec3(0,1,0),l)*.72+airLight(vec3(.8,.6,0),l)*.26;\n" \
            "    float visibility=1.;\n" \
            "    vec3 result=vec3(0);\n" \
            "    for(int j=0;j<steps;j++){\n" \
            "        vec3 q=p+d*(start+(float(j)+.5)*stepLen);\n" \
            "        float density=cloudDensity(q,cfg);\n" \
            "        if(density<.001)continue;\n" \
            "        float scatter=1.-exp(-density*stepLen*.009);\n" \
            "        float sun=cloudLight(q,l,cfg,3);\n" \
            "        float altitude=clamp((q.y-cloudBase)/cloudDepth,0.,1.);\n" \
            "        float skyAccess=mix(1.,.58+.42*altitude,density);\n" \
            "        vec3 lighting=ambient*(1.35*skyAccess)+beam*(phase*sun+.042*sqrt(sun));\n" \
            "        result+=visibility*scatter*lighting;\n" \
            "        visibility*=1.-scatter;\n" \
            "        if(visibility<.005)break;\n" \
            "    }\n" \
            "    return mix(skyRGB,result+visibility*skyRGB,smoothstep(.01,.18,d.y));\n" \
            "}\n"

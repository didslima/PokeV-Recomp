#pragma once

// Shared alpha and transmission traversal for all light paths.
#define WORLD_QUERY \
    "layout(buffer_reference,std430,buffer_reference_align=16) readonly buffer Mesh {uvec4 v[];};\n"\
    "#ifdef WORLD_PROXY_DEPTH\n"\
    "mat4 proxyVP;\n"\
    "#ifdef WORLD_RETAINED_BANKS\n"\
    "uint retainedStart=0xffffffffu;\n"\
    "#endif\n"\
    "// A simplified shadow caster can sit in front of the real door or\n"\
    "// cutout. Reject only proxy hits contradicted by camera depth. Use\n"\
    "// the nearest of four reversed-depth samples to guard silhouettes.\n"\
    "bool falseProxy(vec3 point){\n"\
    "    vec4 clip=proxyVP*vec4(point-pc.eye.xyz,1.);\n"\
    "    if(clip.w<=0.||clip.z<=0.||clip.z>=clip.w)return false;\n"\
    "    vec2 uv=clip.xy/clip.w*vec2(.5,-.5)+.5;\n"\
    "    vec2 edge=1./vec2(textureSize(dep,0));\n"\
    "    if(any(lessThan(uv,edge))||any(greaterThan(uv,1.-edge)))return false;\n"\
    "    vec4 z=textureGather(dep,uv,0);\n"\
    "    float closest=max(max(z.x,z.y),max(z.z,z.w));\n"\
    "    return closest>0.&&clip.z>closest*(clip.w*1.0003+.008);\n"\
    "}\n"\
    "#endif\n"\
    "#ifdef WORLD_LANTERN\n"\
    "bool lampConnection=false;\n"\
    "// Two triangles in the shadow-only lantern LOD cover the lamp body.\n"\
    "// Require both area and slope, plus a connection to a nearby emitter.\n"\
    "bool lampShell(vec3 normal,float remaining){\n"\
    "    float twiceArea=length(normal);\n"\
    "    float rise=abs(normal.y);\n"\
    "    return remaining<.4&&((abs(twiceArea-.21462)<.0015&&abs(rise-.0425)<.0015)||\n"\
    "        (abs(twiceArea-.10659)<.0015&&abs(rise-.0425)<.0015));\n"\
    "}\n"\
    "#endif\n"\
    "vec2 hitBary;\n"\
    "uint glowCells(Mesh mesh,uint i){\n"\
    "    return (mesh.v[i+1].w>>24)|((mesh.v[i+2].w>>24)<<8);\n"\
    "}\n"\
    "uint hitGlow(Mesh mesh,uint i,uvec2 address){\n"\
    "    uint code=mesh.v[i+2].w;\n"\
    "    if((code&0x400000u)!=0u){\n"\
    "        uint id=(code>>8)&16383u;\n"\
    "        if(id==0u||id>14400u||all(equal(address,uvec2(0))))return 0u;\n"\
    "        vec2 st=16.*hitBary;\n"\
    "        ivec2 k=clamp(ivec2(st),ivec2(0),ivec2(15));\n"\
    "        if(fract(st.x)+fract(st.y)>1.)k=15-k;\n"\
    "        uint cell=uint(k.x+16*k.y);\n"\
    "        Mesh lights=Mesh(address);\n"\
    "        uint mask=43010u+2u*(id-1u);\n"\
    "        if(id>14336u){\n"\
    "            // Overflow hit, keyed by 22-bit history slot. Never read a\n"\
    "            // fine mask released or reassigned since the BVH was built.\n"\
    "            uint low=glowCells(mesh,i);\n"\
    "            uint owner=low|((id-14337u)<<16);\n"\
    "            uint bucket=71682u+3u*low;\n"\
    "            if(lights.v[bucket].x!=owner+1u)return 0u;\n"\
    "            mask=bucket+1u;\n"\
    "        }\n"\
    "        uint bits=lights.v[mask+(cell>>7)][(cell>>5)&3u];\n"\
    "        if((bits&(1u<<(cell&31u)))==0u)return 0u;\n"\
    "        return mesh.v[i+1].w&0xffffffu;\n"\
    "    }\n"\
    "    uint cells=glowCells(mesh,i);\n"\
    "    if(cells!=0u){\n"\
    "        vec2 st=4.*hitBary;\n"\
    "        ivec2 k=clamp(ivec2(st),ivec2(0),ivec2(3));\n"\
    "        if(fract(st.x)+fract(st.y)>1.)k=3-k;\n"\
    "        if((cells&(1u<<(k.x+4*k.y)))==0u)return 0u;\n"\
    "    }\n"\
    "    return mesh.v[i+1].w&0xffffffu;\n"\
    "}\n"\
    "bool trace(vec3 origin,vec3 dir,float limit,bool shadow,out uint tri,out float t,out float visibility){\n"\
    "    visibility=1.;\n"\
    "    uint fallback=~0u;\n"\
    "    float nearest=limit;\n"\
    "    Mesh mesh=Mesh(WORLD_MESH);\n"\
    "    uvec2 addr=WORLD_SCENE;\n"\
    "    rayQueryEXT q;\n"\
    "#ifdef WORLD_RAIN_SHELTER\n"\
    "    vec2 actors=vec2(limit,-limit),proxies=actors;\n"\
    "#endif\n"\
    "    uint flags=gl_RayFlagsNoOpaqueEXT|(shadow?gl_RayFlagsTerminateOnFirstHitEXT:0u);\n"\
    "    rayQueryInitializeEXT(q,accelerationStructureEXT(addr),flags,255,origin,.003,dir,limit);\n"\
    "    while(rayQueryProceedEXT(q)){\n"\
    "        if(rayQueryGetIntersectionTypeEXT(q,false)!=gl_RayQueryCandidateIntersectionTriangleEXT)continue;\n"\
    "        uint i=3u*uint(rayQueryGetIntersectionPrimitiveIndexEXT(q,false));\n"\
    "#ifdef WORLD_LIVE_ONLY\n"\
    "        if(i>=lastTriangle)continue;\n"\
    "#endif\n"\
    "        vec2 b=rayQueryGetIntersectionBarycentricsEXT(q,false)*8.;\n"\
    "        ivec2 k=clamp(ivec2(b),ivec2(0),ivec2(7));\n"\
    "        if(fract(b.x)+fract(b.y)>1.)k=7-k;\n"\
    "        int j=k.x+8*k.y;\n"\
    "#ifdef WORLD_IGNORE_WATER\n"\
    "        if((mesh.v[i].w>>24)==18u)continue;\n"\
    "#endif\n"\
    "        uint materialTag=mesh.v[i].w>>24;\n"\
    "        bool payload=(mesh.v[i].w>>24)==254u;\n"\
    "        if(!payload&&(mesh.v[i+1+(j>>5)].w&(1u<<(j&31)))==0u)continue;\n"\
    "#ifdef WORLD_RAIN_SHELTER\n"\
    "        if(materialTag==127u||materialTag==251u||materialTag==252u||materialTag==253u){\n"\
    "            float tHit=rayQueryGetIntersectionTEXT(q,false);\n"\
    "            if(materialTag==253u)proxies=vec2(min(proxies.x,tHit),max(proxies.y,tHit));\n"\
    "            else actors=vec2(min(actors.x,tHit),max(actors.y,tHit));\n"\
    "            continue;\n"\
    "        }\n"\
    "#endif\n"\
    "        bool proxy=(mesh.v[i].w>>24)==253u;\n"\
    "#ifdef WORLD_PROXY_DEPTH\n"\
    "        if(proxy&&falseProxy(origin+dir*rayQueryGetIntersectionTEXT(q,false)))continue;\n"\
    "#ifdef WORLD_RETAINED_BANKS\n"\
    "        // Previous terrain meshes can intersect the visible bank after a LOD switch.\n"\
    "        // Leave live, emissive, masked and offscreen candidates untouched.\n"\
    "        if(i>=retainedStart && payload && mesh.v[i+1].w==0u){\n"\
    "            uint code=mesh.v[i+2].w&63u;\n"\
    "            float tHit=rayQueryGetIntersectionTEXT(q,false);\n"\
    "            if(code>=12u && code<=15u && tHit<=.10){\n"\
    "                vec3 a=uintBitsToFloat(mesh.v[i].xyz);\n"\
    "                vec3 fn=cross(uintBitsToFloat(mesh.v[i+1].xyz)-a,uintBitsToFloat(mesh.v[i+2].xyz)-a);\n"\
    "                if(fn.y*fn.y>.64*dot(fn,fn) && dot(fn,dir)>0. &&\n"\
    "                   falseProxy(origin+dir*tHit))continue;\n"\
    "            }\n"\
    "        }\n"\
    "#endif\n"\
    "#endif\n"\
    "#ifdef WORLD_LANTERN\n"\
    "        if(proxy&&shadow&&lampConnection){\n"\
    "            vec3 a=uintBitsToFloat(mesh.v[i].xyz);\n"\
    "            vec3 n=cross(uintBitsToFloat(mesh.v[i+1].xyz)-a,uintBitsToFloat(mesh.v[i+2].xyz)-a);\n"\
    "            if(lampShell(n,limit-rayQueryGetIntersectionTEXT(q,false)))continue;\n"\
    "        }\n"\
    "#endif\n"\
    "        // Depth-only casters can be coplanar with the actual facade.\n"\
    "        // For radiance, keep the proxy as a fallback without pruning\n"\
    "        // a real material just behind it. Visibility rays are unchanged.\n"\
    "        if(proxy&&!shadow){\n"\
    "            float d=rayQueryGetIntersectionTEXT(q,false);\n"\
    "            if(d<=nearest){nearest=d;fallback=i;}\n"\
    "            continue;\n"\
    "        }\n"\
    "        float opacity=(materialTag>=251u||materialTag==127u)?1.:unpackUnorm4x8(mesh.v[i].w).a;\n"\
    "#ifdef WORLD_CLIFF_TERMINATOR\n"\
    "        // Continue traversal so other casters still occlude the sun.\n"\
    "        if(payload&&cliffWeight>0.&&mesh.v[i+1].w==0u){\n"\
    "            float tHit=rayQueryGetIntersectionTEXT(q,false);\n"\
    "            if(tHit<4.8)opacity*=1.-cliffContinuity(origin,dir,tHit);\n"\
    "        }\n"\
    "#endif\n"\
    "        // Alpha bytes 128..250 are thin blade optical coverage.\n"\
    "        // Beer-Lambert through a sheet. Grazing paths see more tissue.\n"\
    "        if((mesh.v[i].w>>24)>=128u&&(mesh.v[i].w>>24)<=250u){\n"\
    "            vec3 a=uintBitsToFloat(mesh.v[i].xyz);\n"\
    "            vec3 n=cross(uintBitsToFloat(mesh.v[i+1].xyz)-a,uintBitsToFloat(mesh.v[i+2].xyz)-a);\n"\
    "            float cosine=abs(dot(n,dir))*inversesqrt(max(1e-20,dot(n,n)));\n"\
    "            opacity=1.-pow(1.-opacity,1./clamp(cosine,.05,1.));\n"\
    "        }\n"\
    "#ifdef WORLD_LIVE_ONLY\n"\
    "        if(pc.opts.x<0.&&(mesh.v[i].w>>24)>=128u)opacity=1.;\n"\
    "#endif\n"\
    "        if(!shadow&&opacity<1.){\n"\
    "            float xi=fract(52.982*fract(dot(dir,vec3(19.231,7.17,42.59))+float(i%997u)*.173));\n"\
    "            if(xi>=opacity)continue;\n"\
    "        }\n"\
    "        if(shadow){\n"\
    "            visibility*=1.-opacity;\n"\
    "            if(visibility>.01)continue;\n"\
    "        }\n"\
    "        rayQueryConfirmIntersectionEXT(q);\n"\
    "    }\n"\
    "    bool realHit=rayQueryGetIntersectionTypeEXT(q,true)==gl_RayQueryCommittedIntersectionTriangleEXT;\n"\
    "    if(fallback!=~0u&&(!realHit||rayQueryGetIntersectionTEXT(q,true)>nearest+.015)){\n"\
    "        tri=fallback;t=nearest;hitBary=vec2(0);\n"\
    "        return true;\n"\
    "    }\n"\
    "#ifdef WORLD_RAIN_SHELTER\n"\
    "    // A shadow proxy can duplicate a moving body. Keep independent\n"\
    "    // shelter above or below the actor, regardless of traversal order.\n"\
    "    if(proxies.x<=proxies.y&&(proxies.x<actors.x-.12||proxies.y>actors.y+.12))visibility=0.;\n"\
    "#endif\n"\
    "    if(!realHit)return false;\n"\
    "    tri=3u*uint(rayQueryGetIntersectionPrimitiveIndexEXT(q,true));\n"\
    "    if(!shadow)hitBary=rayQueryGetIntersectionBarycentricsEXT(q,true);\n"\
    "    t=rayQueryGetIntersectionTEXT(q,true);\n"\
    "    return true;\n"\
    "}\n"\
    "float sunlit(vec3 origin,vec3 dir){\n"\
    "    uint i;float d,visibility;\n"\
    "    trace(origin,dir,3000.,true,i,d,visibility);\n"\
    "    return visibility;\n"\
    "}\n"

#define WORLD_CAPTURED_WATER \
    "// Other forward draws can also change the depth buffer. Only accept\n"\
    "// steep water when a captured water primitive agrees with the surface.\n"\
    "bool capturedWater(vec3 P,vec3 V,out vec3 N){\n"\
    "    float tolerance=clamp(distance(P,pc.eye.xyz)*.008,.08,4.);\n"\
    "    rayQueryEXT query;\n"\
    "    rayQueryInitializeEXT(query,accelerationStructureEXT(WORLD_SCENE),\n"\
    "        gl_RayFlagsNoOpaqueEXT,255,P+V*tolerance,.001,-V,2.*tolerance);\n"\
    "    Mesh mesh=Mesh(WORLD_MESH);\n"\
    "    while(rayQueryProceedEXT(query)){\n"\
    "        if(rayQueryGetIntersectionTypeEXT(query,false)!=gl_RayQueryCandidateIntersectionTriangleEXT)continue;\n"\
    "        uint i=3u*uint(rayQueryGetIntersectionPrimitiveIndexEXT(query,false));\n"\
    "        if((mesh.v[i].w>>24)==18u)rayQueryConfirmIntersectionEXT(query);\n"\
    "    }\n"\
    "    if(rayQueryGetIntersectionTypeEXT(query,true)!=gl_RayQueryCommittedIntersectionTriangleEXT)return false;\n"\
    "    uint i=3u*uint(rayQueryGetIntersectionPrimitiveIndexEXT(query,true));\n"\
    "    vec3 a=uintBitsToFloat(mesh.v[i].xyz);\n"\
    "    vec3 g=cross(uintBitsToFloat(mesh.v[i+1].xyz)-a,uintBitsToFloat(mesh.v[i+2].xyz)-a);\n"\
    "    if(!(dot(g,g)>1.e-12))return false;\n"\
    "    N=normalize(g);\n"\
    "    if(dot(V,N)<0.)N=-N;\n"\
    "    return true;\n"\
    "}\n"

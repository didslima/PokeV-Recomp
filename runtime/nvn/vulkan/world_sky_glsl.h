#pragma once
#define WORLD_SKY_GLSL \
            "vec3 airRow(int i,int row,float f){\n"\
            "    return mix(texelFetch(scattered,ivec2(i,row),0).rgb,texelFetch(scattered,ivec2(i+1,row),0).rgb,f);\n"\
            "}\n"\
            "vec3 airLight(vec3 D,vec3 L){\n"\
            "    float u=clamp(D.y,0.,1.)*256.;\n"\
            "    int i=min(255,int(u));\n"\
            "    float f=u-float(i);\n"\
            "    float c=clamp(dot(D.xz,L.xz)*inversesqrt(max(1e-16,dot(D.xz,D.xz)*dot(L.xz,L.xz))),-1.,1.);\n"\
            "    vec3 a=airRow(i,0,f), b=airRow(i,1,f), d=airRow(i,2,f);\n"\
            "    return max(vec3(0.),a+b*c+d*(2.*c*c-1.));\n"\
            "}\n"\
            "// Skip the first 18 m once along a broken camera path. Height is\n"\
            "// relative to the camera, so ordinary straight segments compose below the height clamp.\n"\
            "float airOpacity(float strength,float rise,float slope,float lengthM,float traveled){\n"\
            "    float skip=max(0.,18.-traveled);\n"\
            "    float path=lengthM-skip;\n"\
            "    if(path<=0.||strength<=0.)return 0.;\n"\
            "    float k=clamp(slope*path/160.,-3.,3.);\n"\
            "    float column=abs(k)<.001?1.-.5*k:(1.-exp(-k))/k;\n"\
            "    float base=exp(clamp(-(rise+slope*skip)/160.,-3.,3.));\n"\
            "    return 1.-exp(-strength*.00032*base*column*path);\n"\
            "}\n"\
            "vec3 airHorizon(vec3 D,vec3 L){\n"\
            "    // Use the same horizon row as the adjacent dome and water misses.\n"\
            "    // airLight clamps negative elevations and keeps the original azimuth.\n"\
            "    return airLight(D,L);\n"\
            "}\n"\
            "float reflectedHaze(vec3 offset,vec3 D,float dist){\n"\
            "    float strength=texelFetch(scattered,ivec2(0),0).a;\n"\
            "    return airOpacity(strength,offset.y,D.y,dist,length(offset));\n"\
            "}\n"

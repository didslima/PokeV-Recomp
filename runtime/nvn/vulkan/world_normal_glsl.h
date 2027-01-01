#pragma once

// Decode before comparing directions. Opposite edges of the octahedron can touch.
#define WORLD_NORMAL_GLSL \
            "vec3 normalOf(vec2 e){\n"\
            "    vec3 n=vec3(e,1.-abs(e.x)-abs(e.y));\n"\
            "    if(n.z<0.)n.xy=(1.-abs(n.yx))*sign(n.xy);\n"\
            "    return normalize(n);\n"\
            "}\n"

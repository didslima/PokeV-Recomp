#pragma once

#define WORLD_FINISH_GLSL \
            "float finishMatch(vec4 a,vec4 b){\n"\
            "    float rough=1.-smoothstep(.055,.25,abs(a.x-b.x));\n"\
            "    float metal=1.-smoothstep(.08,.38,abs(a.y-b.y));\n"\
            "    return rough*metal*(1.-smoothstep(.05,.25,length(a.zw-b.zw)));\n"\
            "}\n"

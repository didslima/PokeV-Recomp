#pragma once

// Share the emitting display classification between transport and the camera.
#define WORLD_DISPLAY_GLSL \
            "float displayMask(vec4 a,float m){\n"\
            "    float printFinish=smoothstep(.982,1.,m)*(1.-smoothstep(.018,.056,abs(a.a-.314)));\n"\
            "    float bright=smoothstep(.30,.46,max(a.r,max(a.g,a.b)));\n"\
            "    float lettering=bright*smoothstep(.67,.75,m)*smoothstep(.235,.29,a.a)*(1.-smoothstep(.4,.45,a.a));\n"\
            "    return max(printFinish,lettering);\n"\
            "}\n"

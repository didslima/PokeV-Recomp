#pragma once

// Share the emitting display classification between transport and the camera.
#define WORLD_DISPLAY_GLSL \
            "float displayMask(vec4 a,float m){\n"\
            "    float printFinish=smoothstep(.982,1.,m)*(1.-smoothstep(.018,.056,abs(a.a-.314)));\n"\
            "    float bright=smoothstep(.30,.46,max(a.r,max(a.g,a.b)));\n"\
            "    float lettering=bright*smoothstep(.67,.75,m)*smoothstep(.235,.29,a.a)*(1.-smoothstep(.4,.45,a.a));\n"\
            "    return max(printFinish,lettering);\n"\
            "}\n"\
            "// Exterior glass uses several deferred finishes. Only compress the\n"\
            "// warm light seen through these panes, never the light sent into the BVH.\n"\
            "float paneMask(vec4 base,float metal,float spec,vec3 e){\n"\
            "    float matte=smoothstep(.95,.995,base.a);\n"\
            "    float arch=1.-smoothstep(.012,.026,abs(metal-.5));\n"\
            "    float smoothPane=1.-smoothstep(.01,.025,abs(base.a-.1));\n"\
            "    float dielectric=1.-smoothstep(.01,.03,metal);\n"\
            "    float coated=(1.-smoothstep(.012,.035,abs(base.a-.125)))*(1.-smoothstep(.025,.055,abs(metal-.55)));\n"\
            "    float glass=max(coated,max(matte*arch,dielectric*max(matte,smoothPane)));\n"\
            "    float warm=smoothstep(.48,.72,e.g/max(e.r,1e-6))*\n"\
            "               smoothstep(.065,.18,e.b/max(e.r,1e-6))*\n"\
            "               (1.-smoothstep(.98,1.08,e.b/max(e.r,1e-6)));\n"\
            "    return glass*warm*smoothstep(.95,.995,spec);\n"\
            "}\n"\
            "float paneScale(float y,float knee,float previous,float mask){\n"\
            "    if(y<=knee||knee<=0.)return previous;\n"\
            "    float t=y/knee;\n"\
            "    return mix(previous,min(previous,(1.+log(t))/t),mask);\n"\
            "}\n"

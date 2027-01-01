#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

// Optional per-HD-map response. Positive x scales tangent slopes, negative x
// scales perceptual roughness around y, with offset z and a soft floor w.
typedef struct { uint64_t hash; float value[4]; } SurfaceProfile;
#define SURFACE_CAP 16384
static SurfaceProfile surface_table[SURFACE_CAP];
static unsigned surface_count;

static const SurfaceProfile *surface_find(uint64_t hash) {
    unsigned i = hash & (SURFACE_CAP-1);
    while (surface_table[i].hash) {
        if (surface_table[i].hash == hash) return &surface_table[i];
        i = (i+1) & (SURFACE_CAP-1);
    }
    return NULL;
}

static void surface_read(FILE *fp) {
    char line[256];
    while (surface_count < SURFACE_CAP*3/4 && fgets(line,sizeof line,fp)) {
        unsigned long long key;
        float x,y,z,w;
        if (sscanf(line,"%16llx %f %f %f %f",&key,&x,&y,&z,&w)!=5 || !key ||
            !(fabsf(x)>=.1f && fabsf(x)<=3 && y>=0 && y<=1 &&
              fabsf(z)<=.25f && w>=0 && w<=.8f) || surface_find(key)) continue;
        unsigned i = key & (SURFACE_CAP-1);
        while (surface_table[i].hash) i = (i+1) & (SURFACE_CAP-1);
        surface_table[i]=(SurfaceProfile){key,{x,y,z,w}};
        surface_count++;
    }
}

// Use the spare rows after the texture scales. Only touch the translator's
// local vec4 sample, preserving gradients, mip selection and auxiliary channels.
static char *surface_source(const char *src, int nt) {
    if (nt<1 || nt>32 || !strstr(src,"out vec4 c2;") || !strstr(src,"vec4 rscale[65]")) return NULL;
    const char *prefix="{ vec4 t = texture";
    const char *p=src,*last=src;
    size_t len=strlen(src),used=0,capacity=len+1;
    char *out=NULL;
    while ((p=strstr(p,prefix))) {
        p+=strlen(prefix);
        if (!strncmp(p,"Grad",4)) p+=4;
        else if (!strncmp(p,"Lod",3)) p+=3;
        int slot,matched=0;
        if (sscanf(p,"(t%d,%n",&slot,&matched)!=1 || !matched || slot<0 || slot>=nt) continue;
        const char *end=strchr(p,';');
        if (!end || end-p>1024) continue;
        p=end+1;
        char code[1024];
        int n=snprintf(code,sizeof code,
            "\n      vec4 svProfile=rscale[%d];\n"
            "      if(svProfile.x>0.){\n"
            "        vec2 xy=t.rg*2.-1.; float l2=dot(xy,xy);\n"
            "        float gain=svProfile.x;\n"
            "        xy*=gain*inversesqrt(max(1.e-6,1.-l2+gain*gain*l2));\n"
            "        t.rg=.5+.5*xy;\n"
            "      }else if(svProfile.x<0.){\n"
            "        float r=t.r, pivot=svProfile.y;\n"
            "        float target=pivot+(r-pivot)*(-svProfile.x)+svProfile.z;\n"
            "        float weight=smoothstep(.04,.24,r)*(1.-smoothstep(.88,1.,r));\n"
            "        t.r=mix(r,clamp(target,svProfile.w,.98),weight);\n"
            "      }\n",nt+1+slot);
        if (n<0 || n>=(int)sizeof code) { free(out); return NULL; }
        capacity+=n;
        char *next=realloc(out,capacity);
        if (!next) { free(out); return NULL; }
        out=next;
        memcpy(out+used,last,p-last); used+=p-last;
        memcpy(out+used,code,n); used+=n;
        last=p;
    }
    if (out) strcpy(out+used,last);
    return out;
}

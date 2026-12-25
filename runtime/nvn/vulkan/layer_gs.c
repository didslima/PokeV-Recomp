// Layered drawing without shaderOutputLayer: see layer_gs.h.
#include "layer_gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAME "layer_"  // (instead of gl_Layer)

char *layer_vertex_glsl(const char *src, uint32_t out_mask, int *loc) {
    const char *main_ = strstr(src, "void main()");
    if (!main_ || !strstr(main_, "gl_Layer")) return NULL;
    int l = 0;
    while (l < 32 && (out_mask >> l & 1)) l++;
    if (l == 32) return NULL;
    *loc = l;
    char *out = malloc(strlen(src) + 128), *d = out;  // (the new name is shorter)
    if (!out) return NULL;
    memcpy(d, src, (size_t)(main_ - src));
    d += main_ - src;
    d += sprintf(d, "layout(location = %d) flat out int " NAME ";\n", l);
    for (const char *p = main_, *q;; p = q + 8) {
        q = strstr(p, "gl_Layer");
        if (!q) { strcpy(d, p); return out; }
        memcpy(d, p, (size_t)(q - p));
        d += q - p;
        d += sprintf(d, NAME);
    }
}

char *layer_geometry_glsl(uint32_t out_mask, int loc) {
    size_t cap = 8192, n = 0;
    char *s = malloc(cap);
    if (!s) return NULL;
#define P(...) (n += (size_t)snprintf(s + n, cap - n, __VA_ARGS__))
    P("#version 460\nlayout(triangles) in;\nlayout(triangle_strip, max_vertices = 3) out;\n"
      "layout(location = %d) flat in int " NAME "[];\n", loc);
    for (int i = 0; i < 32; i++)
        if (out_mask >> i & 1) P("layout(location = %d) in vec4 v%d[];\nlayout(location = %d) out vec4 o%d;\n", i, i, i, i);
    P("void main() {\n  for (int i = 0; i < 3; i++) {\n    gl_Position = gl_in[i].gl_Position;\n    gl_Layer = " NAME "[i];\n");
    for (int i = 0; i < 32; i++) if (out_mask >> i & 1) P("    o%d = v%d[i];\n", i, i);
    P("    EmitVertex();\n  }\n  EndPrimitive();\n}\n");
#undef P
    return s;
}

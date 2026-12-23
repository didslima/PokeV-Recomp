// runtime/nvn/vulkan/layer_gs.c. Run by tools/test_layer_gs.py.
#include "nvn/vulkan/layer_gs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); fails++; } } while (0)
int main(void) {
    int loc = -1;
    char *v = layer_vertex_glsl("// gl_Layer above\nlayout(location = 0) out vec4 v0;\nvoid main() {\n  gl_Layer = 0;\n  gl_Layer = int(r1);\n}\n", 0x5, &loc);
    CHECK(v && loc == 1);  // the first free location
    CHECK(v && !strcmp(v, "// gl_Layer above\nlayout(location = 0) out vec4 v0;\nlayout(location = 1) flat out int layer_;\n"
                          "void main() {\n  layer_ = 0;\n  layer_ = int(r1);\n}\n"));
    free(v);
    CHECK(!layer_vertex_glsl("void main() { }\n", 0, &loc) && !layer_vertex_glsl("void main() { gl_Layer = 1; }\n", ~0u, &loc));
    char *g = layer_geometry_glsl(0x5, 1);
    CHECK(strstr(g, "layout(location = 1) flat in int layer_[];") && strstr(g, "o0 = v0[i];") && strstr(g, "o2 = v2[i];") && !strstr(g, "v1["));
    free(g);
    g = layer_geometry_glsl(0x7fffffff, 31);  // the most there can be: whole
    CHECK(strlen(g) < 8000 && !strcmp(g + strlen(g) - 2, "}\n"));
    free(g);
    return fails != 0;
}

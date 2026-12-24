// Layered drawing on a GPU whose vertex shaders can't choose the render target layer (no shaderOutputLayer: NVIDIA's
// first Maxwell, e.g. the GeForce 940MX, and older). Scarlet / Violet draws a cube map's six faces in one draw of six
// instances that way, in its first frame, and the 940MX stopped responding there (issue #157). The vertex shader hands
// the layer on in a varying of its own instead, and a geometry shader that passes each triangle through sets it.
// Text only, no Vulkan: tools/test_layer_gs.py.
#pragma once
#include <stdint.h>

// The vertex shader (GLSL, translate.c's) with its layer in a varying; *loc: that varying's location. malloc'd; NULL:
// it has no gl_Layer, or no location is free. out_mask: the varyings it writes (ShaderInfo.out_mask)
char *layer_vertex_glsl(const char *src, uint32_t out_mask, int *loc);
char *layer_geometry_glsl(uint32_t out_mask, int loc);  // the geometry shader after it, malloc'd

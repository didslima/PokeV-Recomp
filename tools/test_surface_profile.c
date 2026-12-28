#include "nvn/vulkan/surface_profile.h"
#include <assert.h>

int main(void) {
    FILE *f = tmpfile();
    assert(f);
    fputs("0000000000000001 1.5 .55 0 .30 # normal\n"
          "0000000000004001 -1.2 .60 -.04 .20\n"
          "0000000000000001 2.0 .55 0 .30\n"
          "0000000000000002 nan .55 0 .30\n"
          "0000000000000003 1.0 .55 1 .30\n", f);
    rewind(f);
    surface_read(f);
    fclose(f);
    assert(surface_count == 2 && !surface_find(2) && !surface_find(3));
    assert(surface_find(1)->value[0] == 1.5f);
    assert(surface_find(0x4001)->value[0] == -1.2f);
    const char *shader = "vec4 rscale[65]; out vec4 c2; void main(){"
        "{ vec4 t = texture(t0, uv); c2=t; }"
        "{ vec4 t = textureGrad(t1, uv, x, y); c2+=t; }"
        "{ vec4 t = textureLod(t2, uv, 0.); c2+=t; }}";
    char *result = surface_source(shader, 3);
    assert(result && strstr(result, "svProfile=rscale[4]") && strstr(result, "svProfile=rscale[5]"));
    assert(strstr(result, "svProfile=rscale[6]") && strstr(result, " c2+=t; }}"));
    free(result);
    assert(!surface_source(shader, 33));
    assert(!surface_source("vec4 rscale[65]; { vec4 t = texture(t0, uv); }", 1));
    return 0;
}

#include <assert.h>
#include "../runtime/nvn/vulkan/fg_timing.h"

int main(void) {
    FgTiming t = {0};
    assert(!fg_half_interval(&t, 1, 1000000, 1280,720, false));
    assert(fg_half_interval(&t, 2, 17666666, 1280,720, false) == 8333333);
    assert(!fg_half_interval(&t, 3, 34333332, 1280,720, true));
    assert(!fg_half_interval(&t, 5, 51000000, 1280,720, false));
    assert(!fg_half_interval(&t, 6, 67666666, 1920,1080, false));
    assert(!fg_half_interval(&t, 7, 200000000, 1920,1080, false));
    assert(fg_half_interval(&t, 8, 233333332, 1920,1080, false) == 16666666);
    assert(!fg_half_interval(&t, 8, 250000000, 1920,1080, false));
}

// Host-side regression test for runtime/nvn/bc_shadow.h.
// Build & run: cc -std=c11 -Wall -Wextra -Werror -Iruntime/nvn tools/test_bc_shadow.c -o /tmp/test_bc_shadow && /tmp/test_bc_shadow
#include <assert.h>
#include <stdio.h>
#include "bc_shadow.h"

int main(void) {
    bc_shadow_clear();

    // Basic store + partial tile update + full readback
    uint8_t tile0[2 * 2 * 8], tile1[1 * 1 * 8], out[2 * 2 * 8];
    memset(tile0, 0x11, sizeof tile0);
    memset(tile1, 0xAA, sizeof tile1);
    assert(bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 8, tile0, 0, 0, 0, 8, 8));
    assert(bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 8, tile1, 4, 4, 0, 4, 4));
    assert(bc_shadow_read_region(0x1000, 0, 8, 8, 1, 0x42, 0, 0, 0, 8, 8, 1, out, 16, 32));
    assert(out[0] == 0x11 && out[15] == 0x11 && out[16] == 0x11 && out[23] == 0x11 && out[24] == 0xAA && out[31] == 0xAA);

    // Reject unaligned offsets, zero dims, out-of-bounds slices, and undersized strides
    assert(!bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 8, tile1, 2, 0, 0, 4, 4));
    assert(!bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 8, tile1, 0, 0, 1, 4, 4));
    assert(!bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 8, tile1, 8, 0, 0, 4, 4));
    assert(!bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 8, tile1, 0, 0, 0, 0, 4));
    assert(!bc_shadow_read_region(0x1000, 0, 8, 8, 1, 0x42, 0, 0, 0, 8, 8, 1, out, 8, 32));
    assert(!bc_shadow_read_region(0x1000, 0, 8, 8, 1, 0x42, 0, 0, 0, 8, 8, 1, out, 16, 16));

    // Overflow checks (32-bit and 64-bit)
    assert(!bc_shadow_calc_size(0xFFFFFFFFu, 4, 1, 8, NULL, NULL, NULL));
    assert(!bc_shadow_calc_size(4096, 4096, 3, 8, NULL, NULL, NULL));  // 8 MB * 3 = 24 MB > 16 MB cap
    assert(bc_shadow_calc_size(4096, 4096, 2, 8, NULL, NULL, NULL));   // 1024*1024*8*2 = 16 MB == cap
    assert(bc_shadow_calc_size(4096, 4096, 1, 8, NULL, NULL, NULL));   // 1024*1024*8 = 8 MB <= cap
    assert(!bc_shadow_store_slice(0x2000, 0, 8, 8, 1, 0x42, 8, tile0, 0, 0, 0, 0xFFFFFFFFu, 4));
    assert(!bc_shadow_read_region(0x1000, 0, 8, 8, 1, 0x42, 0, 0, 0, 0xFFFFFFFFu, 4, 1, out, 16, 32));
    assert(!bc_shadow_read_region(0x1000, 0, 8, 8, 1, 0x42, 0, 0, 0, 8, 8, 1, out, 0xFFFFFFFFFFFFFFFFull, 16));

    // Mismatched bsz at same key invalidates old slot cleanly
    uint8_t bc3_tile[2 * 2 * 16];
    memset(bc3_tile, 0x55, sizeof bc3_tile);
    assert(bc_shadow_store_slice(0x1000, 0, 8, 8, 1, 0x42, 16, bc3_tile, 0, 0, 0, 8, 8));
    BcShadow *sh = bc_shadow_find(0x1000, 0, 8, 8, 1, 0x42);
    assert(sh && sh->bsz == 16);

    // Multi-slice / mip level coexist and invalidate removes all levels for addr
    assert(bc_shadow_store_slice(0x3000, 0, 8, 8, 2, 0x42, 8, tile0, 0, 0, 1, 8, 8));
    assert(bc_shadow_store_slice(0x3000, 1, 4, 4, 1, 0x42, 8, tile1, 0, 0, 0, 4, 4));
    bc_shadow_invalidate(0x3000);
    assert(!bc_shadow_find(0x3000, 0, 8, 8, 2, 0x42));
    assert(!bc_shadow_find(0x3000, 1, 4, 4, 1, 0x42));

    // LRU eviction respects BC_SHADOW_MAX
    for (int i = 0; i < BC_SHADOW_MAX + 2; i++)
        assert(bc_shadow_store_slice(0x10000 + (uint64_t)i * 0x100, 0, 8, 8, 1, 0x42, 8, tile0, 0, 0, 0, 8, 8));
    assert(!bc_shadow_find(0x10000, 0, 8, 8, 1, 0x42));
    assert(bc_shadow_find(0x10000 + (uint64_t)(BC_SHADOW_MAX + 1) * 0x100, 0, 8, 8, 1, 0x42));

    bc_shadow_clear();
    for (int i = 0; i < BC_SHADOW_MAX; i++) assert(!g_bc_shadow[i].blocks);
    puts("bc_shadow: all tests passed");
    return 0;
}

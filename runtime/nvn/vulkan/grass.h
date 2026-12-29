#pragma once
#include <stdbool.h>
#include <stdint.h>

// Direct draws only. The caller owns the returned translation.
char *grass_cluster_vertex(const char *source, bool dense);

// Optional grass on the two known layered terrain passes. The generated sources
// own their memory. Keep both game stages unchanged when any precondition fails.
bool grass_arrays(uint64_t a, uint64_t b);
bool grass_sources(uint64_t hash, uint32_t outputs, const char *vert, const char *frag,
                   char **out_vert, char **out_frag);
const char *grass_geometry(void);
char *shell_wrap(const char *source, const char *tail);

#include <stdlib.h>
static inline bool meadow_enabled(void) {
    const char *v=getenv("SCARLET_UNDERSTORY"), *legacy=getenv("LARECOMP_WORLD_GRASS_CLUSTERS");
    return v && atoi(v)==1 && (!legacy || atoi(legacy)==0);
}

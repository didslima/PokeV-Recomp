// The game's pack file (arc/data.trpfs) checked for damage at boot: runtime/pack_check.c.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// n bytes at off (from the pack file's start) into dst; false when they can't all be read
typedef bool (*PackRead)(void *user, void *dst, uint64_t n, uint64_t off);

// Up to `max` of the packs, spread over the whole file (0: every one). true: they are all as they should be (*checked: how
// many were looked at). false: why says what is wrong and where.
bool pack_check(PackRead rd, void *user, uint64_t size, uint32_t max, uint32_t *checked, char *why, size_t nwhy);

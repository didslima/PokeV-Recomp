// Saves of Scarlet / Violet made by the tests (test_sv_opposite_save.c, test_sv_save_edit.c): a trainer, a party and boxes, in
// the game's format. No game data.
#pragma once
#include "hle/sv_save_format.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define PARTY 0x3aa1a9adu
#define BOXES 0x0d66012cu
static uint8_t file[(2068 + 990 * 344) + 4096];
static size_t len;
static void block(uint32_t key, const uint8_t *d, uint32_t n) {
    uint8_t *p = file + len;
    p[0] = (uint8_t)key, p[1] = (uint8_t)(key >> 8), p[2] = (uint8_t)(key >> 16), p[3] = (uint8_t)(key >> 24);
    p[4] = 4, p[5] = (uint8_t)n, p[6] = (uint8_t)(n >> 8), p[7] = (uint8_t)(n >> 16), p[8] = (uint8_t)(n >> 24);
    memcpy(p + 9, d, n);
    Stream t = stream(key);
    for (uint32_t i = 0; i < 5 + n; i++) p[4 + i] ^= stream_at(&t, i);
    len += 9 + n;
}
static bool spoil, no_trainer;
static uint32_t trainer = 0xabcd1234, other_trainer;  // (other_trainer: the Pokémon's, not the save's)
static uint8_t origin;                                // (0: of the game that hasn't it)
static uint32_t form_arg;                             // of the next one made: 0 for a caught one
static bool ride;                                     // the next one made has the mark of the one the player rides
// A stored Pokémon, as PKHeX describes the format: written from the other side than the code under test reads it
static const char ORDER[24][5] = {"ABCD", "ABDC", "ACBD", "ACDB", "ADBC", "ADCB", "BACD", "BADC", "BCAD", "BCDA", "BDAC", "BDCA",
                                  "CABD", "CADB", "CBAD", "CBDA", "CDAB", "CDBA", "DABC", "DACB", "DBAC", "DBCA", "DCAB", "DCBA"};
static void mon(uint8_t *m, uint32_t ec, unsigned species, int met) {
    uint8_t part[4][80] = {{0}};
    part[0][0] = (uint8_t)species, part[0][1] = (uint8_t)(species >> 8), part[1][7] = 9, part[2][11] = 7;
    uint32_t by = other_trainer ? other_trainer : trainer;
    memcpy(part[0] + 0xc - 8, &by, 4), part[2][0xce - 168] = origin ? origin : species == 999 ? 50 : 51;
    uint32_t arg = ride ? 1 : form_arg;
    memcpy(part[2] + 0xd0 - 168, &arg, 4);
    part[3][0x125 - 248] = (uint8_t)(met | 0x80);  // (the top bit: the trainer's gender)
    memset(m, 0, 344), memcpy(m, &ec, 4);
    for (int i = 0; i < 4; i++) memcpy(m + 8 + 80 * i, part[ORDER[(ec >> 13 & 31) % 24][i] - 'A'], 80);
    uint16_t sum = 0, w;
    for (int i = 8; i < 328; i += 2) memcpy(&w, m + i, 2), sum = (uint16_t)(sum + w);
    memcpy(m + 6, &sum, 2);
    uint32_t x = ec;
    for (int i = 8; i < 328; i += 2) x = x * 0x41c64e6du + 0x6073u, memcpy(&w, m + i, 2), w ^= (uint16_t)(x >> 16), memcpy(m + i, &w, 2);
}
static unsigned rides = 999;  // (Violet's; the save may be opened in either)
typedef struct { unsigned species; int met, place; } Has;  // place: 0-5 the party, from 6 on the boxes (32 of 30, and the 30 after them); -1: none
static const Has NOBODY = {0, 0, -1}, MIRAIDON = {999, 72, 3}, KORAIDON = {998, 72, 700};
static uint32_t ec = 0x12345678;
static void put(const char *path, const void *d, size_t n) { FILE *f = fopen(path, "wb"); assert(f && fwrite(d, 1, n, f) == n && !fclose(f)); }
static size_t get(const char *path, void *d, size_t n) { FILE *f = fopen(path, "rb"); if (!f) return 0; n = fread(d, 1, n, f), fclose(f); return n; }
static void make(int number, Has h) {  // the number: the play time, all that differs between two saves of an adventure
    static uint8_t party[2068], boxes[990 * 344];
    memset(party, 0, sizeof party), memset(boxes, 0, sizeof boxes), len = 0;
    mon(party, ec * 31, 382, 72);  // (another met at 72)
    bool was = ride;               // the one the player rides, met at 68, where the game keeps it: in the first place after the 32 boxes
    ride = true, mon(boxes + 344 * 960, ec * 7, rides, 68), ride = was;
    if (h.place >= 0) mon(h.place < 6 ? party + 344 * h.place : boxes + 344 * (h.place - 6), ec, h.species, h.met);
    if (spoil) party[344 * h.place + 200] ^= 1;
    uint8_t me[104] = {0};
    memcpy(me, &trainer, 4), me[4] = 50;
    if (!no_trainer) block(0xe3e89bd1u, me, sizeof me);
    block(0x11111111, (const uint8_t *)&number, 4), block(PARTY, party, sizeof party), block(BOXES, boxes, sizeof boxes);
    pad(file, len), save_hash(file, len, file + len);
}

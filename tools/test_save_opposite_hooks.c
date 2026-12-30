// What fs.c tells the other game's legendary (runtime/hle/sv_opposite_save.c, sv_opposite_legendary.c; their own tests call them
// directly): each whole read of a save, each commit once the data is there, each read of a scene, and its layer, after the mods'
#include "test_host_fs.h"
#define SCENE "world/scene/a.trsog"

static uint8_t bytes[5000];
static uint32_t reads(Service *f, uint64_t off, uint64_t size) {
    uint64_t args[3] = {0, off, size};
    IpcReq q = {.cmd = 0, .data = (const uint8_t *)args, .nb = 1};
    q.b[0] = (IpcBuf){(uintptr_t)bytes, size};
    IpcResp r = {0};
    memset(&read_told, 0, sizeof read_told), read_told.size = 99, memset(&starters_told, 0, sizeof starters_told);
    file(f, &q, &r);
    return r.result;
}
static void reads_image(uint64_t off, uint64_t size) {
    uint64_t args[2] = {off, size};
    IpcReq q = {.cmd = 0, .data = (const uint8_t *)args, .nb = 1};
    q.b[0] = (IpcBuf){(uintptr_t)bytes, size};
    IpcResp r = {0};
    Storage st = {.fd = -1};
    Service s = {.state = &st};
    memset(&scene_told, 0, sizeof scene_told);
    storage(&s, &q, &r), assert(!r.result);
}

int main(int argc, char **argv) {
    assert(argc == 2);
#ifdef _WIN32
    _set_fmode(_O_BINARY);
#endif
    assert(!setenv("LARECOMP_SAVE_DIR", argv[1], 1)), g_on = 1;
    char dir[1100], path[1200];
    snprintf(dir, sizeof dir, "%s/save_0", argv[1]), snprintf(path, sizeof path, "%s/main", dir);
    assert(!mkdir(dir, 0755));
    for (int la = 0; la < 2; la++) {  // (Link's Awakening: nothing is told)
        put_file(path, 7, 4000);
        g_game_is_la = la, mounts_reset();
        Service *mount = open_host_fs("save_0");
        IpcResp o = open_file(mount, "/main", 1);
        assert(!o.result);
        Service *f = o.objects[0];
        // whole: its size, also when more was asked for
        for (uint64_t size = 4000; size <= 5000; size += 1000) {
            assert(!reads(f, 0, size) && bytes[3999] == 7);
            assert(la ? !read_told.n : read_told.n == 1 && read_told.size == 4000 && read_told.addr == (uintptr_t)bytes && !strcmp(read_told.path, path));
            // (sv_starter_raids.c: the same, and after it: off is how often the other was told by then)
            assert(la ? !starters_told.n : starters_told.n == 1 && starters_told.size == 4000 && starters_told.addr == (uintptr_t)bytes && starters_told.off == 1 && !strcmp(starters_told.path, path));
        }
        // a part of it, from the start or further on: 0, nothing is known. Past the end: no read at all
        for (uint64_t off = 0; off < 200; off += 100) assert(!reads(f, off, 100) && (la ? !read_told.n : read_told.n == 1 && !read_told.size) && !starters_told.n);
        reads(f, 4000, 100), assert(!read_told.n && !starters_told.n);
#ifndef _WIN32  // (its C library ends the program over a bad descriptor)
        HostFile *h = f->state;
        int fd = h->fd;
        h->fd = -1, reads(f, 0, 4000), h->fd = fd;  // it failed
        assert((la ? !read_told.n : read_told.n == 1 && !read_told.size) && !starters_told.n);
#endif
        close_file(f);
        // a commit: once, the folder, and the new save is there already
        o = open_file(mount, "/main", 2), assert(!o.result);
        assert(!write_file(o.objects[0], "\x22", 1, 1)), close_file(o.objects[0]);
        memset(&written_told, 0, sizeof written_told), assert(!commit_mount(mount));
        assert(la ? !written_told.n : written_told.n == 1 && !strcmp(written_told.path, dir) && written_told.size == 0x22);
    }
    g_game_is_la = 0;

    // scenes: the file's path, and where in it; other files aren't
    char host[1200];
    snprintf(host, sizeof host, "%s/scene.bin", argv[1]), put_file(host, 5, 0x400);
    ov_cap = ov_n = 1, ov = calloc(1, sizeof *ov), ov[0] = (Overlay){0x10000, 0x400, strdup(host), false, NULL};
    rom_nfiles = 1, rom_files = calloc(1, sizeof *rom_files);
    rom_files[0].off = 0x10000, rom_files[0].size = 0x400, rom_files[0].path = strdup(SCENE);
    reads_image(0x10000, 0x400), assert(scene_told.n == 1 && !strcmp(scene_told.path, SCENE) && !scene_told.off && scene_told.size == 0x400);
    assert(scene_told.addr == (uintptr_t)bytes && bytes[0] == 5);
    reads_image(0x10100, 0x80), assert(scene_told.n == 1 && scene_told.off == 0x100 && scene_told.size == 0x80);
    rom_files[0].path = strdup("world/other/a.trsog"), reads_image(0x10000, 0x400), assert(!scene_told.n);
    ov_n = 0;

    // the layer: none without it; the last one, with or without mods
    assert(!chdir(argv[1]));
    for (int mods = 0; mods < 2; mods++) {
        if (mods) assert(!mkdir("mods", 0755) && !mkdir("mods/a", 0755) && !mkdir("mods/a/romfs", 0755));
        opposite_layer = NULL, nlayers = -1, layer_init(), assert(nlayers == mods);
        opposite_layer = "cache/ours", nlayers = -1, layer_init(), assert(nlayers == mods + 1 && !strcmp(layer_root[mods], "cache/ours"));
    }
    puts("the other game's legendary: told of saves read and committed, of scenes, and its layer laid last - passed");
}

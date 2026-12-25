// HostFile / HostDir teardown cleanup (M5): guest threads unwound via kernel_stop_threads() on F1 -> Quit to Start
// Screen never send IPC close messages for open IFile / IDirectory objects. RT_ON_RESET(fs_reset) must drain and close
// every surviving host file descriptor and DIR* handle before save_lock_game_release(), without double-close or UAF,
// and leave the filesystem ready for a subsequent game boot.
#include "test_host_fs.h"
void romfs_layout_free(RomfsLayout *l) { (void)l; }

static int count_open_fds(void) {
    int n = 0;
#ifndef _WIN32
    for (int fd = 0; fd < 4096; fd++) n += fcntl(fd, F_GETFD) != -1;
#endif
    return n;
}

static IpcResp open_dir(Service *s, const char *p, uint32_t mode) {
    IpcReq q = {.cmd = 9, .data = (const uint8_t *)&mode, .nx = 1};
    q.x[0].addr = (uintptr_t)p;
    IpcResp r = {0};
    filesystem(s, &q, &r);
    return r;
}

static size_t count_live_tracked(void) {
    size_t n = 0;
    pthread_mutex_lock(&g_host_handles_lock);
    for (HostFile *f = g_live_files; f; f = f->next) n++;
    for (HostDir *d = g_live_dirs; d; d = d->next) n++;
    for (Storage *st = g_live_storages; st; st = st->next) n++;
    pthread_mutex_unlock(&g_host_handles_lock);
    return n;
}

int main(int argc, char **argv) {
    assert(argc == 2);
#ifdef _WIN32
    _set_fmode(_O_BINARY);
#endif
    char save0[1200], main_p[1300], extra_p[1300], backup_p[1300];
    snprintf(save0, sizeof save0, "%s/save_0", argv[1]);
    snprintf(main_p, sizeof main_p, "%s/main", save0);
    snprintf(extra_p, sizeof extra_p, "%s/extra.bin", save0);
    snprintf(backup_p, sizeof backup_p, "%s/backup-test", argv[1]);
    assert(!mkdir(save0, 0755));
    put_file(main_p, 0x42, 64);
    put_file(extra_p, 0x55, 32);

    const int base_fds = count_open_fds();
    HostFs fs = {.journaled = false};
    strlcpy(fs.root, save0, sizeof fs.root);
    Service mount = {.state = &fs};

    // 1. Normal file open/close returns tracked & OS fd counts to baseline.
    {
        IpcResp r = open_file(&mount, "/main", 3);
        assert(!r.result && r.nobjects == 1);
        assert(count_live_tracked() == 1);
        close_file(r.objects[0]);
        assert(count_live_tracked() == 0);
#ifndef _WIN32
        assert(count_open_fds() == base_fds);
#endif
    }

    // 2. Normal directory open/close returns tracked & OS fd counts to baseline.
    {
        IpcResp r = open_dir(&mount, "/", 3);
        assert(!r.result && r.nobjects == 1);
        assert(count_live_tracked() == 1);
        close_file(r.objects[0]);
        assert(count_live_tracked() == 0);
#ifndef _WIN32
        assert(count_open_fds() == base_fds);
#endif
    }

    // 3. Multiple open files + open directories + partially initialized objects surviving fs_reset().
    IpcResp f1 = open_file(&mount, "/main", 3);
    IpcResp f2 = open_file(&mount, "/extra.bin", 1);
    IpcResp d1 = open_dir(&mount, "/", 3);
    assert(!f1.result && f1.nobjects == 1);
    assert(!f2.result && f2.nobjects == 1);
    assert(!d1.result && d1.nobjects == 1);

    // Partially initialized tracked objects (fd = -1, DIR* = NULL) must be cleaned without close(-1)/closedir(NULL).
    HostFile *partial_f = calloc(1, sizeof *partial_f);
    partial_f->fd = -1;
    Service *partial_f_svc = service_new("IFile", file, partial_f);
    partial_f_svc->on_close = file_close;
    host_file_track(partial_f, partial_f_svc);

    HostDir *partial_d = calloc(1, sizeof *partial_d);
    partial_d->d = NULL;
    Service *partial_d_svc = service_new("IDirectory", directory, partial_d);
    partial_d_svc->on_close = dir_close;
    host_dir_track(partial_d, partial_d_svc);

    assert(count_live_tracked() == 5);
#ifndef _WIN32
    assert(count_open_fds() >= base_fds + 3);
#endif

    // Simulate teardown(): guest threads stopped without calling on_close; RT_ON_RESET(fs_reset) runs.
    fs_reset();
    assert(count_live_tracked() == 0);
#ifndef _WIN32
    assert(count_open_fds() == base_fds);
#endif

    // Stale Service pointers from before reset have state == NULL so invoking on_close is a safe no-op (no double-close/UAF).
    assert(f1.objects[0]->state == NULL && f2.objects[0]->state == NULL && d1.objects[0]->state == NULL);
    assert(partial_f_svc->state == NULL && partial_d_svc->state == NULL);
    f1.objects[0]->on_close(f1.objects[0]);
    f2.objects[0]->on_close(f2.objects[0]);
    d1.objects[0]->on_close(d1.objects[0]);
    partial_f_svc->on_close(partial_f_svc);
    partial_d_svc->on_close(partial_d_svc);
    free(f1.objects[0]);
    free(f2.objects[0]);
    free(d1.objects[0]);
    free(partial_f_svc);
    free(partial_d_svc);

    // 4. Repeated fs_reset() is idempotent.
    fs_reset();
    fs_reset();
    assert(count_live_tracked() == 0);
#ifndef _WIN32
    assert(count_open_fds() == base_fds);
#endif

    // 5. On Windows (and POSIX), save_0 can now be renamed aside for backup/restore without leaked open handles blocking it.
    assert(rename(save0, backup_p) == 0);
    assert(rename(backup_p, save0) == 0);

    // 6. Subsequent game boot after fs_reset() can open, write, read, and close fresh handles cleanly.
    {
        HostFs fs2 = {.journaled = false};
        strlcpy(fs2.root, save0, sizeof fs2.root);
        Service mount2 = {.state = &fs2};
        IpcResp nf = open_file(&mount2, "/main", 3);
        IpcResp nd = open_dir(&mount2, "/", 3);
        assert(!nf.result && nf.nobjects == 1 && !nd.result && nd.nobjects == 1);
        assert(count_live_tracked() == 2);
        const char msg[4] = {'O', 'K', '!', '\0'};
        assert(!write_file(nf.objects[0], msg, sizeof msg, 0));
        close_file(nf.objects[0]);
        close_file(nd.objects[0]);
        assert(count_live_tracked() == 0);
        assert(first_byte(main_p) == 'O');
#ifndef _WIN32
        assert(count_open_fds() == base_fds);
#endif
    }

    // 7. plain_storage (AOC / DLC IStorage) lifecycle: normal close + repeated boot/reset cycles leak 0 fds.
    for (int cycle = 0; cycle < 3; cycle++) {
        int sfd = open(extra_p, O_RDONLY | O_BINARY);
        assert(sfd >= 0);
        Storage *st = calloc(1, sizeof *st);
        st->fd = sfd;
        st->size = 32;
        Service *ssvc = service_new("IStorage(aoc)", plain_storage, st);
        ssvc->on_close = plain_storage_close;
        plain_storage_track(st, ssvc);
        assert(count_live_tracked() == 1);

        if (cycle == 0) {
            // Normal close releases fd and untrack cleanly.
            close_file(ssvc);
            assert(count_live_tracked() == 0);
#ifndef _WIN32
            assert(count_open_fds() == base_fds);
#endif
        } else {
            // Unclosed across fs_reset(): drained cleanly with zero leaked fds and safe post-reset on_close.
            fs_reset();
            assert(count_live_tracked() == 0);
            assert(ssvc->state == NULL);
#ifndef _WIN32
            assert(count_open_fds() == base_fds);
#endif
            ssvc->on_close(ssvc);
            free(ssvc);
        }
    }

    puts("HostFile / HostDir / Storage teardown handle cleanup: normal close, reset drain, repeated reset, rename, re-boot - passed");
    return 0;
}

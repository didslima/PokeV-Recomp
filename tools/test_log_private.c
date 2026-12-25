// runtime/log_private.h: what is hidden in the logs and what stays (tools/test_log_private.py). With a file name: that log, filtered.
#include "log_private.h"

static int g_failed;
static void check(const char *in, const char *want) {
    char out[512];
    size_t n = log_private(in, out, sizeof out);
    if (strcmp(out, want) || n != strlen(want)) printf("FAILED: %s\n  got:  %s\n  want: %s\n", in, out, want), g_failed = 1;
}
static void same(const char *in) { check(in, in); }

int main(int argc, char **argv) {
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        static char line[1 << 16];
        while (f && fgets(line, sizeof line, f)) log_err("%s", line);
        return f ? 0 : 1;
    }
    // public addresses, in the network services' lines only
    check("[linkplay] coop: mp: joining 203.0.113.7:47600 with the room code\n", "[linkplay] coop: mp: joining <public address>:47600 with the room code\n");
    check("[linkplay] friends join with mode = join:8.8.8.8 and", "[linkplay] friends join with mode = join:<public address> and");
    check("[linkplay] a 8.8.8.8, 100.63.1.1 (172.32.0.1).", "[linkplay] a <public address>, <public address> (<public address>).");
    same("[linkplay] 192.168.1.250 10.1.2.3 172.16.0.9 127.0.0.1 169.254.244.0/24 0.0.0.0:12345 100.64.0.1 255.255.255.255\n");
    same("[linkplay] 256.1.1.1 1.2.3 1.2.3.4.5 v1.2.3.4\n");
    same("[vk] driver 1.4.32.7\n");
    check("[vk] 1.4.32.7\n[bsd] 1.4.32.7\n[vk] 1.4.32.7\n", "[vk] 1.4.32.7\n[bsd] <public address>\n[vk] 1.4.32.7\n");
    // room codes and invites: the same code reads the same, another one doesn't, and neither shows
    char a[128], b[128], c[128];
    log_private("[linkplay] internet play: room code XB3M-93TJ-9C1M-HA9P\n", a, sizeof a);
    log_private("[linkplay] internet play: room code XB3M-93TJ-9C1M-HA9P\n", b, sizeof b);
    log_private("[linkplay] internet play: room code XB3M-93TJ-9C1M-HA9Q\n", c, sizeof c);
    if (strcmp(a, b) || !strcmp(a, c) || strstr(a, "XB3M") || !strstr(a, "room code <code #")) printf("FAILED: %s%s", a, c), g_failed = 1;
    log_private("[linkplay] PKV-C5RN-23DS-6RXB-3M93-TJ9C-1MHA-9PR2-M07T-6A.", a, sizeof a);
    if (strstr(a, "PKV") || strstr(a, "-") || a[strlen(a) - 1] != '.') printf("FAILED: %s\n", a), g_failed = 1;
    same("[linkplay] lcid 0100a3d008c5c000, mods 0000000000000000, a well-known LAN-only host\n");
    // the user name, in any line
    check("[paths] data: /home/maria/.local/share/pokev-recomp\n", "[paths] data: /home/<user>/.local/share/pokev-recomp\n");
    check("/var/home/maria/x and '/Users/Maria Silva/y'", "/var/home/<user>/x and '/Users/<user>/y'");
    check("[launcher] C:\\Users\\Maria Silva\\Games\\a.nsp: bad", "[launcher] C:\\Users\\<user>\\Games\\a.nsp: bad");
    check("C:/Users/m/x C:\\\\Users\\\\m\\\\x (/home/m)", "C:/Users/<user>/x C:\\\\Users\\\\<user>\\\\x (/home/<user>");
    check("/home/m\nnext", "/home/<user>\nnext");
    same("[fs] ui/home/icons/a.bntx not patched; romfs:/home/x arc/Users/y\n");
    // a small buffer: cut and ended, with the whole length returned; and the end of the string anywhere
    char s[8];
    if (log_private("0123456789", s, sizeof s) != 10 || strcmp(s, "0123456")) puts("FAILED: small buffer"), g_failed = 1;
    same(""), same("[linkplay] 8."), same("[linkplay] XB3M-"), same("/"), same("\\");
    if (!g_failed) puts("log_private: ok");
    return g_failed;
}

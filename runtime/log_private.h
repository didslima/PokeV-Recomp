// What the logs must not carry: players attach them to public issues (issue #180: both players' room code and a public
// address were in one). Every line of the runtime's log goes through log_err (rt.h's LOG too), which hides
//   - a public IPv4 address in the network services' lines, as <public address>. Private, link-local, loopback and
//     carrier-grade NAT ones stay: nobody reaches a PC by them, and they say what is wrong with a connection
//   - a Link Play room code or invite there, as <code #1a2b>: the same number on both PCs is the same code (16 bits
//     of a hash of 80 random ones: it doesn't give the code away)
//   - the system's user name in a path, in every line: /home/<user>/, /Users/<user>/, C:\Users\<user>\ .
// The addresses only in those lines: a driver's version can look like one. Header-only, C and C++; tools/test_log_private.py
#pragma once
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *p; size_t n, cap; } LogOut;  // (n counts on past cap: what the text needs)
static inline void logp_put(LogOut *o, const char *s, size_t k) {
    for (size_t i = 0; i < k; i++, o->n++) if (o->n + 1 < o->cap) o->p[o->n] = s[i];
}
static inline bool logp_digit(char c) { return c >= '0' && c <= '9'; }
static inline bool logp_alnum(char c) { return logp_digit(c) || ((c | 32) >= 'a' && (c | 32) <= 'z'); }

// The length of an IPv4 address at s, 0 when there is none; *pub: one the internet can reach
static inline size_t logp_ip4(const char *s, bool *pub) {
    unsigned v[4];
    const char *p = s;
    for (int i = 0; i < 4; i++) {
        if (i && *p++ != '.') return 0;
        int k = 0;
        for (v[i] = 0; logp_digit(*p) && k < 4; k++) v[i] = v[i] * 10 + (unsigned)(*p++ - '0');
        if (!k || k > 3 || v[i] > 255) return 0;
    }
    if (logp_alnum(*p) || (*p == '.' && logp_digit(p[1]))) return 0;
    *pub = !(v[0] == 0 || v[0] == 10 || v[0] == 127 || v[0] >= 224 || (v[0] == 100 && (v[1] & 0xC0) == 64) ||
             (v[0] == 169 && v[1] == 254) || (v[0] == 172 && (v[1] & 0xF0) == 16) || (v[0] == 192 && v[1] == 168));
    return (size_t)(p - s);
}

// The length of a room code (XXXX-XXXX-XXXX-XXXX) or an invite (PKV-XXXX-...) at s, 0 when there is none
static inline size_t logp_code(const char *s) {
    size_t i = 0, groups = 0;
    if ((s[0] | 32) == 'p' && (s[1] | 32) == 'k' && (s[2] | 32) == 'v' && s[3] == '-') i = 4;
    for (;;) {
        size_t k = 0;
        while (logp_alnum(s[i + k])) k++;
        if (k != 4 && !(groups >= 4 && k && k < 4)) return 0;
        i += k, groups++;
        if (s[i] != '-') break;
        i++;
    }
    return groups >= 4 ? i : 0;
}

// Past "/home/" (or /Users/, \Users\) when s, at the start of a path, is one; else 0
static inline size_t logp_home(const char *line, size_t at) {
    static const char *const k_home[] = {"/home/", "/Users/", "\\Users\\", "\\\\Users\\\\"};
    for (size_t i = 0; i < sizeof k_home / sizeof *k_home; i++) {
        size_t n = strlen(k_home[i]);
        if (strncmp(line + at, k_home[i], n)) continue;
        // (a game file's own .../ui/home/... is not one: the path must start here, or after a drive or Fedora's /var)
        bool start = !at || !(logp_alnum(line[at - 1]) || strchr("/\\_-.:", line[at - 1]));
        bool drive = at >= 2 && line[at - 1] == ':' && logp_alnum(line[at - 2]) && (at == 2 || !logp_alnum(line[at - 3]));
        bool var = at >= 4 && !strncmp(line + at - 4, "/var", 4);
        if (start || drive || var) return n;
    }
    return 0;
}

// in (a log line, or several) into out, with the private parts hidden; returns the length, as snprintf: more than
// cap - 1 when it did not fit
static inline size_t log_private(const char *in, char *out, size_t cap) {
    static const char *const k_net[] = {"[linkplay]", "[ldn]", "[bsd]", "[nifm]", "[sfdnsres]", "[nsd]", "[ssl]", "[bcat]"};
    LogOut o = {out, 0, cap};
    bool net = false;
    for (size_t i = 0; in[i];) {
        if (!i || in[i - 1] == '\n') {
            net = false;
            for (size_t k = 0; k < sizeof k_net / sizeof *k_net && !net; k++) net = !strncmp(in + i, k_net[k], strlen(k_net[k]));
        }
        size_t n;
        if ((in[i] == '/' || in[i] == '\\') && (n = logp_home(in, i))) {
            logp_put(&o, in + i, n);
            logp_put(&o, "<user>", 6);
            i += n;
            while (in[i] && !strchr("/\\:\"',;\r\n", in[i])) i++;  // (a name may have spaces)
            continue;
        }
        if (net && logp_alnum(in[i]) && (!i || !(logp_alnum(in[i - 1]) || in[i - 1] == '-' || in[i - 1] == '.'))) {
            bool pub = false;
            if (logp_digit(in[i]) && (n = logp_ip4(in + i, &pub)) && pub) {
                logp_put(&o, "<public address>", 16);
                i += n;
                continue;
            }
            if ((n = logp_code(in + i))) {
                uint32_t h = 2166136261u;
                for (size_t k = 0; k < n; k++) h = (h ^ (uint8_t)in[i + k]) * 16777619u;
                char b[32];
                int bn = snprintf(b, sizeof b, "<code #%04x>", (unsigned)((h ^ h >> 16) & 0xFFFF));
                logp_put(&o, b, (size_t)bn);
                i += n;
                continue;
            }
        }
        logp_put(&o, in + i, 1);
        i++;
    }
    if (cap) out[o.n < cap ? o.n : cap - 1] = 0;
    return o.n;
}

// One write per line: stderr is unbuffered (main.c / platform: crash logs aren't lost), and Windows' CRT then wrote a
// formatted line as dozens of separate WriteFile calls - the 2-second stats line cost ~40 ms, a hitch every 2 s.
static inline void __attribute__((format(printf, 1, 0))) log_errv(const char *fmt, va_list ap) {
    char a[2048], b[2560], *raw = a, *out = b, *big = NULL, *big_out = NULL;
    va_list again;
    va_copy(again, ap);
    int n = vsnprintf(a, sizeof a, fmt, ap);
    if (n >= 0 && (size_t)n >= sizeof a && (big = (char *)malloc((size_t)n + 1))) vsnprintf(raw = big, (size_t)n + 1, fmt, again);
    va_end(again);
    if (n >= 0) {  // (no memory for a long one: cut, never written unhidden)
        size_t k = log_private(raw, b, sizeof b);
        if (k >= sizeof b) {
            if ((big_out = (char *)malloc(k + 1))) log_private(raw, out = big_out, k + 1);
            else k = sizeof b - 1;
        }
        fwrite(out, 1, k, stderr);
    }
    free(big);
    free(big_out);
}
static inline void __attribute__((format(printf, 1, 2))) log_err(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_errv(fmt, ap);
    va_end(ap);
}

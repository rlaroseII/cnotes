/*
 * The network tools' shared parts: a SHA-256 of its own (cnotes links no
 * crypto library; this is only to name a file in the log, not to protect
 * anything), the evidence folder, the source address for the log, the
 * activity log, and the job model.
 */
#define _XOPEN_SOURCE 700
#include "evidence.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#ifndef _WIN32
#include <ifaddrs.h>
#endif

/* --- SHA-256 (FIPS 180-4) --------------------------------------------- */

typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t n;
} Sha;

static uint32_t ror(uint32_t x, int k)
{
    return x >> k | x << (32 - k);
}

static void sha_block(Sha *s, const uint8_t *p)
{
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2
    };
    uint32_t w[64] = { 0 };
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 |
               (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5],
             g = s->h[6], hh = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = hh + S1 + ch + K[i] + w[i];
        uint32_t S0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    s->h[0] += a;
    s->h[1] += b;
    s->h[2] += c;
    s->h[3] += d;
    s->h[4] += e;
    s->h[5] += f;
    s->h[6] += g;
    s->h[7] += hh;
}

static void sha_init(Sha *s)
{
    s->h[0] = 0x6a09e667;
    s->h[1] = 0xbb67ae85;
    s->h[2] = 0x3c6ef372;
    s->h[3] = 0xa54ff53a;
    s->h[4] = 0x510e527f;
    s->h[5] = 0x9b05688c;
    s->h[6] = 0x1f83d9ab;
    s->h[7] = 0x5be0cd19;
    s->len = 0;
    s->n = 0;
}

static void sha_update(Sha *s, const uint8_t *p, size_t n)
{
    s->len += n;
    while (n) {
        size_t take = 64 - s->n < n ? 64 - s->n : n;
        memcpy(s->buf + s->n, p, take);
        s->n += take;
        p += take;
        n -= take;
        if (s->n == 64) {
            sha_block(s, s->buf);
            s->n = 0;
        }
    }
}

static void sha_final(Sha *s, char *out)
{
    uint64_t bits = s->len * 8;
    uint8_t pad = 0x80;
    sha_update(s, &pad, 1);
    uint8_t zero = 0;
    while (s->n != 56)
        sha_update(s, &zero, 1);
    uint8_t lb[8];
    for (int i = 0; i < 8; i++)
        lb[i] = (uint8_t)(bits >> (56 - i * 8));
    sha_update(s, lb, 8);
    for (int i = 0; i < 8; i++)
        snprintf(out + i * 8, 9, "%08x", s->h[i]);
}

void ev_sha256_hex(const void *data, size_t n, char *out)
{
    Sha s;
    sha_init(&s);
    sha_update(&s, data, n);
    sha_final(&s, out);
}

int ev_sha256_file(const char *path, char *out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    Sha s;
    sha_init(&s);
    uint8_t chunk[65536];
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0)
        sha_update(&s, chunk, got);
    int bad = ferror(f);
    fclose(f);
    if (bad)
        return -1;
    sha_final(&s, out);
    return 0;
}

/* --- the evidence folder ---------------------------------------------- */

void ev_dir(const Settings *s, const char *tool, char *out, size_t n)
{
    const char *ev = s->evidence_folder[0] ? s->evidence_folder : "evidence";
    snprintf(out, n, "%s/%s", ev, tool);
}

/* --- the source address ------------------------------------------------ */

void ev_source(char *out, size_t n)
{
    snprintf(out, n, "local");
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return;
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    to.sin_addr.s_addr = inet_addr("192.0.2.1");    /* TEST-NET-1: connect sends nothing for UDP */
    char ip[64] = "";
    if (connect(fd, (struct sockaddr *)&to, sizeof to) == 0) {
        struct sockaddr_in me;
        socklen_t ml = sizeof me;
        if (getsockname(fd, (struct sockaddr *)&me, &ml) == 0)
            inet_ntop(AF_INET, &me.sin_addr, ip, sizeof ip);
    }
    close(fd);
    if (!ip[0])
        return;
#ifndef _WIN32
    struct ifaddrs *ifa, *i;
    char iface[64] = "";
    if (getifaddrs(&ifa) == 0) {
        for (i = ifa; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET)
                continue;
            char a[64];
            inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, a, sizeof a);
            if (!strcmp(a, ip)) {
                snprintf(iface, sizeof iface, "%s", i->ifa_name);
                break;
            }
        }
        freeifaddrs(ifa);
    }
    if (iface[0])
        snprintf(out, n, "%s (%s)", ip, iface);
    else
        snprintf(out, n, "%s", ip);
#else
    snprintf(out, n, "%s", ip);
#endif
}

/* --- the activity log -------------------------------------------------- */

void ev_duration(long seconds, char *out, size_t n)
{
    if (seconds < 0) {
        out[0] = '\0';
        return;
    }
    if (seconds >= 3600)
        snprintf(out, n, "%ldh%02ldm", seconds / 3600, seconds % 3600 / 60);
    else if (seconds >= 60)
        snprintf(out, n, "%ldm%02lds", seconds / 60, seconds % 60);
    else
        snprintf(out, n, "%lds", seconds);
}

static char *log_path(const char *root)
{
    Buf b = {0};
    buf_adds(&b, root);
    buf_adds(&b, "/log.md");
    return buf_take(&b);
}

static void when_utc(char *out, size_t n)
{
    time_t t = cn_now();
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(out, n, "%Y-%m-%dT%H:%M:%SZ", &tmv);
}

/* The log's text with `line` added under the "## Activity" heading
 * (keeping the newest last), or a new log. Caller frees. */
static char *append_line(const char *old, const char *line)
{
    Buf b = {0};
    if (!old || !*old) {
        buf_adds(&b, "# Activity log\n\nWhat cnotes ran, in UTC. One line per run.\n\n"
                     "## Activity\n");
    } else {
        buf_adds(&b, old);
        if (b.len && b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        if (!strstr(b.s, "\n## Activity\n") && strncmp(b.s, "## Activity\n", 12) != 0)
            buf_adds(&b, "\n## Activity\n");
    }
    buf_adds(&b, line);
    if (line[0] && line[strlen(line) - 1] != '\n')
        buf_adds(&b, "\n");
    return buf_take(&b);
}

static void log_write(const char *root, const char *line)
{
    char *path = log_path(root);
    char *old = read_file(path);
    char *done = append_line(old, line);
    write_file_atomic(path, done, strlen(done));     /* best effort */
    free(done);
    free(old);
    free(path);
}

/* A value for the log line: newlines and pipes to spaces, cut to 300. */
static void clean(const char *s, char *out, size_t n)
{
    size_t k = 0;
    for (; s && *s && k + 1 < n && k < 300; s++)
        out[k++] = (*s == '\n' || *s == '\r' || *s == '\t' || *s == '|') ? ' ' : *s;
    out[k] = '\0';
}

void ev_log(const char *root, const char *cmd, int exit_code, long seconds, const char *sha)
{
    char when[40], src[80], dur[24], c[320];
    when_utc(when, sizeof when);
    ev_source(src, sizeof src);
    ev_duration(seconds, dur, sizeof dur);
    clean(cmd, c, sizeof c);
    Buf line = {0};
    buf_adds(&line, when);
    buf_adds(&line, " | src ");
    buf_adds(&line, src);
    buf_adds(&line, " | ");
    buf_adds(&line, c);
    char tail[80];
    snprintf(tail, sizeof tail, " | exit %d", exit_code);
    buf_adds(&line, tail);
    if (dur[0]) {
        buf_adds(&line, " | ");
        buf_adds(&line, dur);
    }
    if (sha && *sha) {
        buf_adds(&line, " | sha256 ");
        char s[20];
        snprintf(s, sizeof s, "%.16s", sha);
        buf_adds(&line, s);
    }
    log_write(root, line.s);
    buf_free(&line);
}

void ev_log_note(const char *root, const char *text)
{
    char when[40], t[320];
    when_utc(when, sizeof when);
    clean(text, t, sizeof t);
    Buf line = {0};
    buf_adds(&line, when);
    buf_adds(&line, " | note | ");
    buf_adds(&line, t);
    log_write(root, line.s);
    buf_free(&line);
}

/* --- jobs -------------------------------------------------------------- */

static char *jobs_dir(const char *root)
{
    return cn_state_path(root, "jobs");
}

void ev_job_write(const char *root, const char *id, const char *fields)
{
    char *dir = jobs_dir(root);
    if (!dir)
        return;
    Buf p = {0};
    buf_adds(&p, dir);
    buf_adds(&p, "/");
    buf_adds(&p, id);
    buf_adds(&p, ".job");
    cn_mkdir_parents(p.s);
    char *old = read_file(p.s);
    Buf all = {0};
    buf_adds(&all, old ? old : "");
    buf_adds(&all, fields);
    write_file_atomic(p.s, all.s, all.len);
    free(old);
    buf_free(&all);
    buf_free(&p);
    free(dir);
}

char *ev_job_read(const char *root, const char *id)
{
    char *dir = jobs_dir(root);
    if (!dir)
        return NULL;
    Buf p = {0};
    buf_adds(&p, dir);
    buf_adds(&p, "/");
    buf_adds(&p, id);
    buf_adds(&p, ".job");
    char *t = read_file(p.s);
    buf_free(&p);
    free(dir);
    return t;
}

void ev_job_field(const char *text, const char *key, char *out, size_t n)
{
    out[0] = '\0';
    size_t kl = strlen(key);
    for (const char *p = text; p && *p;) {     /* the last one wins */
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > kl && !strncmp(p, key, kl) && p[kl] == '=')
            snprintf(out, n, "%.*s", (int)(len - kl - 1), p + kl + 1);
        p = e ? e + 1 : NULL;
    }
}

void ev_progress(const char *logpath, char *out, size_t n)
{
    out[0] = '\0';
    char *t = logpath ? read_file(logpath) : NULL;
    if (!t)
        return;
    const char *best = NULL;
    for (const char *p = t; (p = strstr(p, "% done")); p++)
        best = p;
    if (!best)                              /* ffuf/masscan "N/M" style, last line with a digit */
        for (const char *p = t; *p; p++)
            if (*p == '\n' && p[1])
                best = NULL;
    if (best) {
        const char *s = best;
        while (s > t && s[-1] != '\n')
            s--;
        const char *e = strchr(best, '\n');
        const char *about = strstr(s, "About ");
        if (about && about < best)
            s = about;
        snprintf(out, n, "%.*s", (int)((e ? e : best + strlen(best)) - s), s);
    }
    free(t);
}

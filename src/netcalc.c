/*
 * The subnet calculator: parses an address with a prefix or a netmask,
 * works out the network, its range and its kind, and splits it.
 * Addresses are kept as 16 bytes, most significant first, so IPv4 and
 * IPv6 share the bit arithmetic.
 */
#include "netcalc.h"

#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int addr_bytes(int v6)
{
    return v6 ? 16 : 4;
}

/* Network and last address from addr and prefix. */
static void fill(NetRange *r)
{
    int nb = addr_bytes(r->v6);
    for (int i = 0; i < nb; i++) {
        int bits = r->prefix - i * 8;       /* prefix bits in this byte */
        unsigned char m = bits >= 8 ? 0xFF : bits <= 0 ? 0 : (unsigned char)(0xFF << (8 - bits));
        r->net[i] = r->addr[i] & m;
        r->last[i] = (unsigned char)(r->addr[i] | (unsigned char)~m);
    }
}

int net_is_mask(const char *s, int *prefix)
{
    unsigned char b[4];
    if (inet_pton(AF_INET, s, b) != 1)
        return 0;
    uint32_t m = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    int p = 0;
    while (p < 32 && (m & (0x80000000u >> p)))
        p++;
    if (p < 32 && (m << p) != 0)            /* a one after a zero */
        return 0;
    *prefix = p;
    return 1;
}

int net_parse(const char *in, const char *mask, NetRange *r, char *err, size_t errlen)
{
    memset(r, 0, sizeof *r);
    char a[128];
    while (*in == ' ' || *in == '\t')
        in++;
    size_t n = strlen(in);
    while (n && (in[n - 1] == ' ' || in[n - 1] == '\t'))
        n--;
    if (!n || n >= sizeof a) {
        snprintf(err, errlen, "'%.*s' is not an address (10.0.0.0/24, 2001:db8::/48)",
                 (int)(n < 60 ? n : 60), in);
        return -1;
    }
    memcpy(a, in, n);
    a[n] = '\0';
    char *slash = strchr(a, '/');
    const char *after = NULL;
    if (slash) {
        *slash = '\0';
        after = slash + 1;
        if (mask) {
            snprintf(err, errlen, "'%s' has a /, so it needs no netmask after it", in);
            return -1;
        }
    } else if (mask) {
        after = mask;
    }
    char *pct = strchr(a, '%');             /* fe80::1%eth0: the zone is not ours */
    if (pct)
        *pct = '\0';
    if (inet_pton(AF_INET, a, r->addr) == 1) {
        r->v6 = 0;
    } else if (inet_pton(AF_INET6, a, r->addr) == 1) {
        r->v6 = 1;
    } else {
        snprintf(err, errlen, "'%s' is not an IPv4 or IPv6 address", a);
        return -1;
    }
    int max = r->v6 ? 128 : 32;
    r->prefix = max;
    if (after) {
        char *end = NULL;
        long p = strtol(after, &end, 10);
        if (*after >= '0' && *after <= '9' && end && !*end && p >= 0 && p <= max) {
            r->prefix = (int)p;
        } else if (!r->v6 && strchr(after, '.')) {
            int pm;
            if (!net_is_mask(after, &pm)) {
                snprintf(err, errlen, "'%s' is not a netmask (255.255.252.0, or /22)", after);
                return -1;
            }
            r->prefix = pm;
        } else {
            snprintf(err, errlen, "'%s' is not a prefix length (0 to %d)", after, max);
            return -1;
        }
    }
    fill(r);
    return 0;
}

void net_addr_str(int v6, const unsigned char *a, char *out, size_t n)
{
    if (!inet_ntop(v6 ? AF_INET6 : AF_INET, a, out, (socklen_t)n))
        snprintf(out, n, "?");
}

/* Does r's network lie inside pfx/len? (pfx: the bytes, most first) */
static int within(const NetRange *r, const unsigned char *pfx, int len)
{
    if (r->prefix < len)
        return 0;
    for (int i = 0; i < len; i++) {
        int bit = 7 - i % 8;
        if (((r->net[i / 8] >> bit) & 1) != ((pfx[i / 8] >> bit) & 1))
            return 0;
    }
    return 1;
}

const char *net_kind(const NetRange *r)
{
    static const struct { int v6; unsigned char p[16]; int len; const char *what; } K[] = {
        { 0, { 10 }, 8, "private (RFC 1918)" },
        { 0, { 172, 16 }, 12, "private (RFC 1918)" },
        { 0, { 192, 168 }, 16, "private (RFC 1918)" },
        { 0, { 100, 64 }, 10, "carrier-grade NAT (RFC 6598)" },
        { 0, { 127 }, 8, "loopback" },
        { 0, { 169, 254 }, 16, "link-local (APIPA)" },
        { 0, { 192, 0, 2 }, 24, "documentation (RFC 5737)" },
        { 0, { 198, 51, 100 }, 24, "documentation (RFC 5737)" },
        { 0, { 203, 0, 113 }, 24, "documentation (RFC 5737)" },
        { 0, { 198, 18 }, 15, "benchmarking (RFC 2544)" },
        { 0, { 224 }, 4, "multicast" },
        { 0, { 255, 255, 255, 255 }, 32, "broadcast" },
        { 0, { 240 }, 4, "reserved" },
        { 0, { 0 }, 8, "\"this network\" (0.0.0.0/8)" },
        { 1, { 0 }, 128, "unspecified (::)" },
        { 1, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, 128, "loopback" },
        { 1, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF }, 96, "IPv4-mapped" },
        { 1, { 0xFE, 0x80 }, 10, "link-local" },
        { 1, { 0xFC }, 7, "unique local (ULA, RFC 4193)" },
        { 1, { 0xFF }, 8, "multicast" },
        { 1, { 0x20, 0x01, 0x0D, 0xB8 }, 32, "documentation (RFC 3849)" },
        { 1, { 0x20 }, 3, "global unicast" },
    };
    for (size_t i = 0; i < sizeof K / sizeof K[0]; i++)
        if (K[i].v6 == r->v6 && within(r, K[i].p, K[i].len))
            return K[i].what;
    if (!r->v6 && r->prefix < 8)
        return "mixed (a range this wide spans several kinds)";
    return r->v6 ? "reserved" : "public";
}

/* 2^bits as text: exact up to 2^64, else "2^N". */
static void pow2_str(int bits, char *out, size_t n)
{
    if (bits < 64)
        snprintf(out, n, "%llu", 1ULL << bits);
    else if (bits == 64)
        snprintf(out, n, "18446744073709551616");
    else
        snprintf(out, n, "2^%d", bits);
}

static void line(Buf *out, const char *name, const char *value)
{
    char row[300];
    snprintf(row, sizeof row, "  %-11s %s\n", name, value);
    buf_adds(out, row);
}

void net_report(const NetRange *r, Buf *out)
{
    char a[64], net[64], last[64], v[200];
    net_addr_str(r->v6, r->addr, a, sizeof a);
    net_addr_str(r->v6, r->net, net, sizeof net);
    net_addr_str(r->v6, r->last, last, sizeof last);
    int host = (r->v6 ? 128 : 32) - r->prefix;
    if (memcmp(r->addr, r->net, (size_t)addr_bytes(r->v6)))
        line(out, "address", a);
    snprintf(v, sizeof v, "%s/%d", net, r->prefix);
    line(out, "network", v);
    if (!r->v6) {
        unsigned char m[4], w[4];
        uint32_t mask = r->prefix ? 0xFFFFFFFFu << (32 - r->prefix) : 0;
        for (int i = 0; i < 4; i++) {
            m[i] = (unsigned char)(mask >> (24 - 8 * i));
            w[i] = (unsigned char)~m[i];
        }
        char ms[20], ws[20];
        net_addr_str(0, m, ms, sizeof ms);
        net_addr_str(0, w, ws, sizeof ws);
        line(out, "netmask", ms);
        line(out, "wildcard", ws);
        unsigned long long total = 1ULL << host;
        if (host >= 2) {
            unsigned char f[4], l[4];
            memcpy(f, r->net, 4);
            memcpy(l, r->last, 4);
            f[3]++;                         /* (the network's last byte is even) */
            l[3]--;                         /* (the broadcast's is odd) */
            char fs[20], ls[20];
            net_addr_str(0, f, fs, sizeof fs);
            net_addr_str(0, l, ls, sizeof ls);
            line(out, "broadcast", last);
            snprintf(v, sizeof v, "%s - %s", fs, ls);
            line(out, "hosts", v);
            snprintf(v, sizeof v, "%llu (of %llu addresses)", total - 2, total);
            line(out, "usable", v);
        } else if (host == 1) {
            snprintf(v, sizeof v, "%s - %s", net, last);
            line(out, "hosts", v);
            line(out, "usable", "2 (a point-to-point link, RFC 3021: no broadcast)");
        } else {
            line(out, "hosts", net);
            line(out, "usable", "1 (a single host)");
        }
    } else {
        line(out, "first", net);
        line(out, "last", last);
        char cnt[40];
        pow2_str(host, cnt, sizeof cnt);
        if (host > 64) {
            char s64[40];
            pow2_str(host - 64, s64, sizeof s64);
            snprintf(v, sizeof v, "%s (%s /64 networks)", cnt, s64);
        } else {
            snprintf(v, sizeof v, "%s", cnt);
        }
        line(out, "addresses", v);
    }
    line(out, "kind", net_kind(r));
}

static void jstr(Buf *out, const char *key, const char *val, int comma)
{
    buf_adds(out, "\"");
    buf_adds(out, key);
    buf_adds(out, "\": \"");
    for (const char *p = val; *p; p++) {    /* (our own text: only " to escape) */
        if (*p == '"' || *p == '\\')
            buf_adds(out, "\\");
        buf_add(out, p, 1);
    }
    buf_adds(out, comma ? "\", " : "\"");
}

void net_report_json(const NetRange *r, Buf *out)
{
    char a[64], net[64], last[64], v[128];
    net_addr_str(r->v6, r->addr, a, sizeof a);
    net_addr_str(r->v6, r->net, net, sizeof net);
    net_addr_str(r->v6, r->last, last, sizeof last);
    int host = (r->v6 ? 128 : 32) - r->prefix;
    buf_adds(out, "{");
    jstr(out, "address", a, 1);
    jstr(out, "network", net, 1);
    snprintf(v, sizeof v, "\"prefix\": %d, \"version\": %d, ", r->prefix, r->v6 ? 6 : 4);
    buf_adds(out, v);
    if (!r->v6) {
        unsigned char m[4];
        uint32_t mask = r->prefix ? 0xFFFFFFFFu << (32 - r->prefix) : 0;
        for (int i = 0; i < 4; i++)
            m[i] = (unsigned char)(mask >> (24 - 8 * i));
        char ms[20];
        net_addr_str(0, m, ms, sizeof ms);
        jstr(out, "netmask", ms, 1);
        for (int i = 0; i < 4; i++)
            m[i] = (unsigned char)~m[i];
        net_addr_str(0, m, ms, sizeof ms);
        jstr(out, "wildcard", ms, 1);
        unsigned long long total = 1ULL << host;
        unsigned char f[4], l[4];
        memcpy(f, r->net, 4);
        memcpy(l, r->last, 4);
        if (host >= 2) {
            f[3]++;
            l[3]--;
            jstr(out, "broadcast", last, 1);
        } else {
            buf_adds(out, "\"broadcast\": null, ");
        }
        char fs[20], ls[20];
        net_addr_str(0, f, fs, sizeof fs);
        net_addr_str(0, l, ls, sizeof ls);
        jstr(out, "first", fs, 1);
        jstr(out, "last", ls, 1);
        snprintf(v, sizeof v, "\"addresses\": \"%llu\", \"usable\": \"%llu\", ", total,
                 host >= 2 ? total - 2 : total);
        buf_adds(out, v);
    } else {
        jstr(out, "first", net, 1);
        jstr(out, "last", last, 1);
        char cnt[40];
        pow2_str(host, cnt, sizeof cnt);
        jstr(out, "addresses", cnt, 1);
        jstr(out, "usable", cnt, 1);
    }
    jstr(out, "kind", net_kind(r), 0);
    buf_adds(out, "}");
}

/* bytes += 1 << (nbits - 1 - bit), from bit `bit` (counted from the top). */
static void add_at(unsigned char *b, int nb, int bit)
{
    int i = bit / 8;
    unsigned v = 1u << (7 - bit % 8);
    while (i >= 0 && v) {
        unsigned s = b[i] + v;
        b[i] = (unsigned char)s;
        v = s >> 8;
        i--;
    }
    (void)nb;
}

int net_split(const NetRange *r, int to, size_t max, StrVec *out, size_t *total,
              char *err, size_t errlen)
{
    int top = r->v6 ? 128 : 32;
    if (to <= r->prefix || to > top) {
        snprintf(err, errlen, "--split needs a longer prefix than /%d (up to /%d)", r->prefix,
                 top);
        return -1;
    }
    int bits = to - r->prefix;
    *total = bits >= (int)(sizeof(size_t) * 8) ? SIZE_MAX : (size_t)1 << bits;
    unsigned char cur[16];
    memcpy(cur, r->net, sizeof cur);
    for (size_t k = 0; k < *total && k < max; k++) {
        char s[64], row[80];
        net_addr_str(r->v6, cur, s, sizeof s);
        snprintf(row, sizeof row, "%s/%d", s, to);
        sv_push(out, xstrdup(row));
        add_at(cur, addr_bytes(r->v6), to - 1);
    }
    return 0;
}

/*
 * The network checks and packet captures (nettools.h).
 */
#define _POSIX_C_SOURCE 200809L
#include "nettools.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>

static const char *const NAMES[NT_COUNT] = { "ping", "trace", "dns", "port", "http" };

int nettool_kind(const char *name)
{
    for (int k = 0; name && k < NT_COUNT; k++)
        if (!strcmp(name, NAMES[k]))
            return k;
    return -1;
}

const char *nettool_name(int kind)
{
    return kind >= 0 && kind < NT_COUNT ? NAMES[kind] : "";
}

void nettool_word(Buf *b, const char *w)
{
    int plain = *w != '\0';
    for (const char *p = w; *p && plain; p++)
        plain = isalnum((unsigned char)*p) || strchr("._:/@%+,=-", *p);
    if (plain) {
        buf_adds(b, w);
        return;
    }
    buf_adds(b, "'");
    for (const char *p = w; *p; p++) {
        if (*p == '\'')
            buf_adds(b, "'\\''");
        else
            buf_add(b, p, 1);
    }
    buf_adds(b, "'");
}

int nettool_target_ok(const char *w)
{
    if (!w || !*w || *w == '-' || strlen(w) > 255)
        return 0;
    for (const char *p = w; *p; p++)
        if ((unsigned char)*p <= ' ' || *p == 0x7f)
            return 0;
    return 1;
}

static int all_digits(const char *s)
{
    return *s && strspn(s, "0123456789") == strlen(s);
}

int nettool_lines(int kind, const StrVec *words, const char *exe, int (*have)(const char *),
                  StrVec *out, char *err, size_t en)
{
    if (!words->len || !nettool_target_ok(words->items[0])) {
        snprintf(err, en, words->len ? "'%.100s' is not a host, an address or a web address"
                                     : "%s what? give a host, an address or a host's note",
                 words->len ? words->items[0] : nettool_name(kind));
        return -1;
    }
    const char *t = words->items[0];
    Buf b = {0};
    switch (kind) {
    case NT_PING:
        if (words->len > 1) {
            snprintf(err, en, "ping takes one host (cnotes stops it after 4 answers)");
            return -1;
        }
        buf_adds(&b, "ping -c 4 ");
        nettool_word(&b, t);
        break;
    case NT_TRACE:
        if (words->len > 1) {
            snprintf(err, en, "trace takes one host");
            return -1;
        }
        if (have("mtr"))
            buf_adds(&b, "mtr -r -n -c 5 ");    /* (its report mode: no full screen) */
        else if (have("traceroute"))
            buf_adds(&b, "traceroute -n ");
        else if (have("tracepath"))
            buf_adds(&b, "tracepath -n ");
        else {
            snprintf(err, en, "trace needs mtr (dnf or apt install mtr), traceroute or tracepath");
            return -1;
        }
        nettool_word(&b, t);
        break;
    case NT_DNS: {
        const char *type = NULL, *server = NULL;
        for (size_t i = 1; i < words->len; i++) {
            const char *w = words->items[i];
            if (w[0] == '@' && nettool_target_ok(w + 1) && !server)
                server = w + 1;
            else if (!type && *w && strlen(w) <= 10 && strspn(w,
                     "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") == strlen(w))
                type = w;
            else {
                snprintf(err, en, "dns NAME [TYPE] [@SERVER]: '%.60s' is neither", w);
                return -1;
            }
        }
        if (have("dig")) {
            buf_adds(&b, "dig +noall +answer +stats ");
            nettool_word(&b, t);
            if (type) {
                buf_adds(&b, " ");
                nettool_word(&b, type);
            }
            if (server) {
                buf_adds(&b, " @");
                nettool_word(&b, server);
            }
        } else if (have("host")) {
            buf_adds(&b, "host ");
            if (type) {
                buf_adds(&b, "-t ");
                nettool_word(&b, type);
                buf_adds(&b, " ");
            }
            nettool_word(&b, t);
            if (server) {
                buf_adds(&b, " ");
                nettool_word(&b, server);
            }
        } else if (have("nslookup")) {
            buf_adds(&b, "nslookup ");
            if (type) {
                buf_adds(&b, "-type=");
                nettool_word(&b, type);
                buf_adds(&b, " ");
            }
            nettool_word(&b, t);
            if (server) {
                buf_adds(&b, " ");
                nettool_word(&b, server);
            }
        } else {
            snprintf(err, en, "dns needs dig (dnf install bind-utils; apt install dnsutils), "
                     "host or nslookup");
            return -1;
        }
        break;
    }
    case NT_PORT:
        if (words->len < 2) {
            snprintf(err, en, "port HOST PORT...: which port? (port web01 443)");
            return -1;
        }
        for (size_t i = 1; i < words->len; i++) {
            long p = all_digits(words->items[i]) && strlen(words->items[i]) < 6
                     ? strtol(words->items[i], NULL, 10) : 0;
            if (p < 1 || p > 65535 || i > 16) {
                snprintf(err, en, i > 16 ? "port: 16 ports at most"
                         : "port: '%.20s' is not a port number (1 to 65535)", words->items[i]);
                return -1;
            }
        }
        nettool_word(&b, exe);
        buf_adds(&b, " net port");
        for (size_t i = 0; i < words->len; i++) {
            buf_adds(&b, " ");
            nettool_word(&b, words->items[i]);
        }
        break;
    case NT_HTTP: {
        if (words->len > 1) {
            snprintf(err, en, "http takes one web address");
            return -1;
        }
        if (!have("curl")) {
            snprintf(err, en, "http needs curl (dnf or apt install curl)");
            return -1;
        }
        Buf url = {0};
        if (!strstr(t, "://"))
            buf_adds(&url, "https://");
        buf_adds(&url, t);
        buf_adds(&b, "curl -sS -o /dev/null -D - -L --max-time 15 -w ");
        nettool_word(&b, "%{http_code} after %{num_redirects} redirect(s): %{url_effective}\\n"
                     "dns %{time_namelookup}s  connect %{time_connect}s  "
                     "tls %{time_appconnect}s  first byte %{time_starttransfer}s  "
                     "total %{time_total}s\\n");
        buf_adds(&b, " ");
        nettool_word(&b, url.s);
        buf_free(&url);
        break;
    }
    default:
        snprintf(err, en, "not a check: ping, trace, dns, port or http");
        return -1;
    }
    sv_push(out, buf_take(&b));
    return 0;
}

static long long ms_since(const struct timespec *t0)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)(t.tv_sec - t0->tv_sec) * 1000 + (t.tv_nsec - t0->tv_nsec) / 1000000;
}

int nettool_port(const char *host, int port, int timeout_ms, char *said, size_t n)
{
    char ps[8];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_socktype = SOCK_STREAM;
    int g = getaddrinfo(host, ps, &hints, &res);
    if (g != 0 || !res) {
        snprintf(said, n, "no such host (%s)", gai_strerror(g));
        return 3;
    }
    int result = 2;
    char addr[INET6_ADDRSTRLEN + 2] = "";
    long long took = 0;
    for (struct addrinfo *ai = res; ai && result != 0; ai = ai->ai_next) {
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0)
            continue;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        void *in = ai->ai_family == AF_INET6 ? (void *)&((struct sockaddr_in6 *)ai->ai_addr)->sin6_addr
                                             : (void *)&((struct sockaddr_in *)ai->ai_addr)->sin_addr;
        char here[INET6_ADDRSTRLEN] = "";
        inet_ntop(ai->ai_family, in, here, sizeof here);
        struct timespec t0;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        int r = connect(fd, ai->ai_addr, ai->ai_addrlen), e = r == 0 ? 0 : errno;
        if (r != 0 && e == EINPROGRESS) {
            struct pollfd pf = { fd, POLLOUT, 0 };
            int left = timeout_ms;
            for (;;) {
                int k = poll(&pf, 1, left);
                if (k < 0 && errno == EINTR) {
                    left = timeout_ms - (int)ms_since(&t0);
                    if (left > 0)
                        continue;
                }
                if (k <= 0) {
                    e = ETIMEDOUT;
                } else {
                    socklen_t sl = sizeof e;
                    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &sl) != 0)
                        e = errno;
                }
                break;
            }
        }
        took = ms_since(&t0);
        close(fd);
        int this = e == 0 ? 0 : e == ECONNREFUSED ? 1 : 2;
        if (this < result || !addr[0]) {
            result = this < result ? this : result;
            snprintf(addr, sizeof addr, "%s", here);
        }
    }
    freeaddrinfo(res);
    if (result == 0)
        snprintf(said, n, "open, %lld ms (%s)", took, addr);
    else if (result == 1)
        snprintf(said, n, "refused (%s): the host is there, nothing listens on it", addr);
    else
        snprintf(said, n, "no answer in %d s (%s): filtered, or the host is down",
                 timeout_ms / 1000, addr);
    return result;
}

int capture_args(const char *iface, const char *filter, int count, StrVec *out,
                 char *err, size_t en)
{
    if (!iface || !*iface)
        iface = "any";
    if (*iface == '-' || strlen(iface) > 64 ||
        strspn(iface, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._:@-")
            != strlen(iface)) {
        snprintf(err, en, "'%.64s' is not an interface name (eth0, ens18, wlan0, any)", iface);
        return -1;
    }
    if (filter && *filter) {
        if (*filter == '-' || strlen(filter) > 500) {
            snprintf(err, en, "the filter is tcpdump's, such as 'port 53' or 'host 10.0.0.5'");
            return -1;
        }
        for (const char *p = filter; *p; p++)
            if ((unsigned char)*p < ' ' || *p == 0x7f) {
                snprintf(err, en, "the filter is one line");
                return -1;
            }
    }
    sv_push(out, xstrdup("tcpdump"));
    sv_push(out, xstrdup("-i"));
    sv_push(out, xstrdup(iface));
    sv_push(out, xstrdup("-nn"));
    sv_push(out, xstrdup("-U"));            /* each packet as it comes: Ctrl-C loses none */
    sv_push(out, xstrdup("-w"));
    sv_push(out, xstrdup("-"));
    if (count > 0) {
        char c[16];
        snprintf(c, sizeof c, "%d", count);
        sv_push(out, xstrdup("-c"));
        sv_push(out, xstrdup(c));
    }
    if (filter && *filter)
        sv_push(out, xstrdup(filter));      /* (one word: tcpdump joins its words) */
    return 0;
}

/* ------------------------------------------------------------ the summary */

typedef struct {
    char key[300];
    long n;
} Tally;

typedef struct {
    Tally *t;
    size_t len, cap;
    long dropped;
} Tallies;

#define TALLY_MAX 4000                      /* (more are counted, not named) */

static void tally(Tallies *ts, const char *key)
{
    for (size_t i = 0; i < ts->len; i++)
        if (!strcmp(ts->t[i].key, key)) {
            ts->t[i].n++;
            return;
        }
    if (ts->len >= TALLY_MAX) {
        ts->dropped++;
        return;
    }
    if (ts->len == ts->cap) {
        ts->cap = ts->cap ? ts->cap * 2 : 32;
        ts->t = xrealloc(ts->t, ts->cap * sizeof *ts->t);
    }
    snprintf(ts->t[ts->len].key, sizeof ts->t[ts->len].key, "%s", key);
    ts->t[ts->len++].n = 1;
}

static int by_count(const void *x, const void *y)
{
    const Tally *a = x, *b = y;
    if (a->n != b->n)
        return a->n < b->n ? 1 : -1;
    return strcmp(a->key, b->key);
}

static const struct { int port; const char *name; } SERVICES[] = {
    { 20, "FTP" }, { 21, "FTP" }, { 22, "SSH" }, { 23, "Telnet" }, { 25, "SMTP" },
    { 53, "DNS" }, { 67, "DHCP" }, { 68, "DHCP" }, { 69, "TFTP" }, { 80, "HTTP" },
    { 88, "Kerberos" }, { 110, "POP3" }, { 123, "NTP" }, { 137, "NetBIOS" },
    { 138, "NetBIOS" }, { 139, "NetBIOS" }, { 143, "IMAP" }, { 161, "SNMP" },
    { 162, "SNMP" }, { 389, "LDAP" }, { 443, "HTTPS" }, { 445, "SMB" }, { 514, "Syslog" },
    { 546, "DHCPv6" }, { 547, "DHCPv6" }, { 636, "LDAPS" }, { 853, "DNS over TLS" },
    { 993, "IMAPS" }, { 1812, "RADIUS" }, { 1813, "RADIUS" }, { 1900, "SSDP" },
    { 3389, "RDP" }, { 5353, "mDNS" }, { 5900, "VNC" }, { 8080, "HTTP" }, { 8443, "HTTPS" },
};

static const char *service(int port)
{
    for (size_t i = 0; i < sizeof SERVICES / sizeof *SERVICES; i++)
        if (SERVICES[i].port == port)
            return SERVICES[i].name;
    return NULL;
}

/* "10.0.0.5.443" -> addr "10.0.0.5", port 443; "fe80::1.546" -> fe80::1, 546;
 * "10.0.0.5" -> port -1. A trailing ':' or ',' is dropped. */
static void endpoint(const char *w, size_t wl, int v6, char *addr, size_t an, int *port)
{
    while (wl && (w[wl - 1] == ':' || w[wl - 1] == ','))
        wl--;
    *port = -1;
    const char *dot = NULL;
    for (size_t i = wl; i > 0; i--)
        if (w[i - 1] == '.') {
            dot = w + i - 1;
            break;
        }
    int dots = 0;
    for (size_t i = 0; i < wl; i++)
        dots += w[i] == '.';
    if (dot && (size_t)(dot - w) + 1 < wl && (v6 ? dots >= 1 : dots == 4)) {
        size_t pl = wl - (size_t)(dot - w) - 1;
        int ok = pl <= 5;
        for (size_t i = 0; ok && i < pl; i++)
            ok = isdigit((unsigned char)dot[1 + i]);
        if (ok) {
            *port = atoi(dot + 1);
            wl = (size_t)(dot - w);
        }
    }
    snprintf(addr, an, "%.*s", (int)(wl < 100 ? wl : 100), w);
}

/* HH:MM:SS.ffffff at the line's start, in seconds; -1 if not. */
static double stamp(const char *s)
{
    if (!(isdigit((unsigned char)s[0]) && isdigit((unsigned char)s[1]) && s[2] == ':' &&
          isdigit((unsigned char)s[3]) && isdigit((unsigned char)s[4]) && s[5] == ':' &&
          isdigit((unsigned char)s[6]) && isdigit((unsigned char)s[7])))
        return -1;
    double sec = (s[0] - '0') * 36000 + (s[1] - '0') * 3600 + (s[3] - '0') * 600 +
                 (s[4] - '0') * 60 + (s[6] - '0') * 10 + (s[7] - '0');
    if (s[8] == '.')
        sec += strtod(s + 8, NULL);
    return sec;
}

/* One packet's line: its kind and, for IP, its conversation. */
static void one_packet(const char *line, size_t ll, Tallies *kinds, Tallies *talks)
{
    /* the words, up to the first ':' that ends the addresses */
    const char *w[24];
    size_t wl[24], nw = 0;
    for (size_t i = 0; i < ll && nw < 24; ) {
        while (i < ll && line[i] == ' ')
            i++;
        if (i >= ll)
            break;
        size_t j = i;
        while (j < ll && line[j] != ' ')
            j++;
        w[nw] = line + i;
        wl[nw++] = j - i;
        i = j;
    }
    size_t k = stamp(line) >= 0 ? 1 : 0;
    /* -i any: "eth0  In  IP ..." (an interface and a direction) */
    if (k + 2 < nw && (!strncmp(w[k + 1], "In", wl[k + 1]) || !strncmp(w[k + 1], "Out", wl[k + 1]) ||
                       !strncmp(w[k + 1], "B", wl[k + 1]) || !strncmp(w[k + 1], "M", wl[k + 1]) ||
                       !strncmp(w[k + 1], "P", wl[k + 1])) &&
        wl[k + 1] <= 3)
        k += 2;
    if (k >= nw) {
        tally(kinds, "other");
        return;
    }
    int v6 = wl[k] == 3 && !strncmp(w[k], "IP6", 3);
    int ip = v6 || (wl[k] == 2 && !strncmp(w[k], "IP", 2));
    if (!ip || k + 3 >= nw || wl[k + 2] != 1 || w[k + 2][0] != '>') {
        char name[16];                      /* ARP, STP, LLDP, CDPv2... */
        size_t n = wl[k];
        while (n && (w[k][n - 1] == ',' || w[k][n - 1] == ':'))
            n--;
        snprintf(name, sizeof name, "%.*s", (int)(n < 12 ? n : 12), w[k]);
        if (!strncmp(name, "CDP", 3))
            snprintf(name, sizeof name, "CDP");
        tally(kinds, name[0] ? name : "other");
        return;
    }
    char sa[110], da[110];
    int sp, dp;
    endpoint(w[k + 1], wl[k + 1], v6, sa, sizeof sa, &sp);
    endpoint(w[k + 3], wl[k + 3], v6, da, sizeof da, &dp);
    const char *rest = w[k + 3] + wl[k + 3];
    size_t rl = ll - (size_t)(rest - line);
    char kind[32];
    int tcp = 0;
    for (size_t i = 0; i + 7 <= rl; i++)
        if (!strncmp(rest + i, "Flags [", 7)) {
            tcp = 1;
            break;
        }
    const char *icmp = NULL;
    for (size_t i = 0; i + 4 <= rl && i < 4 && !icmp; i++)
        if (!strncmp(rest + i, "ICMP", 4))
            icmp = rest + i;
    int port = -1;
    const char *svc = NULL;
    if (icmp) {
        snprintf(kind, sizeof kind, "%s", !strncmp(icmp, "ICMP6", 5) ? "ICMPv6" : "ICMP");
    } else if (sp >= 0 && dp >= 0) {
        const char *s1 = service(sp), *s2 = service(dp);
        if (s1 && s2 && !strcmp(s1, s2)) {  /* DHCP's 68 -> 67: the server is asked */
            svc = s2;
            port = dp;
        } else if (s1 && (!s2 || sp <= dp)) {
            svc = s1;
            port = sp;
        } else if (s2) {
            svc = s2;
            port = dp;
        } else {
            port = sp < dp ? sp : dp;
        }
        snprintf(kind, sizeof kind, "%s", svc ? svc : tcp ? "TCP" : "UDP");
    } else {
        const char *f = rest;               /* "OSPFv2, Hello", "VRRPv2, ..." */
        while (f < line + ll && *f == ' ')
            f++;
        size_t n = 0;
        while (f + n < line + ll && f[n] != ',' && f[n] != ' ' && n < 12)
            n++;
        snprintf(kind, sizeof kind, "%.*s", (int)n, n ? f : "IP");
    }
    tally(kinds, kind);
    /* the conversation: the client, then the server and its port */
    const char *ca = sa, *srv = da;
    int srvport = dp;
    if (port >= 0 && port == sp && port != dp) {
        ca = da;
        srv = sa;
        srvport = sp;
    } else if (port < 0) {
        srvport = -1;
    }
    if (strcmp(ca, srv) > 0 && srvport < 0) {   /* (no ports: one order for both ways) */
        const char *t = ca;
        ca = srv;
        srv = t;
    }
    char key[300];
    if (srvport >= 0)
        snprintf(key, sizeof key, v6 ? "%s ↔ [%s]:%d (%s)" : "%s ↔ %s:%d (%s)", ca, srv,
                 srvport, kind);
    else
        snprintf(key, sizeof key, "%s ↔ %s (%s)", ca, srv, kind);
    tally(talks, key);
}

void capture_summary(const char *lines, size_t first, Buf *out, Buf *head, long *packets)
{
    Tallies kinds = {0}, talks = {0};
    long n = 0;
    double t0 = -1, t1 = -1, prev = -1, wrap = 0;
    char from[16] = "", to[16] = "";
    for (const char *p = lines ? lines : ""; *p; ) {
        const char *e = strchr(p, '\n');
        size_t ll = e ? (size_t)(e - p) : strlen(p);
        double st = stamp(p);
        if (st >= 0 && ll > 9) {            /* (a packet's line; decoded detail is not) */
            n++;
            if (prev >= 0 && st + wrap < prev - 43200)
                wrap += 86400;              /* past midnight */
            prev = st + wrap;
            if (t0 < 0) {
                t0 = prev;
                snprintf(from, sizeof from, "%.8s", p);
            }
            t1 = prev;
            snprintf(to, sizeof to, "%.8s", p);
            one_packet(p, ll, &kinds, &talks);
            if ((size_t)n <= first) {
                buf_add(head, p, ll);
                buf_adds(head, "\n");
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
    *packets = n;
    char line[600];
    if (!n) {
        buf_adds(out, "- no packets\n");
        free(kinds.t);
        free(talks.t);
        return;
    }
    double secs = t1 - t0;
    snprintf(line, sizeof line, "- %ld packet%s over %.0f s (%s to %s)\n", n, n == 1 ? "" : "s",
             secs < 0 ? 0 : secs, from, to);
    buf_adds(out, line);
    qsort(kinds.t, kinds.len, sizeof *kinds.t, by_count);
    buf_adds(out, "- Kinds:");
    for (size_t i = 0; i < kinds.len && i < 8; i++) {
        snprintf(line, sizeof line, "%s %s %ld", i ? " ·" : "", kinds.t[i].key, kinds.t[i].n);
        buf_adds(out, line);
    }
    if (kinds.len > 8)
        buf_adds(out, " · others");
    buf_adds(out, "\n");
    if (talks.len) {
        qsort(talks.t, talks.len, sizeof *talks.t, by_count);
        buf_adds(out, "- Most packets:\n");
        for (size_t i = 0; i < talks.len && i < 5; i++) {
            snprintf(line, sizeof line, "  - %s: %ld\n", talks.t[i].key, talks.t[i].n);
            buf_adds(out, line);
        }
    }
    free(kinds.t);
    free(talks.t);
}

void capture_name(long long now, const char *host, char *out, size_t n)
{
    time_t t = (time_t)now;
    struct tm tmv;
    localtime_r(&t, &tmv);
    char when[32];
    strftime(when, sizeof when, "%Y%m%d-%H%M%S", &tmv);
    char h[80] = "";
    size_t k = 0;
    for (const char *p = host ? host : ""; *p && k + 1 < sizeof h; p++)
        h[k++] = isalnum((unsigned char)*p) || strchr("._-", *p) ? *p : '-';
    h[k] = '\0';
    snprintf(out, n, h[0] ? "Capture %s %s.pcap" : "Capture %s.pcap", when, h);
}

int capture_is_file(const char *name)
{
    const char *dot = name ? strrchr(name, '.') : NULL;
    if (!dot)
        return 0;
    return !strcasecmp(dot, ".pcap") || !strcasecmp(dot, ".pcapng") || !strcasecmp(dot, ".cap");
}

/*
 * cnotes nmap [PROFILE] [TARGET...] [--sudo] [--bg] [--folder F] [--label L]
 *             [--dry-run] [-- NMAP ARGUMENTS...]
 * cnotes nmap --resume FILE.gnmap      cnotes nmap profiles
 * cnotes import nmap FILE.xml...       cnotes jobs [log|stop|clear ID]
 *
 * nmap, run as you would run it, with its whole output kept: cnotes adds
 * -oA into the evidence folder (evidence/nmap/LABEL-YYYYMMDD-HHMMSS.xml,
 * .nmap, .gnmap) and nothing else you did not ask for. A TARGET is an
 * address, a range or a name as nmap takes it, or a host's note, a folder
 * of them, a #tag or "all", which become their addresses. Everything after
 * -- goes to nmap as it is.
 *
 * Then every host that answered gets its note, found by address (the note
 * whose host: it is, else one named after it, made if there is none):
 * its addresses, names, MAC, OS guess and open ports as properties, and,
 * between cnotes's markers, the services table, each port's script output,
 * the host's details and the list of scans. That part is worked out again
 * from every scan the note lists, oldest first, each port as the latest
 * scan that looked at it saw it, so a quick -p 80 scan never hides what a
 * full scan found; and each scan's line says what it changed. A port newly
 * open adds a task to review it. What you write in the note yourself is
 * never touched.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "clip.h"
#include "hosts.h"
#include "inventory.h"
#include "nmapxml.h"
#include "ops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/xattr.h>
#endif

#define BLOCK_BEGIN "<!-- cnotes:nmap: made from the scans listed below; cnotes replaces this part -->"
#define BLOCK_END "<!-- /cnotes:nmap -->"
#define REVIEW_HEADING "## To review"

/* --- profiles ----------------------------------------------------------- */

static const char *const PROFILES[] = {
    "find: -sn -PE -PP -PS21,22,23,25,80,113,443,445,3389 -PA80,443",
    "top: -sS --top-ports 1000",
    "full: -sS -p-",
    "udp: -sU --top-ports 100",
    "svc: -sV -sC",
    "vuln: -sV --script vuln",
    "os: -O --osscan-guess",
    NULL
};

static const char *const PROFILE_NOTES[] = {
    "who is up (ICMP and TCP pings; ARP on the local network)",
    "the 1000 most common TCP ports (SYN scan)",
    "every TCP port, 1-65535 (SYN scan)",
    "the 100 most common UDP ports",
    "versions and default scripts, on the ports a scan found open",
    "the vuln scripts, on the ports a scan found open",
    "an OS guess",
};

/* The arguments of profile `name`: nmap_profile settings first, then the
 * built-in ones. NULL if there is none. */
static const char *profile_args(const Settings *s, const char *name, Buf *scratch)
{
    size_t nl = strlen(name);
    for (int pass = 0; pass < 2; pass++) {
        const char *lines = pass == 0 ? s->nmap_profiles : NULL;
        for (size_t i = 0; pass == 1 ? PROFILES[i] != NULL : (lines && *lines); i++) {
            const char *line;
            size_t len;
            if (pass == 1) {
                line = PROFILES[i];
                len = strlen(line);
            } else {
                line = lines;
                const char *e = strchr(lines, '\n');
                len = e ? (size_t)(e - lines) : strlen(lines);
                lines += len + (e != NULL);
            }
            while (len && (*line == ' ' || *line == '\t'))
                line++, len--;
            if (len > nl && !strncmp(line, name, nl) && (line[nl] == ':' || line[nl] == ' ')) {
                const char *c = memchr(line, ':', len);
                if (!c)
                    continue;
                c++;
                while (*c == ' ' || *c == '\t')
                    c++;
                scratch->len = 0;
                buf_add(scratch, c, len - (size_t)(c - line));
                return scratch->s;
            }
            if (pass == 0 && !*lines)
                break;
        }
    }
    return NULL;
}

int nmap_is_profile(const Settings *s, const char *name)
{
    Buf scratch = {0};
    int is = profile_args(s, name, &scratch) != NULL;
    buf_free(&scratch);
    return is;
}

/* Words, as a shell would split them (quotes group; no expansion). */
static void split_words(const char *s, StrVec *out)
{
    Buf w = {0};
    int in = 0;
    char q = 0;
    for (;; s++) {
        char c = *s;
        if (!c || (!q && (c == ' ' || c == '\t'))) {
            if (in) {
                sv_push(out, xstrdup(w.s ? w.s : ""));
                w.len = 0;
                if (w.s)
                    w.s[0] = '\0';
            }
            in = 0;
            if (!c)
                break;
            continue;
        }
        in = 1;
        if (q && c == q) {
            q = 0;
            continue;
        }
        if (!q && (c == '"' || c == '\'')) {
            q = c;
            continue;
        }
        buf_add(&w, &c, 1);
    }
    buf_free(&w);
}

/* --- privileges -------------------------------------------------------- */

static char *find_in_path(const char *prog)
{
    if (strchr(prog, '/'))
        return access(prog, X_OK) == 0 ? xstrdup(prog) : NULL;
    const char *path = getenv("PATH");
    if (!path)
        path = "/usr/bin:/bin";
    while (*path) {
        const char *e = strchr(path, ':');
        size_t len = e ? (size_t)(e - path) : strlen(path);
        Buf b = {0};
        buf_add(&b, len ? path : ".", len ? len : 1);
        buf_adds(&b, "/");
        buf_adds(&b, prog);
        if (access(b.s, X_OK) == 0)
            return buf_take(&b);
        buf_free(&b);
        path += len + (e != NULL);
    }
    return NULL;
}

/* Does nmap have file capabilities (setcap): can it open raw sockets? */
static int nmap_has_caps(const char *nmap)
{
#ifdef __linux__
    char *real = realpath(nmap, NULL);
    ssize_t n = getxattr(real ? real : nmap, "security.capability", NULL, 0);
    free(real);
    return n > 0;
#else
    (void)nmap;
    return 0;
#endif
}

/* Arguments that need raw sockets (root, or capabilities). */
static int needs_raw(const StrVec *args)
{
    static const char *const RAW[] = { "-sS", "-sU", "-sA", "-sW", "-sM", "-sN", "-sF", "-sX",
                                       "-sY", "-sZ", "-sO", "-O", "-A", "--traceroute", NULL };
    for (size_t i = 0; i < args->len; i++)
        for (size_t k = 0; RAW[k]; k++)
            if (!strcmp(args->items[i], RAW[k]))
                return 1;
    return 0;
}

static void setcap_advice(void)
{
    fprintf(stderr,
            "cnotes: nmap needs raw sockets for SYN, UDP and other raw scans, OS detection and\n"
            "        traceroute. Run with --sudo, or give nmap the capabilities once:\n"
            "          sudo setcap cap_net_raw,cap_net_admin,cap_net_bind_service+eip "
            "$(command -v nmap)\n"
            "        cnotes then adds --privileged itself. (On a shared machine, also\n"
            "        chgrp a group of testers and chmod 750 the binary: anyone who can run it\n"
            "        gets raw sockets.)\n");
}

/* --- small helpers ------------------------------------------------------ */

static int in_wsl(void)
{
    char *v = read_file("/proc/version");
    int w = v && (strstr(v, "microsoft") || strstr(v, "Microsoft"));
    free(v);
    return w;
}

static void stamp_now(char *out, size_t n)
{
    time_t now = cn_now();
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(out, n, "%Y%m%d-%H%M%S", &tmv);
}

/* The evidence folder for a tool, vault-relative: "evidence/nmap". */
static void evidence_dir(const Settings *s, const char *tool, char *out, size_t n)
{
    const char *ev = s->evidence_folder[0] ? s->evidence_folder : "evidence";
    snprintf(out, n, "%s/%s", ev, tool);
}

static char *abs_path(const char *root, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

static int label_ok(const char *s)
{
    if (!*s || strlen(s) > 60 || *s == '.' || *s == '-')
        return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ||
              *s == '-' || *s == '_' || *s == '.'))
            return 0;
    return 1;
}

/* --- the host note's part ------------------------------------------------ */

/* A table cell: | escaped, newlines as spaces. */
static void cell(Buf *b, const char *s)
{
    for (; s && *s; s++) {
        if (*s == '|')
            buf_adds(b, "\\|");
        else if (*s == '\n' || *s == '\r' || *s == '\t')
            buf_adds(b, " ");
        else
            buf_add(b, s, 1);
    }
}

/* A fenced block, its fence longer than any run of backticks in it. */
static void fenced(Buf *b, const char *text)
{
    size_t longest = 0, run = 0, n = strlen(text);
    for (size_t i = 0; i < n; i++) {
        run = text[i] == '`' ? run + 1 : 0;
        if (run > longest)
            longest = run;
    }
    size_t fl = longest >= 3 ? longest + 1 : 3;
    while (n && (text[n - 1] == '\n' || text[n - 1] == ' '))
        n--;
    const char *t = text;
    while (*t == '\n')
        t++, n--;
    for (size_t i = 0; i < fl; i++)
        buf_adds(b, "`");
    buf_adds(b, "\n");
    buf_add(b, t, n);
    buf_adds(b, "\n");
    for (size_t i = 0; i < fl; i++)
        buf_adds(b, "`");
    buf_adds(b, "\n");
}

static void scripts_out(Buf *b, const NmScripts *s)
{
    for (size_t i = 0; i < s->len; i++) {
        buf_adds(b, "\n**");
        cell(b, s->items[i].id);
        buf_adds(b, "**\n");
        fenced(b, s->items[i].output[0] ? s->items[i].output : "(no output)");
    }
}

typedef struct {
    char rel[1024];         /* the XML, vault-relative */
    NmRun run;
    int ok;
} Scan;

typedef struct {
    Scan **items;           /* each its own allocation: pointers to one stay good */
    size_t len, cap;
} Scans;

/* One file's scan, read once per command (a big XML is read once, not
 * once per host). NULL if it cannot be read or is not nmap's. */
static Scan *scan_get(Scans *cache, const char *root, const char *rel, int quiet)
{
    for (size_t i = 0; i < cache->len; i++)
        if (!strcmp(cache->items[i]->rel, rel))
            return cache->items[i]->ok ? cache->items[i] : NULL;
    if (cache->len == cache->cap) {
        cache->cap = cache->cap ? cache->cap * 2 : 8;
        cache->items = xrealloc(cache->items, cache->cap * sizeof *cache->items);
    }
    Scan *s = xmalloc(sizeof *s);
    cache->items[cache->len++] = s;
    memset(s, 0, sizeof *s);
    snprintf(s->rel, sizeof s->rel, "%s", rel);
    char *path = abs_path(root, rel);
    size_t len = 0;
    char *text = read_file_len(path, &len);
    if (!text) {
        if (!quiet)
            fprintf(stderr, "cnotes: cannot read %s: %s\n", path, strerror(errno));
        free(path);
        return NULL;
    }
    char err[200];
    if (nm_parse(text, len, &s->run, err, sizeof err) != 0) {
        if (!quiet)
            fprintf(stderr, "cnotes: %s: %s\n", path, err);
    } else {
        s->ok = 1;
    }
    free(text);
    free(path);
    return s->ok ? s : NULL;
}

static void scans_free(Scans *c)
{
    for (size_t i = 0; i < c->len; i++) {
        if (c->items[i]->ok)
            nm_free(&c->items[i]->run);
        free(c->items[i]);
    }
    free(c->items);
    memset(c, 0, sizeof *c);
}

/* The host in a run with this address, or NULL. */
static const NmHost *run_host(const NmRun *r, const char *addr)
{
    for (size_t i = 0; i < r->nhosts; i++) {
        const NmHost *h = &r->hosts[i];
        if ((h->ipv4[0] && !strcmp(h->ipv4, addr)) || (h->ipv6[0] && !strcmp(h->ipv6, addr)))
            return h;
    }
    return NULL;
}

/* The XML files a note's part lists, in the order listed: each scan's line
 * has the file as `path.xml` (a code span with no space). */
static void listed_scans(const char *text, StrVec *out)
{
    const char *b = strstr(text, BLOCK_BEGIN);
    const char *e = b ? strstr(b, BLOCK_END) : NULL;
    if (!b || !e)
        return;
    for (const char *p = b; p < e;) {
        const char *bt = memchr(p, '`', (size_t)(e - p));
        if (!bt)
            break;
        const char *bt2 = memchr(bt + 1, '`', (size_t)(e - bt - 1));
        if (!bt2)
            break;
        size_t len = (size_t)(bt2 - bt - 1);
        if (len > 4 && len < 1000 && !memcmp(bt2 - 4, ".xml", 4) && !memchr(bt + 1, ' ', len) &&
            !memchr(bt + 1, '\n', len)) {
            char *rel = xstrndup(bt + 1, len);
            if (!sv_has_i(out, rel))
                sv_push(out, rel);
            else
                free(rel);
        }
        p = bt2 + 1;
    }
}

static int by_start(const void *x, const void *y)
{
    const Scan *a = *(const Scan *const *)x, *b = *(const Scan *const *)y;
    return a->run.start < b->run.start ? -1 : a->run.start > b->run.start;
}

/* The command as nmap was asked, with -oA/-oX/-oN/-oG's file left out. */
static void command_of(const NmRun *r, Buf *out)
{
    StrVec w = {0};
    split_words(r->args, &w);
    for (size_t i = 0; i < w.len; i++) {
        const char *a = w.items[i];
        if ((!strcmp(a, "-oA") || !strcmp(a, "-oX") || !strcmp(a, "-oN") || !strcmp(a, "-oG") ||
             !strcmp(a, "--stats-every")) && i + 1 < w.len) {
            i++;
            continue;
        }
        if (out->len)
            buf_adds(out, " ");
        buf_adds(out, a);
    }
    sv_free(&w);
}

typedef struct {
    NmView view;
    const NmHost *last;     /* the newest scan's view of the host */
    const NmRun *last_run;
    StrVec lines;           /* "- 2026-12-20 15:02 `nmap ...` `file.xml`: new 22/tcp ssh" */
    StrVec new_open;        /* the newest scan's newly open ports */
    StrVec new_changes;     /* the newest scan's changes */
} HostState;

static void state_free(HostState *st)
{
    nm_view_free(&st->view);
    sv_free(&st->lines);
    sv_free(&st->new_open);
    sv_free(&st->new_changes);
}

/* The host's view across `scans` (oldest first): each scan applied in
 * turn, its line with what it changed. */
static void work_out(HostState *st, Scan **scans, size_t n, const char *addr)
{
    memset(st, 0, sizeof *st);
    for (size_t i = 0; i < n; i++) {
        const NmHost *h = run_host(&scans[i]->run, addr);
        if (!h)
            continue;
        StrVec changes = {0}, opened = {0};
        NmView snap = {0};
        {                                   /* the view before, deep-copied, to compare */
            NmRun fake = {0};
            NmHost fh = {0};
            fh.nports = st->view.len;
            fh.ports = xmalloc((st->view.len ? st->view.len : 1) * sizeof *fh.ports);
            for (size_t k = 0; k < st->view.len; k++)
                fh.ports[k] = st->view.items[k].port;     /* shallow; port_copy inside apply */
            fh.start = 1;
            nm_view_apply(&snap, &fake, &fh);
            for (size_t k = 0; k < snap.len && k < st->view.len; k++) {
                snap.items[k].seen = st->view.items[k].seen;
                snap.items[k].first_open = st->view.items[k].first_open;
            }
            free(fh.ports);
        }
        nm_view_apply(&st->view, &scans[i]->run, h);
        nm_view_diff(&snap, &st->view, &changes, &opened);
        nm_view_free(&snap);
        char when[40];
        nm_when(h->start ? h->start : scans[i]->run.start, when, sizeof when);
        Buf line = {0}, cmd = {0};
        command_of(&scans[i]->run, &cmd);
        buf_adds(&line, "- ");
        buf_adds(&line, when[0] ? when : "(no time)");
        buf_adds(&line, " `");
        for (const char *c = cmd.s ? cmd.s : "nmap"; *c; c++)     /* (no backtick inside) */
            buf_add(&line, *c == '`' ? "'" : c, 1);
        buf_adds(&line, "` `");
        buf_adds(&line, scans[i]->rel);
        buf_adds(&line, "`");
        if (!scans[i]->run.complete)
            buf_adds(&line, " (cut short)");
        if (i == 0 || !st->lines.len)
            buf_adds(&line, changes.len ? ": first seen; " : ": first seen");
        else if (!changes.len)
            buf_adds(&line, ": no change");
        else
            buf_adds(&line, ": ");
        for (size_t k = 0; k < changes.len; k++) {
            buf_adds(&line, k ? "; " : "");
            buf_adds(&line, changes.items[k]);
        }
        sv_push(&st->lines, buf_take(&line));
        buf_free(&cmd);
        sv_free(&st->new_open);
        sv_free(&st->new_changes);
        st->new_open = opened;
        st->new_changes = changes;
        st->last = h;
        st->last_run = &scans[i]->run;
    }
    nm_view_sort(&st->view);
}

static void render_part(Buf *b, const HostState *st)
{
    const NmHost *h = st->last;
    buf_adds(b, BLOCK_BEGIN "\n## Services\n\n");
    int any = 0;
    for (size_t i = 0; i < st->view.len; i++)
        any |= strcmp(st->view.items[i].port.state, "closed") != 0 ||
               strcmp(st->view.items[i].port.reason, "not listed") != 0;
    if (!st->view.len || !any) {
        buf_adds(b, "No port seen yet (a ping scan, or every port closed).\n");
    } else {
        buf_adds(b, "| Port | State | Service | Version | Reason | Seen |\n"
                    "|---|---|---|---|---|---|\n");
        for (size_t i = 0; i < st->view.len; i++) {
            const NmSeen *s = &st->view.items[i];
            const NmPort *p = &s->port;
            if (!strcmp(p->state, "closed") && !strcmp(p->reason, "not listed"))
                continue;               /* (gone: its scan's line says so) */
            char port[32], ver[400], reason[120], when[40];
            snprintf(port, sizeof port, "%d/%s", p->portid, p->proto);
            nm_version(p, ver, sizeof ver);
            snprintf(reason, sizeof reason, "%s%s", p->reason, "");
            if (p->ttl >= 0) {
                size_t l = strlen(reason);
                snprintf(reason + l, sizeof reason - l, " ttl %d", p->ttl);
            }
            nm_when(s->seen, when, sizeof when);
            buf_adds(b, "| ");
            cell(b, port);
            buf_adds(b, " | ");
            cell(b, p->state);
            buf_adds(b, " | ");
            cell(b, p->name);
            if (p->tunnel[0]) {
                buf_adds(b, " (");
                cell(b, p->tunnel);
                buf_adds(b, ")");
            }
            buf_adds(b, " | ");
            cell(b, ver);
            buf_adds(b, " | ");
            cell(b, reason);
            buf_adds(b, " | ");
            cell(b, when);
            buf_adds(b, " |\n");
        }
    }
    if (h && h->extraports.len) {
        buf_adds(b, "\nNot shown (newest scan): ");
        for (size_t i = 0; i < h->extraports.len; i++) {
            buf_adds(b, i ? "; " : "");
            buf_adds(b, h->extraports.items[i]);
        }
        buf_adds(b, ".\n");
    }
    for (size_t i = 0; i < st->view.len; i++) {
        const NmPort *p = &st->view.items[i].port;
        if (strcmp(p->state, "open") != 0 || (!p->scripts.len && !p->cpes.len))
            continue;
        char head[200];
        snprintf(head, sizeof head, "\n### %d/%s %s\n", p->portid, p->proto, p->name);
        buf_adds(b, head);
        if (p->cpes.len) {
            buf_adds(b, "\nCPE: ");
            for (size_t k = 0; k < p->cpes.len; k++) {
                buf_adds(b, k ? ", `" : "`");
                buf_adds(b, p->cpes.items[k]);
                buf_adds(b, "`");
            }
            buf_adds(b, "\n");
        }
        scripts_out(b, &p->scripts);
    }
    if (h) {
        buf_adds(b, "\n## Host\n\n");
        Buf addrs = {0};
        if (h->ipv4[0])
            buf_adds(&addrs, h->ipv4);
        if (h->ipv6[0]) {
            buf_adds(&addrs, addrs.len ? ", " : "");
            buf_adds(&addrs, h->ipv6);
        }
        if (h->mac[0]) {
            buf_adds(&addrs, addrs.len ? ", MAC " : "MAC ");
            buf_adds(&addrs, h->mac);
            if (h->vendor[0]) {
                buf_adds(&addrs, " (");
                buf_adds(&addrs, h->vendor);
                buf_adds(&addrs, ")");
            }
        }
        buf_adds(b, "- Addresses: ");
        buf_adds(b, addrs.s ? addrs.s : "");
        buf_adds(b, "\n");
        buf_free(&addrs);
        if (h->names.len) {
            buf_adds(b, "- Names: ");
            for (size_t i = 0; i < h->names.len; i++) {
                buf_adds(b, i ? ", " : "");
                buf_adds(b, h->names.items[i]);
                if (h->name_types.items[i][0]) {
                    buf_adds(b, " (");
                    buf_adds(b, h->name_types.items[i]);
                    buf_adds(b, ")");
                }
            }
            buf_adds(b, "\n");
        }
        char line[400];
        snprintf(line, sizeof line, "- State: %s%s%s%s\n", h->state, h->reason[0] ? " (" : "",
                 h->reason, h->reason[0] ? ")" : "");
        buf_adds(b, line);
        if (h->os.len) {
            buf_adds(b, "- OS guesses: ");
            for (size_t i = 0; i < h->os.len; i++) {
                buf_adds(b, i ? "; " : "");
                buf_adds(b, h->os.items[i]);
            }
            buf_adds(b, "\n");
        }
        if (h->uptime >= 0) {
            snprintf(line, sizeof line, "- Uptime: %.1f days%s%s%s\n", (double)h->uptime / 86400.0,
                     h->lastboot[0] ? " (since " : "", h->lastboot, h->lastboot[0] ? ")" : "");
            buf_adds(b, line);
        }
        if (h->distance >= 0) {
            snprintf(line, sizeof line, "- Distance: %d hop%s\n", h->distance,
                     h->distance == 1 ? "" : "s");
            buf_adds(b, line);
        }
        if (h->hops.len) {
            buf_adds(b, "- Traceroute: ");
            for (size_t i = 0; i < h->hops.len; i++) {
                buf_adds(b, i ? "; " : "");
                buf_adds(b, h->hops.items[i]);
            }
            buf_adds(b, "\n");
        }
        if (h->scripts.len) {
            buf_adds(b, "\n### Host scripts\n");
            scripts_out(b, &h->scripts);
        }
    }
    buf_adds(b, "\n## Scans\n\n");
    for (size_t i = 0; i < st->lines.len; i++) {
        buf_adds(b, st->lines.items[i]);
        buf_adds(b, "\n");
    }
    buf_adds(b, BLOCK_END "\n");
}

/* `text` with its part replaced by `part` (or `part` added at the end), and
 * review tasks for `opened` added just before it, under REVIEW_HEADING. */
static char *put_part(const char *text, const char *part, const StrVec *opened, const char *when,
                      const char *addr)
{
    const char *b = strstr(text, BLOCK_BEGIN);
    const char *e = b ? strstr(b, BLOCK_END) : NULL;
    Buf out = {0};
    size_t head_len = b && e ? (size_t)(b - text) : strlen(text);
    Buf head = {0};
    buf_add(&head, text, head_len);
    while (head.len && (head.s[head.len - 1] == '\n' || head.s[head.len - 1] == ' '))
        head.s[--head.len] = '\0';
    buf_adds(&out, head.s ? head.s : "");
    if (opened && opened->len) {
        if (!strstr(head.s ? head.s : "", REVIEW_HEADING "\n"))
            buf_adds(&out, "\n\n" REVIEW_HEADING "\n");
        else
            buf_adds(&out, "\n");
        for (size_t i = 0; i < opened->len; i++) {
            Buf t = {0};
            buf_adds(&t, "- [ ] ");
            buf_adds(&t, opened->items[i]);
            buf_adds(&t, " on ");
            buf_adds(&t, addr);
            if (strstr(out.s, t.s)) {       /* asked already */
                buf_free(&t);
                continue;
            }
            buf_adds(&t, " (opened, nmap ");
            buf_adds(&t, when);
            buf_adds(&t, ")\n");
            buf_adds(&out, t.s);
            buf_free(&t);
        }
        while (out.len && out.s[out.len - 1] == '\n')
            out.s[--out.len] = '\0';
    }
    buf_free(&head);
    buf_adds(&out, "\n\n");
    buf_adds(&out, part);
    if (b && e) {
        const char *rest = e + strlen(BLOCK_END);
        while (*rest == '\n')
            rest++;
        if (*rest) {
            buf_adds(&out, "\n");
            buf_adds(&out, rest);
        }
    }
    return buf_take(&out);
}

/* --- notes by address ------------------------------------------------- */

static const char *prop1(const Note *n, const char *name)
{
    const Property *p = props_get(&n->props, name);
    return p && p->values.len ? p->values.items[0] : NULL;
}

/* The host note for `addr`: whose host: it is (or its MAC), else one
 * named after it. -1 if there is none. */
static long note_for(const Vault *v, const char *folder, const char *addr, const char *mac)
{
    long by_name = -1;
    char name[256];
    inv_name_of(addr, name, sizeof name);
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!hosts_is_session(n, folder))
            continue;
        const char *h = prop1(n, "host");
        if (h) {
            const char *at = strrchr(h, '@');       /* user@host */
            if (!strcmp(at ? at + 1 : h, addr))
                return (long)i;
        }
        if (by_name < 0 && !strcmp(n->title, name))
            by_name = (long)i;
    }
    (void)mac;
    return by_name;
}

typedef struct {
    char addr[64];
    char rel[1024];         /* the note, vault-relative, no .md */
    int made;               /* made by this command */
} Done;

/* --- importing scans ------------------------------------------------------ */

/* Every host up in the new scans `rels` (vault-relative XML) into its note.
 * Prints a line per host; 0, or 1 if anything failed. */
static int import_scans(const Ctx *c, const Vault *v, const StrVec *rels, const char *folder)
{
    const Settings *s = c->set;
    Scans cache = {0};
    int failed = 0, made = 0, changed = 0, same = 0;
    Done *done = NULL;
    size_t ndone = 0, capdone = 0;
    for (size_t r = 0; r < rels->len; r++) {
        Scan *sc = scan_get(&cache, c->root, rels->items[r], 0);
        if (!sc) {
            failed = 1;
            continue;
        }
        const NmRun *run = &sc->run;
        int up = 0;
        for (size_t i = 0; i < run->nhosts; i++)
            up += !strcmp(run->hosts[i].state, "up");
        printf("%s: %d host%s up%s%s%s\n", rels->items[r], up, up == 1 ? "" : "s",
               run->summary[0] ? " (" : "", run->summary, run->summary[0] ? ")" : "");
        if (!run->complete)
            printf("  (the scan was cut short: what it found so far is kept; cnotes nmap --resume "
                   "%.*s.gnmap continues it)\n",
                   (int)(strlen(rels->items[r]) - 4), rels->items[r]);
        for (size_t i = 0; i < run->nhosts; i++) {
            const NmHost *h = &run->hosts[i];
            const char *addr = nm_addr(h);
            if (strcmp(h->state, "up") != 0 || !addr[0] || (!h->ipv4[0] && !h->ipv6[0]))
                continue;
            /* the note: one this command made, else found, else made now */
            char rel[1024] = "";
            int is_new = 0;
            for (size_t k = 0; k < ndone; k++)
                if (!strcmp(done[k].addr, addr)) {
                    snprintf(rel, sizeof rel, "%s", done[k].rel);
                    is_new = done[k].made;
                }
            char *text = NULL;
            if (!rel[0]) {
                long idx = note_for(v, s->ssh_folder, addr, h->mac);
                if (idx >= 0) {
                    snprintf(rel, sizeof rel, "%s", v->notes[idx].rel);
                } else {
                    char name[256];
                    inv_name_of(addr, name, sizeof name);
                    snprintf(rel, sizeof rel, "%s%s%s%s%s", s->ssh_folder,
                             s->ssh_folder[0] ? "/" : "", folder ? folder : "",
                             folder && folder[0] ? "/" : "", name);
                    is_new = 1;
                }
                if (ndone == capdone) {
                    capdone = capdone ? capdone * 2 : 32;
                    done = xrealloc(done, capdone * sizeof *done);
                }
                snprintf(done[ndone].addr, sizeof done[ndone].addr, "%s", addr);
                snprintf(done[ndone].rel, sizeof done[ndone].rel, "%s", rel);
                done[ndone].made = is_new;
                ndone++;
            }
            char *path = ops_note_path(c->root, rel);
            text = read_file(path);
            /* the scans it lists, and this one, oldest first */
            StrVec files = {0};
            if (text)
                listed_scans(text, &files);
            if (!sv_has_i(&files, rels->items[r]))
                sv_push(&files, xstrdup(rels->items[r]));
            Scan **list = xmalloc((files.len ? files.len : 1) * sizeof *list);
            size_t nl = 0;
            for (size_t k = 0; k < files.len; k++) {
                Scan *one = scan_get(&cache, c->root, files.items[k], 1);
                if (one)
                    list[nl++] = one;
                else
                    fprintf(stderr, "cnotes: %s lists %s, which cannot be read: left out\n", rel,
                            files.items[k]);
            }
            qsort(list, nl, sizeof *list, by_start);
            HostState st;
            work_out(&st, list, nl, addr);
            /* properties */
            ImportSet one = {0};
            ImportHost *ih = inv_add_host(&one, addr);
            inv_set(ih, "host", addr);
            if (h->names.len)
                inv_set(ih, "dns_name", h->names.items[0]);
            inv_set(ih, "mac", h->mac);
            inv_set(ih, "vendor", h->vendor);
            if (h->os.len) {
                char os[300];
                snprintf(os, sizeof os, "%s", h->os.items[0]);
                char *pct = strstr(os, " (");
                if (pct && strchr(pct, '%'))
                    *pct = '\0';
                inv_set(ih, "os", os);
            }
            Buf open = {0};
            nm_view_open(&st.view, &open);
            if (open.len)
                inv_set(ih, "open_ports", open.s);
            buf_free(&open);
            sv_push(&ih->tags, xstrdup("scanned"));
            for (size_t k = 0; k < h->names.len; k++)
                if (strcmp(h->names.items[k], addr) != 0)
                    sv_push(&ih->aliases, xstrdup(h->names.items[k]));
            if (!text) {                    /* a new note: a session from its open ports */
                static const struct { int port; const char *proto; } SESS[] = {
                    { 22, "ssh" }, { 3389, "rdp" }, { 5900, "vnc" }, { 23, "telnet" } };
                for (size_t k = 0; k < sizeof SESS / sizeof SESS[0]; k++) {
                    const NmSeen *sn = nm_view_get(&st.view, "tcp", SESS[k].port);
                    if (sn && !strcmp(sn->port.state, "open")) {
                        if (strcmp(SESS[k].proto, "ssh") != 0)
                            inv_set(ih, "protocol", SESS[k].proto);
                        break;
                    }
                }
            }
            char *base = NULL;
            StrVec changes = {0};
            if (!text) {
                base = inv_note_text(ih);
            } else {
                char *r1 = inv_note_replace(text, ih, &changes);
                int added = 0;
                base = inv_note_merge(r1, ih, &added);
                free(r1);
            }
            sv_free(&changes);
            inv_import_free(&one);
            Buf part = {0};
            render_part(&part, &st);
            char when[40];
            nm_when(h->start ? h->start : run->start, when, sizeof when);
            int newest = st.last_run == run;   /* tasks only for what this scan opened */
            char *final = put_part(base, part.s, newest ? &st.new_open : NULL, when, addr);
            int unchanged = text && !strcmp(text, final);
            if (c->dry) {
                printf("  would %s %s\n", text ? "update" : "make", rel);
            } else if (unchanged) {
                printf("  same     %s (%s)\n", rel, addr);
                same++;
            } else {
                cn_mkdir_parents(path);
                if (write_file_atomic(path, final, strlen(final)) != 0) {
                    fprintf(stderr, "cnotes: cannot write %s\n", path);
                    failed = 1;
                } else {
                    Buf what = {0};
                    for (size_t k = 0; newest && k < st.new_changes.len; k++) {
                        buf_adds(&what, k ? "; " : "");
                        buf_adds(&what, st.new_changes.items[k]);
                    }
                    if (!text || is_new) {
                        Buf open2 = {0};
                        nm_view_open(&st.view, &open2);
                        printf("  made     %s: %s\n", rel,
                               open2.len ? open2.s : "no open port seen");
                        buf_free(&open2);
                        made++;
                    } else {
                        printf("  updated  %s (%s): %s\n", rel, addr,
                               what.len ? what.s : newest ? "no change" : "older scan added");
                        changed++;
                    }
                    buf_free(&what);
                }
            }
            free(final);
            free(base);
            buf_free(&part);
            state_free(&st);
            free(list);
            sv_free(&files);
            free(text);
            free(path);
        }
    }
    if (!c->dry && (made || changed || same))
        printf("%d made, %d updated, %d the same\n", made, changed, same);
    free(done);
    scans_free(&cache);
    return failed;
}

/* A file given to import: kept in the evidence folder (unless it is in the
 * vault already); its vault-relative path into `rel`. */
static int keep_file(const Ctx *c, const char *given, char *rel, size_t rn)
{
    char *real = realpath(given, NULL);
    char *vroot = realpath(c->root, NULL);
    if (!real) {
        Buf in = {0};                       /* a path inside the vault */
        buf_adds(&in, c->root);
        buf_adds(&in, "/");
        buf_adds(&in, given);
        real = realpath(in.s, NULL);
        buf_free(&in);
    }
    if (!real) {
        fprintf(stderr, "cnotes: cannot read %s: %s\n", given, strerror(errno));
        free(vroot);
        return -1;
    }
    size_t vl = vroot ? strlen(vroot) : 0;
    if (vroot && !strncmp(real, vroot, vl) && real[vl] == '/') {
        snprintf(rel, rn, "%s", real + vl + 1);
        free(real);
        free(vroot);
        return 0;
    }
    free(vroot);
    char dir[600];
    evidence_dir(c->set, "nmap", dir, sizeof dir);
    const char *b = strrchr(real, '/');
    b = b ? b + 1 : real;
    char base[300];
    snprintf(base, sizeof base, "%s", b);
    char *dot = strrchr(base, '.');
    if (dot && !strcmp(dot, ".xml"))
        *dot = '\0';
    for (int k = 1; k < 1000; k++) {
        if (k == 1)
            snprintf(rel, rn, "%s/%s.xml", dir, base);
        else
            snprintf(rel, rn, "%s/%s_%d.xml", dir, base, k);
        char *dst = abs_path(c->root, rel);
        struct stat st;
        int exists = stat(dst, &st) == 0;
        if (!exists) {
            if (c->dry) {
                free(dst);
                break;
            }
            size_t len = 0;
            char *data = read_file_len(real, &len);
            cn_mkdir_parents(dst);
            int bad = !data || write_file_atomic(dst, data, len) != 0;
            free(data);
            free(dst);
            if (bad) {
                fprintf(stderr, "cnotes: cannot copy %s into %s\n", real, rel);
                free(real);
                return -1;
            }
            break;
        }
        /* the same file kept before: use it */
        size_t la = 0, lb = 0;
        char *a = read_file_len(real, &la), *bb = read_file_len(dst, &lb);
        int same = a && bb && la == lb && !memcmp(a, bb, la);
        free(a);
        free(bb);
        free(dst);
        if (same)
            break;
    }
    free(real);
    return 0;
}

int cmd_import_nmap(const Ctx *c, const Vault *v, int nfiles, char **files)
{
    StrVec rels = {0};
    int bad = 0;
    for (int i = 0; i < nfiles; i++) {
        char rel[1024];
        if (keep_file(c, files[i], rel, sizeof rel) != 0) {
            bad = 1;
            continue;
        }
        if (!sv_has_i(&rels, rel))
            sv_push(&rels, xstrdup(rel));
    }
    if (c->folder && !inv_folder_ok(c->folder)) {
        fprintf(stderr, "cnotes: --folder '%s' is not a folder name like lab or site1/core\n",
                c->folder);
        sv_free(&rels);
        return 2;
    }
    if (import_scans(c, v, &rels, c->folder) != 0)
        bad = 1;
    sv_free(&rels);
    return bad ? 1 : 0;
}

/* --- targets ------------------------------------------------------------ */

/* Is `w` an IPv4 address in a.b.c.d/n? (for svc's "the ports a scan found") */
static int v4(const char *s, unsigned *out)
{
    unsigned a, b, c2, d;
    char tail;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c2, &d, &tail) != 4 || a > 255 || b > 255 ||
        c2 > 255 || d > 255)
        return 0;
    *out = a << 24 | b << 16 | c2 << 8 | d;
    return 1;
}

static int in_target(const char *addr, const char *target)
{
    if (!strcmp(addr, target))
        return 1;
    const char *slash = strchr(target, '/');
    unsigned ip, net;
    if (!slash || !v4(addr, &ip))
        return 0;
    char base[64];
    snprintf(base, sizeof base, "%.*s", (int)(slash - target), target);
    int bits = atoi(slash + 1);
    if (!v4(base, &net) || bits < 0 || bits > 32)
        return 0;
    unsigned mask = bits ? 0xFFFFFFFFu << (32 - bits) : 0;
    return (ip & mask) == (net & mask);
}

/* The open ports the vault's host notes know for these addresses and
 * ranges, as -p wants them ("T:22,80,U:53"). */
static void known_ports(const Ctx *c, const Vault *v, const StrVec *targets, Buf *spec)
{
    NmView all = {0};
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!hosts_is_session(n, c->set->ssh_folder))
            continue;
        const char *h = prop1(n, "host"), *open = prop1(n, "open_ports");
        if (!h || !open)
            continue;
        int hit = 0;
        for (size_t k = 0; k < targets->len && !hit; k++)
            hit = in_target(h, targets->items[k]);
        if (!hit)
            continue;
        const Property *pp = props_get(&n->props, "open_ports");
        StrVec words = {0};
        for (size_t k = 0; pp && k < pp->values.len; k++)
            props_split(pp->values.items[k], 0, &words);
        for (size_t k = 0; k < words.len; k++) {
            char proto[8] = "tcp";
            int port = atoi(words.items[k]);
            const char *sl = strchr(words.items[k], '/');
            if (sl)
                snprintf(proto, sizeof proto, "%.7s", sl + 1);
            if (port <= 0 || port > 65535 || nm_view_get(&all, proto, port))
                continue;
            NmHost fh = {0};
            NmPort fp = {0};
            memcpy(fp.proto, proto, sizeof fp.proto);
            fp.portid = port;
            fp.state = "open";
            fp.reason = fp.name = fp.product = fp.version = fp.extrainfo = fp.tunnel =
                fp.method = "";
            fh.ports = &fp;
            fh.nports = 1;
            fh.start = 1;
            NmRun fr = {0};
            nm_view_apply(&all, &fr, &fh);
        }
        sv_free(&words);
    }
    nm_view_sort(&all);
    nm_view_open_spec(&all, spec);
    nm_view_free(&all);
}

/* --- jobs ----------------------------------------------------------------- */

static char *jobs_dir(const char *root)
{
    return cn_state_path(root, "jobs");
}

static void job_write(const char *root, const char *id, const char *fields)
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

static void job_field(const char *text, const char *key, char *out, size_t n)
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

/* nmap's last "About 42.10% done; ETC: 15:30 (0:12:03 remaining)" in a log. */
static void progress_of(const char *log, char *out, size_t n)
{
    out[0] = '\0';
    char *t = log ? read_file(log) : NULL;
    if (!t)
        return;
    const char *best = NULL;
    for (const char *p = t; (p = strstr(p, "% done")); p++)
        best = p;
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

int cmd_jobs(const Ctx *c, const Vault *v)
{
    (void)v;
    char *dir = jobs_dir(c->root);
    if (!dir) {
        fprintf(stderr, "cnotes: no place for jobs (set XDG_STATE_HOME or HOME)\n");
        return 1;
    }
    const char *sub = c->argc ? c->argv[0] : "";
    if ((!strcmp(sub, "log") || !strcmp(sub, "stop")) && c->argc == 2) {
        if (!label_ok(c->argv[1])) {
            fprintf(stderr, "cnotes: no job %s\n", c->argv[1]);
            free(dir);
            return 2;
        }
        Buf p = {0};
        buf_adds(&p, dir);
        buf_adds(&p, "/");
        buf_adds(&p, c->argv[1]);
        buf_adds(&p, ".job");
        char *t = read_file(p.s);
        buf_free(&p);
        free(dir);
        if (!t) {
            fprintf(stderr, "cnotes: no job %s (cnotes jobs lists them)\n", c->argv[1]);
            return 1;
        }
        char log[1100], pid[24];
        job_field(t, "log", log, sizeof log);
        job_field(t, "pid", pid, sizeof pid);
        free(t);
        if (!strcmp(sub, "log")) {
            char *abs = abs_path(c->root, log);
            char *lt = read_file(abs);
            free(abs);
            if (!lt) {
                fprintf(stderr, "cnotes: its log %s is not there\n", log);
                return 1;
            }
            fputs(lt, stdout);
            free(lt);
            return 0;
        }
        int pn = atoi(pid);
        if (pn <= 1 || kill(-pn, SIGINT) != 0) {
            fprintf(stderr, "cnotes: job %s is not running\n", c->argv[1]);
            return 1;
        }
        printf("stopped %s: nmap stops as on Ctrl-C, and what it found is kept "
               "(cnotes nmap --resume continues it)\n", c->argv[1]);
        return 0;
    }
    int clear = !strcmp(sub, "clear");
    if (c->argc && !clear) {
        fprintf(stderr, "usage: cnotes jobs [log ID | stop ID | clear]\n");
        free(dir);
        return 2;
    }
    DIR *d = opendir(dir);
    StrVec names = {0};
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            size_t l = strlen(e->d_name);
            if (l > 4 && !strcmp(e->d_name + l - 4, ".job"))
                sv_push(&names, xstrndup(e->d_name, l - 4));
        }
        closedir(d);
    }
    if (!names.len) {
        printf("no jobs (cnotes nmap ... --bg starts one)\n");
        free(dir);
        sv_free(&names);
        return 0;
    }
    for (size_t i = 0; i + 1 < names.len; i++)     /* (names sort by time: LABEL-YYYYMMDD...) */
        for (size_t k = i + 1; k < names.len; k++)
            if (strcmp(names.items[i], names.items[k]) > 0) {
                char *t = names.items[i];
                names.items[i] = names.items[k];
                names.items[k] = t;
            }
    int cleared = 0;
    for (size_t i = 0; i < names.len; i++) {
        Buf p = {0};
        buf_adds(&p, dir);
        buf_adds(&p, "/");
        buf_adds(&p, names.items[i]);
        buf_adds(&p, ".job");
        char *t = read_file(p.s);
        char pid[24], state[200], cmd[1200], log[1100], started[40];
        job_field(t, "pid", pid, sizeof pid);
        job_field(t, "state", state, sizeof state);
        job_field(t, "cmd", cmd, sizeof cmd);
        job_field(t, "log", log, sizeof log);
        job_field(t, "started", started, sizeof started);
        int pn = atoi(pid);
        int alive = pn > 1 && kill(pn, 0) == 0 && !strncmp(state, "running", 7);
        if (!alive && !strncmp(state, "running", 7))
            snprintf(state, sizeof state, "ended without a word (killed?)");
        if (clear) {
            if (!alive) {
                unlink(p.s);
                cleared++;
            }
        } else {
            char prog[300] = "";
            if (alive) {
                char *abs = abs_path(c->root, log);
                progress_of(abs, prog, sizeof prog);
                free(abs);
            }
            printf("%s  %s%s%s\n    started %s; %s\n    log %s\n", names.items[i], state,
                   prog[0] ? ": " : "", prog, started, cmd, log);
        }
        free(t);
        buf_free(&p);
    }
    if (clear)
        printf("cleared %d finished job%s\n", cleared, cleared == 1 ? "" : "s");
    sv_free(&names);
    free(dir);
    return 0;
}

/* --- running ------------------------------------------------------------- */

static int run_fg(char **argv, int log_fd)
{
    struct sigaction ign, old;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old);          /* Ctrl-C stops nmap, not us: we keep what it found */
    pid_t pid = fork();
    if (pid == 0) {
        struct sigaction dfl;
        memset(&dfl, 0, sizeof dfl);
        dfl.sa_handler = SIG_DFL;
        sigemptyset(&dfl.sa_mask);
        sigaction(SIGINT, &dfl, NULL);
        if (log_fd >= 0) {
            dup2(log_fd, 1);
            dup2(log_fd, 2);
            close(log_fd);
        }
        execvp(argv[0], argv);
        fprintf(stderr, "cnotes: cannot run %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    int status = 0;
    if (pid > 0)
        cn_waitpid(pid, &status);
    sigaction(SIGINT, &old, NULL);
    if (pid < 0)
        return 127;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}

static void usage(void)
{
    fprintf(stderr,
            "usage: cnotes nmap [PROFILE] [TARGET...] [--sudo] [--bg] [--folder F] [--label L]\n"
            "                   [--dry-run] [-- NMAP ARGUMENTS...]\n"
            "       cnotes nmap --resume FILE.gnmap      cnotes nmap profiles\n"
            "  cnotes nmap top 10.0.0.0/24             (profile, then targets)\n"
            "  cnotes nmap svc web01                   (versions and scripts on its known ports)\n"
            "  cnotes nmap #dmz -- -sS -p- -T4 --min-rate 2000\n"
            "  cnotes nmap full 10.0.0.0/16 --bg       (in the background; cnotes jobs)\n");
}

int cmd_nmap(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    int sudo = 0, bg = 0, dry = c->dry, i = 0;
    const char *folder = c->folder, *label = NULL, *resume = NULL, *job = NULL;
    StrVec words = {0}, extra = {0};
    for (i = 0; i < c->argc; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "--")) {
            for (i++; i < c->argc; i++)
                sv_push(&extra, xstrdup(c->argv[i]));
            break;
        }
        if (!strcmp(a, "--sudo"))
            sudo = 1;
        else if (!strcmp(a, "--bg"))
            bg = 1;
        else if (!strcmp(a, "--dry-run"))
            dry = 1;
        else if (!strcmp(a, "--folder") || !strcmp(a, "--label") || !strcmp(a, "--resume") ||
                 !strcmp(a, "--job")) {
            if (i + 1 >= c->argc || !c->argv[i + 1][0]) {
                fprintf(stderr, "cnotes: %s needs a value\n", a);
                sv_free(&words);
                sv_free(&extra);
                return 2;
            }
            const char *val = c->argv[++i];
            if (!strcmp(a, "--folder"))
                folder = val;
            else if (!strcmp(a, "--label"))
                label = val;
            else if (!strcmp(a, "--resume"))
                resume = val;
            else
                job = val;
        } else if (a[0] == '-' && a[1]) {
            fprintf(stderr, "cnotes: %s is not a cnotes nmap option: nmap's own go after --\n"
                    "        (cnotes nmap 10.0.0.0/24 -- %s ...)\n", a, a);
            sv_free(&words);
            sv_free(&extra);
            return 2;
        } else {
            sv_push(&words, xstrdup(a));
        }
    }
    if (words.len == 1 && !strcmp(words.items[0], "profiles")) {
        Buf scratch = {0};
        for (size_t k = 0; PROFILES[k]; k++) {
            char name[40];
            snprintf(name, sizeof name, "%.*s", (int)strcspn(PROFILES[k], ":"), PROFILES[k]);
            const char *args = profile_args(s, name, &scratch);
            printf("%-6s %s\n       %s%s\n", name, args ? args : "", PROFILE_NOTES[k],
                   strcmp(args ? args : "", strchr(PROFILES[k], ':') + 2) ? " (your setting)" : "");
        }
        for (const char *p = s->nmap_profiles; *p;) {      /* the settings' own */
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            char name[60];
            snprintf(name, sizeof name, "%.*s", (int)strcspn(p, ":"), p);
            int builtin = 0;
            for (size_t k = 0; PROFILES[k]; k++)
                builtin |= !strncmp(PROFILES[k], name, strlen(name)) &&
                           PROFILES[k][strlen(name)] == ':';
            if (!builtin)
                printf("%-6s %.*s\n       (your setting)\n", name,
                       (int)(len - strcspn(p, ":") - 1), p + strcspn(p, ":") + 1);
            p += len + (e != NULL);
        }
        char *nm = find_in_path("nmap");
        if (!nm)
            printf("\nnmap is not installed here\n");
        else if (geteuid() == 0)
            printf("\nraw sockets: yes (root)\n");
        else if (nmap_has_caps(nm))
            printf("\nraw sockets: yes (%s has capabilities; cnotes adds --privileged)\n", nm);
        else
            printf("\nraw sockets: no. SYN (top, full), udp and os need them: --sudo, or once\n"
                   "  sudo setcap cap_net_raw,cap_net_admin,cap_net_bind_service+eip %s\n"
                   "without them, top and full become connect scans (-sT)\n", nm);
        free(nm);
        buf_free(&scratch);
        sv_free(&words);
        sv_free(&extra);
        return 0;
    }
    if (folder && !inv_folder_ok(folder)) {
        fprintf(stderr, "cnotes: --folder '%s' is not a folder name like lab or site1/core\n",
                folder);
        sv_free(&words);
        sv_free(&extra);
        return 2;
    }
    char *nmap = find_in_path("nmap");
    if (!nmap && !dry) {
        fprintf(stderr, "cnotes: nmap is not installed (dnf install nmap, apt install nmap, "
                "brew install nmap); cnotes import nmap FILE.xml reads a scan made elsewhere\n");
        sv_free(&words);
        sv_free(&extra);
        return 1;
    }
    /* profile */
    const char *profile = NULL;
    Buf scratch = {0};
    StrVec args = {0};
    if (!resume && words.len) {
        const char *pa = profile_args(s, words.items[0], &scratch);
        if (pa) {
            profile = words.items[0];
            split_words(pa, &args);
        }
    }
    if (!resume && !profile && !extra.len) {
        profile = "top";
        const char *top = profile_args(s, "top", &scratch);
        split_words(top ? top : "-sS --top-ports 1000", &args);
    }
    /* targets: notes, folders, #tags, all -> addresses; the rest as given */
    StrVec targets = {0};
    for (size_t k = profile && words.len && !strcmp(words.items[0], profile) ? 1 : 0;
         k < words.len; k++) {
        IdxVec picked = {0};
        StrVec unmatched = {0};
        char *one[1] = { words.items[k] };
        inv_select(v, s->ssh_folder, one, 1, &picked, &unmatched);
        if (picked.len) {
            for (size_t j = 0; j < picked.len; j++) {
                const Note *n = &v->notes[picked.items[j]];
                const char *h = prop1(n, "host");
                char host[300];
                if (h) {
                    const char *at = strrchr(h, '@');
                    snprintf(host, sizeof host, "%s", at ? at + 1 : h);
                } else {
                    snprintf(host, sizeof host, "%s", n->title);
                }
                if (!sv_has_i(&targets, host))
                    sv_push(&targets, xstrdup(host));
            }
        } else if (words.items[k][0] == '#') {
            fprintf(stderr, "cnotes: no host note has the tag %s\n", words.items[k]);
            iv_free(&picked);
            sv_free(&unmatched);
            sv_free(&targets);
            sv_free(&args);
            sv_free(&words);
            sv_free(&extra);
            buf_free(&scratch);
            free(nmap);
            return 2;
        } else {
            sv_push(&targets, xstrdup(words.items[k]));
        }
        iv_free(&picked);
        sv_free(&unmatched);
    }
    int has_input = 0;
    for (size_t k = 0; k < extra.len; k++)
        has_input |= !strcmp(extra.items[k], "-iL") || !strcmp(extra.items[k], "-iR");
    if (!resume && !targets.len && !has_input) {
        usage();
        fprintf(stderr, "cnotes: no target: an address, a range, a host's note, a folder, a #tag "
                "or all (or -iL FILE after --)\n");
        sv_free(&targets);
        sv_free(&args);
        sv_free(&words);
        sv_free(&extra);
        buf_free(&scratch);
        free(nmap);
        return 2;
    }
    if (profile && (!strcmp(profile, "svc") || !strcmp(profile, "vuln"))) {
        int given_p = 0;
        for (size_t k = 0; k < extra.len; k++)
            given_p |= !strncmp(extra.items[k], "-p", 2) || !strcmp(extra.items[k], "--top-ports");
        if (!given_p) {
            Buf spec = {0};
            known_ports(c, v, &targets, &spec);
            if (!spec.len && !strcmp(profile, "svc")) {
                fprintf(stderr, "cnotes: no open port is known for those targets yet: run "
                        "cnotes nmap top (or full, udp) first, or give -- -p PORTS\n");
                buf_free(&spec);
                sv_free(&targets);
                sv_free(&args);
                sv_free(&words);
                sv_free(&extra);
                buf_free(&scratch);
                free(nmap);
                return 1;
            }
            if (spec.len) {
                sv_push(&args, xstrdup("-p"));
                sv_push(&args, buf_take(&spec));
            }
            buf_free(&spec);
        }
    }
    for (size_t k = 0; k < extra.len; k++)
        sv_push(&args, xstrdup(extra.items[k]));
    /* privileges */
    int root = geteuid() == 0, caps = nmap && nmap_has_caps(nmap);
    if (!root && !sudo && caps) {
        int has = 0;
        for (size_t k = 0; k < args.len; k++)
            has |= !strcmp(args.items[k], "--privileged") || !strcmp(args.items[k], "--unprivileged");
        if (!has)
            sv_push(&args, xstrdup("--privileged"));
    } else if (!root && !sudo && needs_raw(&args)) {
        if (profile && !extra.len) {        /* a built-in SYN scan: connect scan instead */
            int swapped = 0;
            for (size_t k = 0; k < args.len; k++)
                if (!strcmp(args.items[k], "-sS")) {
                    free(args.items[k]);
                    args.items[k] = xstrdup("-sT");
                    swapped = 1;
                }
            if (swapped && !needs_raw(&args))
                fprintf(stderr, "cnotes: no raw sockets here, so this is a connect scan (-sT) "
                        "instead of SYN (for SYN: --sudo, or setcap; cnotes nmap profiles says how)\n");
            else
                setcap_advice();
        } else {
            setcap_advice();
        }
    }
    /* files */
    char dir[600], stamp[40], base[800];
    evidence_dir(s, "nmap", dir, sizeof dir);
    stamp_now(stamp, sizeof stamp);
    if (label && !label_ok(label)) {
        fprintf(stderr, "cnotes: --label is letters, digits, - _ . (at most 60)\n");
        sv_free(&targets);
        sv_free(&args);
        sv_free(&words);
        sv_free(&extra);
        buf_free(&scratch);
        free(nmap);
        return 2;
    }
    if (job) {
        if (!label_ok(job)) {
            fprintf(stderr, "cnotes: bad --job\n");
            return 2;
        }
        snprintf(base, sizeof base, "%s/%s", dir, job);
    } else if (resume) {
        char *real = realpath(resume, NULL), *vr = realpath(c->root, NULL);
        size_t vl = vr ? strlen(vr) : 0;
        if (real && vr && !strncmp(real, vr, vl) && real[vl] == '/')
            snprintf(base, sizeof base, "%s", real + vl + 1);   /* the vault's: relative */
        else
            snprintf(base, sizeof base, "%s", real ? real : resume);
        free(real);
        free(vr);
        size_t bl = strlen(base);
        if (bl > 6 && !strcmp(base + bl - 6, ".gnmap"))
            base[bl - 6] = '\0';
        else if (bl > 4 && (!strcmp(base + bl - 4, ".xml") || !strcmp(base + bl - 4, ".log") ||
                            !strcmp(base + bl - 5, ".nmap")))
            base[bl - (base[bl - 5] == '.' ? 5 : 4)] = '\0';
    } else {
        snprintf(base, sizeof base, "%s/%s-%s", dir, label ? label : profile ? profile : "nmap",
                 stamp);
    }
    const char *idname = strrchr(base, '/') ? strrchr(base, '/') + 1 : base;
    StrVec argv = {0};
    int rc = 0;
    Buf shown = {0};
    if (sudo && !root) {
        sv_push(&argv, xstrdup("sudo"));
        if (bg || job)
            sv_push(&argv, xstrdup("-n"));
    }
    sv_push(&argv, xstrdup("nmap"));       /* (as typed: the scan's own record says nmap) */
    char *abs_base = base[0] == '/' ? xstrdup(base) : abs_path(c->root, base);
    char gnmap[1100];
    snprintf(gnmap, sizeof gnmap, "%s.gnmap", abs_base);
    if (resume && !dry) {
        char *g = read_file(gnmap);
        int usable = g && strstr(g, "# Nmap ") != NULL;
        free(g);
        if (!usable) {
            fprintf(stderr, "cnotes: %s has nothing nmap can resume from: nmap resumes host by "
                    "host from the .gnmap, and no host had finished. Run the scan again.\n", gnmap);
            rc = 1;
            goto out;
        }
    }
    if (resume) {
        sv_push(&argv, xstrdup("--resume"));
        sv_push(&argv, xstrdup(gnmap));
    } else {
        for (size_t k = 0; k < args.len; k++)
            sv_push(&argv, xstrdup(args.items[k]));
        sv_push(&argv, xstrdup("-oA"));
        sv_push(&argv, xstrdup(abs_base));
        if (job || bg) {
            sv_push(&argv, xstrdup("--stats-every"));
            sv_push(&argv, xstrdup("30s"));
        }
        for (size_t k = 0; k < targets.len; k++)
            sv_push(&argv, xstrdup(targets.items[k]));
    }
    for (size_t k = 0; k < argv.len; k++) {
        if (k)
            buf_adds(&shown, " ");
        int q = strpbrk(argv.items[k], " \t'\"") != NULL;
        if (q)
            buf_adds(&shown, "'");
        buf_adds(&shown, argv.items[k]);
        if (q)
            buf_adds(&shown, "'");
    }
    if (dry) {
        printf("would run: %s\n", shown.s);
        printf("then keep %s.xml (and .nmap, .gnmap) and update each host's note\n", base);
        goto out;
    }
    if (bg && !job) {                       /* again, detached, with --job NAME */
        char *self = cn_self_exe();
        char logrel[1100], *logabs;
        snprintf(logrel, sizeof logrel, "%s.log", base);
        logabs = abs_path(c->root, logrel);
        cn_mkdir_parents(logabs);
        StrVec again = {0};
        sv_push(&again, xstrdup(self ? self : "cnotes"));
        sv_push(&again, xstrdup("--vault"));
        sv_push(&again, xstrdup(c->root));
        sv_push(&again, xstrdup("nmap"));
        int after_dd = 0;
        for (int k = 0; k < c->argc; k++) {
            after_dd |= !strcmp(c->argv[k], "--");
            if (after_dd || strcmp(c->argv[k], "--bg") != 0)
                sv_push(&again, xstrdup(c->argv[k]));
        }
        /* --job goes before any -- */
        size_t at = again.len;
        for (size_t k = 4; k < again.len; k++)
            if (!strcmp(again.items[k], "--")) {
                at = k;
                break;
            }
        sv_push(&again, NULL);
        sv_push(&again, NULL);
        memmove(again.items + at + 2, again.items + at, (again.len - 2 - at) * sizeof *again.items);
        again.items[at] = xstrdup("--job");
        again.items[at + 1] = xstrdup(idname);
        if (sudo && !root)
            fprintf(stderr, "cnotes: a background job cannot ask for sudo's password: run "
                    "sudo -v first (or setcap nmap)\n");
        pid_t pid = fork();
        if (pid == 0) {
            setsid();
            int fd = open(logabs, O_WRONLY | O_CREAT | O_APPEND, 0600);
            int nul = open("/dev/null", O_RDONLY);
            if (nul >= 0) {
                dup2(nul, 0);
                close(nul);
            }
            if (fd >= 0) {
                dup2(fd, 1);
                dup2(fd, 2);
                close(fd);
            }
            sv_push(&again, NULL);
            execv(again.items[0], again.items);
            _exit(127);
        }
        free(self);
        free(logabs);
        sv_free(&again);
        if (pid < 0) {
            fprintf(stderr, "cnotes: cannot start the job: %s\n", strerror(errno));
            rc = 1;
            goto out;
        }
        char started[40], fields[3000];
        nm_when((long)cn_now(), started, sizeof started);
        snprintf(fields, sizeof fields, "pid=%d\nstarted=%s\ncmd=%.1200s\nlog=%.1000s\nstate=running\n",
                 (int)pid, started, shown.s, logrel);
        job_write(c->root, idname, fields);
        printf("started %s in the background (pid %d)\n  cnotes jobs        its progress\n"
               "  cnotes jobs log %s\n  cnotes jobs stop %s   (what it found so far is kept)\n",
               idname, (int)pid, idname, idname);
        goto out;
    }
    cn_mkdir_parents(gnmap);
    if (job) {
        char fields[200];
        snprintf(fields, sizeof fields, "pid=%d\n", (int)getpid());
        job_write(c->root, job, fields);
    }
    fprintf(stderr, "-- %s\n", shown.s);
    if (in_wsl())
        fprintf(stderr, "   (WSL: raw scans and ARP see WSL's own network unless "
                "networkingMode=mirrored is set in .wslconfig)\n");
    sv_push(&argv, NULL);
    int code = run_fg(argv.items, -1);
    argv.len--;
    char xmlrel[1100];
    snprintf(xmlrel, sizeof xmlrel, "%s.xml", base);
    char *xmlabs = abs_path(c->root, xmlrel);
    if (base[0] == '/') {                   /* (--resume of a path outside the vault) */
        free(xmlabs);
        xmlabs = xstrdup(xmlrel);
    }
    struct stat st;
    if (stat(xmlabs, &st) != 0 || st.st_size == 0) {
        fprintf(stderr, "cnotes: nmap wrote no XML (exit %d)\n", code);
        if (!root && !sudo && !caps && needs_raw(&args))
            setcap_advice();
        if (job) {
            char f[80];
            snprintf(f, sizeof f, "state=failed (exit %d)\n", code);
            job_write(c->root, job, f);
        }
        free(xmlabs);
        rc = 1;
        goto out;
    }
    if (code != 0)
        fprintf(stderr, "cnotes: nmap stopped (exit %d); what it found is kept\n", code);
    char **one = (char *[]){ xmlabs };
    rc = cmd_import_nmap(c, v, 1, one);
    if (job) {
        char f[80];
        snprintf(f, sizeof f, "state=done (exit %d)\n", code);
        job_write(c->root, job, f);
    }
    free(xmlabs);
out:
    buf_free(&shown);
    sv_free(&argv);
    free(abs_base);
    sv_free(&targets);
    sv_free(&args);
    sv_free(&words);
    sv_free(&extra);
    buf_free(&scratch);
    free(nmap);
    return rc;
}

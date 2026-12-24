/*
 * cnotes finding report [NOTE] [--html FILE] [--docx FILE]
 *
 * One note with everything a reader of the findings needs: the counts, what
 * was in scope, each finding in full, the hosts, and the evidence files with
 * their hashes. Those parts are written again each time, between cnotes's
 * marks; "In short", "How it was done" and whatever else is written around
 * them is the author's and stays. --html makes one file of it that opens
 * anywhere, its pictures inside; --docx has pandoc make a Word document.
 * What the loot store holds is never read here.
 */
#define _XOPEN_SOURCE 700
#include "cli_finding.h"
#include "clip.h"
#include "cvss.h"
#include "evidence.h"
#include "hosts.h"
#include "ops.h"
#include "publish.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void cell(Buf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '|')
            buf_adds(b, "\\|");
        else
            buf_add(b, (unsigned char)*s < 0x20 ? " " : s, 1);
    }
}

static void row(Buf *b, const char *const *cells, size_t n)
{
    buf_adds(b, "|");
    for (size_t i = 0; i < n; i++) {
        buf_adds(b, " ");
        cell(b, cells[i]);
        buf_adds(b, " |");
    }
    buf_adds(b, "\n");
}

/* --- the parts ------------------------------------------------------------- */

/* The names of its open places' hosts, each once. */
static void hosts_into(const Finding *f, int state, StrVec *out)
{
    for (size_t i = 0; i < f->places.len; i++)
        if ((state < 0 || f->places.items[i].state == state) && !sv_has_i(out, f->places.items[i].host))
            sv_push(out, xstrdup(f->places.items[i].host));
}

static void summary(const FdList *l, const char *now, Buf *b, char *said, size_t sn)
{
    size_t n[FD_LEVELS][FD_STATES] = { { 0 } }, by[FD_STATES] = { 0 };
    StrVec hosts = {0};
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        n[f->level][f->state]++;
        by[f->state]++;
        if (f->state == FD_OPEN)
            hosts_into(f, FD_OPEN, &hosts);
    }
    char a[60], h[60], t[300];
    fd_count(a, sizeof a, by[FD_OPEN], "open finding");
    fd_count(h, sizeof h, hosts.len, "host");
    snprintf(said, sn, "%s%s%s", a, hosts.len ? " on " : "", hosts.len ? h : "");
    sv_free(&hosts);
    snprintf(t, sizeof t, "As of %s: %s.\n", now, said);
    buf_adds(b, t);
    if (by[FD_OPEN] + by[FD_FIXED] + by[FD_ACCEPTED])
        buf_adds(b, "\n| Severity | Open | Fixed | Accepted |\n|---|---|---|---|\n");
    for (int k = 0; k < FD_LEVELS; k++)
        if (n[k][FD_OPEN] + n[k][FD_FIXED] + n[k][FD_ACCEPTED]) {
            snprintf(t, sizeof t, "| %s | %zu | %zu | %zu |\n", fd_level(k), n[k][FD_OPEN], n[k][FD_FIXED],
                     n[k][FD_ACCEPTED]);
            buf_adds(b, t);
        }
    if (by[FD_ACCEPTED])
        buf_adds(b, "\nAccepted: known, and left as it is; each says why.\n");
}

/* The heading a finding has in the report: "F-003 Root can log in". */
static char *heading(const Finding *f)
{
    Buf b = {0};
    char *t = fd_words_line(f->title, 400);
    buf_adds(&b, f->id);
    buf_adds(&b, f->id[0] ? " " : "");
    buf_adds(&b, t);
    free(t);
    return buf_take(&b);
}

static void link_to(const Vault *v, const Finding *f, Buf *b)
{
    const Note *n = &v->notes[f->note];
    buf_adds(b, "[[");
    buf_adds(b, vault_resolve(v, n->title) == (long)f->note ? n->title : n->rel);
    buf_adds(b, "|");
    buf_adds(b, f->id[0] ? f->id : n->title);
    buf_adds(b, "]]");
}

static void score_into(const Finding *f, char *out, size_t n)
{
    out[0] = '\0';
    if (f->score >= 0)
        cvss_text(f->score, out, n);
}

static void hosts_words(const Finding *f, int state, char *out, size_t n)
{
    StrVec h = {0};
    hosts_into(f, state, &h);
    if (h.len == 1)
        snprintf(out, n, "%.100s", h.items[0]);
    else if (h.len)
        fd_count(out, n, h.len, "host");
    else
        snprintf(out, n, "-");
    sv_free(&h);
}

static void findings(const Vault *v, const FdList *l, Buf *b)
{
    size_t open = 0, fixed = 0, wrong = 0;
    for (size_t i = 0; i < l->len; i++) {
        open += l->items[i].state == FD_OPEN || l->items[i].state == FD_ACCEPTED;
        fixed += l->items[i].state == FD_FIXED;
        wrong += l->items[i].state == FD_FALSE;
    }
    char t[300], score[12], hosts[120];
    if (!open)
        buf_adds(b, "None is open.\n");
    else
        buf_adds(b, "| ID | Finding | Severity | Score | Hosts | Status |\n|---|---|---|---|---|---|\n");
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        if (f->state != FD_OPEN && f->state != FD_ACCEPTED)
            continue;
        Buf link = {0};
        link_to(v, f, &link);
        score_into(f, score, sizeof score);
        hosts_words(f, f->state, hosts, sizeof hosts);
        char *title = fd_words_line(f->title, 400);
        row(b, (const char *const[]){ link.s, title, fd_level(f->level), score, hosts, fd_state(f->state) }, 6);
        free(title);
        buf_free(&link);
    }
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        const Note *n = &v->notes[f->note];
        if (f->state != FD_OPEN && f->state != FD_ACCEPTED)
            continue;
        char *head = heading(f);
        buf_adds(b, "\n### ");
        buf_adds(b, head);
        free(head);
        score_into(f, score, sizeof score);
        hosts_words(f, f->state, hosts, sizeof hosts);
        Buf sc = {0};
        buf_adds(&sc, score[0] ? score : "-");
        if (score[0]) {
            buf_adds(&sc, " `");
            buf_adds(&sc, f->cvss);
            buf_adds(&sc, "`");
        }
        snprintf(t, sizeof t, "%s%s%s", fd_state(f->state), hosts[0] == '-' ? "" : " on ", hosts[0] == '-' ? "" : hosts);
        buf_adds(b, "\n\n| Severity | Score | Status | Found | Found by |\n|---|---|---|---|---|\n");
        row(b, (const char *const[]){ fd_level(f->level), sc.s, t, f->found, f->tool[0] ? f->tool : "hand" }, 5);
        buf_free(&sc);
        Buf body = {0};
        fd_body(n->text, n->body_off, 2, &body);
        if (body.len) {
            buf_adds(b, "\n");
            buf_adds(b, body.s);
        }
        buf_free(&body);
    }
    if (fixed)
        buf_adds(b, "\n### Fixed since they were found\n\n| ID | Finding | Severity | Hosts | Fixed |\n|---|---|---|---|---|\n");
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        if (f->state != FD_FIXED)
            continue;
        const char *last = "";
        for (size_t k = 0; k < f->places.len; k++)
            if (strcmp(f->places.items[k].since, last) > 0)
                last = f->places.items[k].since;
        Buf link = {0};
        link_to(v, f, &link);
        hosts_words(f, FD_FIXED, hosts, sizeof hosts);
        char *title = fd_words_line(f->title, 400);
        row(b, (const char *const[]){ link.s, title, fd_level(f->level), hosts, last }, 5);
        free(title);
        buf_free(&link);
    }
    if (wrong) {
        fd_count(hosts, sizeof hosts, wrong, "false positive");
        snprintf(t, sizeof t, "\nLeft out: %s, looked into and found not to be so.\n", hosts);
        buf_adds(b, t);
    }
}

/* What scope.md says is in and out, if it says anything. */
static void scope(const Vault *v, Buf *b)
{
    long i = vault_find_rel(v, "scope");
    if (i < 0)
        return;
    const Note *n = &v->notes[i];
    Buf body = {0};
    fd_body(n->text, n->body_off, 1, &body);
    /* (an empty "- " says nothing, and neither does its heading) */
    Buf once = {0};
    for (const char *p = body.s ? body.s : ""; *p;) {
        size_t l = strcspn(p, "\n");
        if (!(l <= 2 && l && *p == '-'))
            buf_add(&once, p, l + (p[l] == '\n'));
        p += l + (p[l] == '\n');
    }
    if (once.s)
        fd_body(once.s, 0, 0, b);
    buf_free(&once);
    buf_free(&body);
}

typedef struct {
    char *name, *link;
    size_t n[FD_LEVELS];
    long note;
} HostRow;

static int host_row_cmp(const void *a, const void *b)
{
    return fd_natural(((const HostRow *)a)->name, ((const HostRow *)b)->name);
}

static const char *prop(const Note *n, const char *name)
{
    const Property *p = props_get(&n->props, name);
    return p && p->values.len ? p->values.items[0] : "";
}

static void hosts(const Ctx *c, const Vault *v, const FdList *l, Buf *b)
{
    HostRow *r = NULL;
    size_t len = 0, cap = 0;
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!hosts_is_session(n, c->set->ssh_folder) || !strstr(n->text, "<!-- cnotes:"))
            continue;                       /* (nothing has looked at it) */
        if (len == cap)
            r = xrealloc(r, (cap = cap ? cap * 2 : 32) * sizeof *r);
        memset(&r[len], 0, sizeof *r);
        r[len].name = xstrdup(n->title);
        Buf link = {0};
        ops_link_text(v, i, 0, &link);
        r[len].link = buf_take(&link);
        r[len++].note = (long)i;
    }
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        StrVec h = {0};
        if (f->state != FD_OPEN)
            continue;
        hosts_into(f, FD_OPEN, &h);
        for (size_t k = 0; k < h.len; k++) {
            size_t j = 0;
            while (j < len && !str_ieq(r[j].name, h.items[k]))
                j++;
            if (j == len) {
                if (len == cap)
                    r = xrealloc(r, (cap = cap ? cap * 2 : 32) * sizeof *r);
                memset(&r[len], 0, sizeof *r);
                r[len].name = xstrdup(h.items[k]);
                r[len++].note = -1;
            }
            r[j].n[f->level]++;
        }
        sv_free(&h);
    }
    if (len) {
        qsort(r, len, sizeof *r, host_row_cmp);
        buf_adds(b, "| Host | Address | System | Open ports | Open findings |\n|---|---|---|---|---|\n");
    }
    for (size_t i = 0; i < len; i++) {
        const Note *n = r[i].note >= 0 ? &v->notes[r[i].note] : NULL;
        const char *host = n ? prop(n, "host") : "", *at = strrchr(host, '@');
        const Property *op = n ? props_get(&n->props, "open_ports") : NULL;
        Buf ports = {0}, open = {0};
        buf_add(&ports, "", 0);
        buf_add(&open, "", 0);
        for (size_t k = 0; op && k < op->values.len; k++) {
            buf_adds(&ports, k ? ", " : "");
            buf_adds(&ports, op->values.items[k]);
        }
        for (int k = 0; k < FD_LEVELS; k++)
            if (r[i].n[k]) {
                char t[40];
                snprintf(t, sizeof t, "%s%zu %s", open.len ? ", " : "", r[i].n[k], fd_level(k));
                buf_adds(&open, t);
            }
        row(b, (const char *const[]){ r[i].link ? r[i].link : r[i].name, at ? at + 1 : host, n ? prop(n, "os") : "",
                                      ports.s, open.len ? open.s : "none" }, 5);
        buf_free(&ports);
        buf_free(&open);
        free(r[i].name);
        free(r[i].link);
    }
    free(r);
}

static int by_name(const void *a, const void *b)
{
    return fd_natural(*(char *const *)a, *(char *const *)b);
}

/* The evidence folder's files, each with its size and SHA-256; a folder with
 * its own SHA256SUMS is one line, with that file's hash. */
static void evidence(const char *root, const char *dir, int deeper, size_t *n, Buf *b)
{
    Buf p = {0};
    buf_adds(&p, root);
    buf_adds(&p, "/");
    buf_adds(&p, dir);
    DIR *d = opendir(p.s);
    StrVec names = {0};
    for (struct dirent *e; d && (e = readdir(d));)
        if (e->d_name[0] != '.')
            sv_push(&names, xstrdup(e->d_name));
    if (d)
        closedir(d);
    if (names.len)
        qsort(names.items, names.len, sizeof *names.items, by_name);
    int sums = sv_has_i(&names, "SHA256SUMS");
    for (size_t i = 0; i < names.len; i++) {
        if ((sums && strcmp(names.items[i], "SHA256SUMS")) || !strcmp(names.items[i], "README.md"))
            continue;
        Buf f = {0}, r = {0};
        buf_adds(&f, p.s);
        buf_adds(&f, "/");
        buf_adds(&f, names.items[i]);
        buf_adds(&r, dir);
        buf_adds(&r, "/");
        buf_adds(&r, names.items[i]);
        struct stat st;
        char sha[65], size[40], day[20];
        int there = lstat(f.s, &st) == 0;
        if (there && S_ISDIR(st.st_mode)) {
            if (deeper)
                evidence(root, r.s, deeper - 1, n, b);
        } else if (there && S_ISREG(st.st_mode) && ev_sha256_file(f.s, sha) == 0) {
            struct tm tmv;
            strftime(day, sizeof day, "%Y-%m-%d %H:%M", localtime_r(&st.st_mtime, &tmv));
            if (st.st_size < 10240)
                snprintf(size, sizeof size, "%lld bytes", (long long)st.st_size);
            else
                snprintf(size, sizeof size, "%lld KiB", (long long)(st.st_size + 512) / 1024);
            char *name = fd_code(r.s, 500);
            Buf s = {0};
            buf_adds(&s, "`");
            buf_adds(&s, sha);
            buf_adds(&s, "`");
            if (!(*n)++)
                buf_adds(b, "| File | Kept | Size | SHA-256 |\n|---|---|---|---|\n");
            row(b, (const char *const[]){ name, day, size, s.s }, 4);
            buf_free(&s);
            free(name);
        }
        buf_free(&f);
        buf_free(&r);
    }
    sv_free(&names);
    buf_free(&p);
}

/* --- one page, and a Word document ----------------------------------------- */

typedef struct {
    const Vault *v;
    const FdList *l;
    IdxVec pictures;                        /* attachments shown, in order */
} Page;

static int is_picture(const char *path, const char **type)
{
    static const char *const T[][2] = { { ".png", "image/png" }, { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" },
        { ".gif", "image/gif" }, { ".webp", "image/webp" }, { ".svg", "image/svg+xml" } };
    const char *dot = strrchr(path, '.');
    for (size_t k = 0; dot && k < sizeof T / sizeof T[0]; k++)
        if (str_ieq(dot, T[k][0])) {
            *type = T[k][1];
            return 1;
        }
    return 0;
}

/* A finding is further down this page; a picture goes into it; any other
 * note is not there for the reader. */
static int page_link(void *ctx, const char *target, int md, int embed, char *href, size_t n)
{
    Page *p = ctx;
    const char *type;
    (void)md;
    if (embed) {
        long a = vault_resolve_attachment(p->v, target);
        if (a < 0 || !is_picture(p->v->attachments.items[a], &type))
            return 0;
        snprintf(href, n, "cnotes-picture-%zu-", p->pictures.len);
        iv_push(&p->pictures, (size_t)a);
        return 2;
    }
    long i = vault_resolve(p->v, target);
    for (size_t k = 0; i >= 0 && k < p->l->len; k++) {
        const Finding *f = &p->l->items[k];
        if (f->note != (size_t)i || (f->state != FD_OPEN && f->state != FD_ACCEPTED))
            continue;
        char slug[512], *h = heading(f);
        pub_slug(h, strlen(h), slug, sizeof slug);
        free(h);
        snprintf(href, n, "#%s", slug);
        return 1;
    }
    return 0;
}

static void base64(Buf *b, const unsigned char *s, size_t n)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < n; i += 3) {
        unsigned x = (unsigned)s[i] << 16 | (i + 1 < n ? (unsigned)s[i + 1] << 8 : 0) | (i + 2 < n ? s[i + 2] : 0);
        char o[4] = { A[x >> 18], A[x >> 12 & 63], i + 1 < n ? A[x >> 6 & 63] : '=', i + 2 < n ? A[x & 63] : '=' };
        buf_add(b, o, 4);
    }
}

static const char REPORT_CSS[] =
    "main{max-width:60rem}td.sev{font-weight:600}.unpublished{color:inherit;border:0}"
    "td.critical{background:#7f1d1d;color:#fff}td.high{background:#fecaca;color:#450a0a}"
    "td.medium{background:#fde68a;color:#451a03}td.low{background:#dbeafe;color:#172554}"
    "td.info,td.not-rated{background:#e5e7eb;color:#111827}"
    "td.sev,td.when,td:first-child a{white-space:nowrap}h2{border-bottom:1px solid var(--line);padding-bottom:.2em}td code{overflow-wrap:anywhere}"
    "@media print{h2{break-before:auto}td.sev{print-color-adjust:exact;-webkit-print-color-adjust:exact}}";

/* How wide the columns of the table at p are to be, for pandoc, which makes
 * them all alike otherwise: by what is in them, a <colgroup>. */
static void columns(const char *p, Buf *out)
{
    enum { MOST = 36, COLS = 16 };
    size_t want[COLS] = { 0 }, n = 0, col = 0, len = 0, sum = 0;
    const char *end = strstr(p, "</table>");
    int in = 0;
    for (const char *q = p; end && q < end; q++) {
        if (*q == '<') {
            if (!strncmp(q, "<tr", 3)) {
                col = 0;
            } else if (!strncmp(q, "<td", 3) || (!strncmp(q, "<th", 3) && q[3] != 'e')) {
                in = 1;
                len = 0;
            } else if (!strncmp(q, "</td", 4) || !strncmp(q, "</th>", 5)) {
                size_t w = len < MOST ? len : MOST;
                if (col < COLS && w + 5 > want[col])
                    want[col] = w + 5;
                in = 0;
                col++;
                n = col > n ? col : n;
            }
            q += strcspn(q, ">");
            if (q >= end)
                break;
        } else if (in && ((unsigned char)*q & 0xC0) != 0x80) {
            if (*q == '&')
                q += strcspn(q, ";");
            len++;
        }
    }
    for (size_t i = 0; i < n && i < COLS; i++)
        sum += want[i];
    if (n < 2 || n > COLS || !sum)
        return;
    buf_adds(out, "<colgroup>");
    for (size_t i = 0; i < n; i++) {
        char t[60];
        snprintf(t, sizeof t, "<col style=\"width:%zu%%\">", want[i] * 100 / sum);
        buf_adds(out, t);
    }
    buf_adds(out, "</colgroup>");
}

/* The report's note as one HTML page. `word`: for pandoc to make a Word
 * document of, which has the title by itself. */
static void page(const Vault *v, const FdList *l, const char *title, const char *body, int word, Buf *out)
{
    Page pc = { v, l, { 0 } };
    Buf html = {0};
    buf_adds(&html, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>");
    pub_escape(&html, title, strlen(title));
    buf_adds(&html, "</title>\n<style>");
    buf_adds(&html, publish_css);
    buf_adds(&html, REPORT_CSS);
    buf_adds(&html, "</style>\n</head>\n<body>\n<main>\n");
    if (!word) {
        buf_adds(&html, "<h1 class=\"title\">");
        pub_escape(&html, title, strlen(title));
        buf_adds(&html, "</h1>\n");
    }
    pub_render(body, 0, page_link, &pc, &html);
    buf_adds(&html, "</main>\n</body>\n</html>\n");
    for (const char *p = html.s; *p;) {     /* the severities in their colors, the pictures in place */
        if (!strncmp(p, "<td>", 4)) {
            int k = 0;
            for (; k < FD_LEVELS; k++) {
                size_t n = strlen(fd_level(k));
                if (!strncmp(p + 4, fd_level(k), n) && !strncmp(p + 4 + n, "</td>", 5))
                    break;
            }
            if (k < FD_LEVELS) {
                buf_adds(out, "<td class=\"sev ");
                buf_adds(out, k == FD_UNRATED ? "not-rated" : fd_level(k));
                buf_adds(out, "\">");
                p += 4;
                continue;
            }
            char at[20];
            fd_when(p + 4, at);
            if (at[0] && !strncmp(p + 4 + strlen(at), "</td>", 5)) {
                buf_adds(out, "<td class=\"when\">");
                p += 4;
                continue;
            }
        }
        if (word && !strncmp(p, "<table>", 7)) {
            buf_adds(out, "<table>");
            columns(p, out);
            p += 7;
            continue;
        }
        if (!strncmp(p, "<img src=\"cnotes-picture-", 25)) {
            char *end;
            unsigned long k = strtoul(p + 25, &end, 10);
            const char *type = "";
            if (*end == '-' && k < pc.pictures.len && is_picture(v->attachments.items[pc.pictures.items[k]], &type)) {
                Buf f = {0};
                size_t n = 0;
                buf_adds(&f, v->root);
                buf_adds(&f, "/");
                buf_adds(&f, v->attachments.items[pc.pictures.items[k]]);
                char *data = read_file_len(f.s, &n);
                buf_free(&f);
                buf_adds(out, "<img src=\"data:");
                buf_adds(out, type);
                buf_adds(out, ";base64,");
                if (data)
                    base64(out, (const unsigned char *)data, n);
                free(data);
                p = end + 1;
                continue;
            }
        }
        buf_add(out, p++, 1);
    }
    buf_free(&html);
    iv_free(&pc.pictures);
}

static int word_document(const char *root, const Buf *html, const char *to)
{
    if (!cn_on_path("pandoc")) {
        fprintf(stderr, "cnotes: --docx needs pandoc (sudo dnf install pandoc, sudo apt install pandoc). Word opens the "
                        "page --html writes, too\n");
        return 1;
    }
    char *dir = cn_state_path(root, "tmp");
    Buf t = {0};
    buf_adds(&t, dir ? dir : "/tmp");
    buf_adds(&t, "/report.XXXXXX");
    free(dir);
    cn_mkdir_parents(t.s);
    int fd = mkstemp(t.s), rc = 1;
    if (fd >= 0) {
        close(fd);
        if (write_file_atomic(t.s, html->s, html->len) == 0) {
            char *argv[] = { "pandoc", "-f", "html", "-t", "docx", "-o", (char *)to, t.s, NULL };
            Buf said = {0};
            rc = hosts_run_all(argv, &said) != 0;
            if (rc)
                fprintf(stderr, "cnotes: pandoc could not write %s: %s\n", to, said.s ? said.s : "");
            buf_free(&said);
        }
        unlink(t.s);
    } else {
        fprintf(stderr, "cnotes: cannot make a temporary file: %s\n", strerror(errno));
    }
    buf_free(&t);
    return rc;
}

/* Lines that look as if a password, key or token were in them: said, since
 * the report goes to somebody else. */
static void warn_secrets(const Ctx *c, const char *text)
{
    Redactor r;
    char err[300], at[200] = "";
    size_t n = 0, no = 0, w = 0;
    if (redactor_init(&r, 1, c->set->ssh_redact, err, sizeof err) != 0)
        return;
    for (const char *p = text; *p;) {
        size_t l = strcspn(p, "\n"), full = l + (p[l] == '\n'), ol;
        no++;
        char *line = xstrndup(p, full), *one;
        for (char *q = line; (q = strstr(q, "NOPASSWD:")); q += 9)     /* (sudo's word, no password) */
            memcpy(q, "NO-------", 9);
        one = redact(&r, line, full, &ol);
        int hit = ol != full || memcmp(one, line, ol);
        free(line);
        if (hit) {
            if (n < 6 && w < sizeof at)
                w += (size_t)snprintf(at + w, sizeof at - w, "%s%zu", n ? ", " : "", no);
            n++;
        }
        free(one);
        p += full;
    }
    redactor_free(&r);
    if (n)
        printf("Look before you send it: line%s %s%s may hold a password, a key or a token\n", n == 1 ? "" : "s", at,
               n > 6 ? " and more" : "");
}

/* --- the command ----------------------------------------------------------- */

static char *put(char *text, const char *name, const char *title, Buf *body, int always)
{
    char full[60];
    snprintf(full, sizeof full, "report-%s", name);
    char *had = hosts_get_part(text, full), *out = text;
    if (body->len || always) {
        buf_add(body, "", 0);
        out = hosts_put_part(text, full, title, body->s);
        free(text);
    } else if (had) {                       /* nothing to say: only its marks, for next time */
        char *p = strstr(text, had);
        memmove(p + 1, p + strlen(had), strlen(p + strlen(had)) + 1);
        *p = '\n';
    }
    free(had);
    buf_free(body);
    return out;
}

static char *new_report(const Ctx *c, const char *day)
{
    char name[300] = "";
    if (c->set->engagement[0]) {
        snprintf(name, sizeof name, ": %.200s", c->set->engagement);
    }
    Buf b = {0};
    buf_adds(&b, "---\ndate: ");
    buf_add(&b, day, 10);
    buf_adds(&b, "\ntags: [report]\n---\n# Security report");
    buf_adds(&b, name);
    buf_adds(&b, "\n\n## In short\n\n"
                 "<!-- For whoever reads only this: what was looked at, how it stands, what to do first. -->\n\n"
                 "<!-- cnotes:report-summary -->\n<!-- /cnotes:report-summary -->\n\n"
                 "<!-- cnotes:report-scope -->\n<!-- /cnotes:report-scope -->\n\n"
                 "## How it was done\n\n"
                 "<!-- From when to when, from where and with what, and what was not looked at. -->\n\n"
                 "<!-- cnotes:report-findings -->\n<!-- /cnotes:report-findings -->\n\n"
                 "<!-- cnotes:report-hosts -->\n<!-- /cnotes:report-hosts -->\n\n"
                 "<!-- cnotes:report-evidence -->\n<!-- /cnotes:report-evidence -->\n");
    return buf_take(&b);
}

/* Is there nothing under "## heading" but a comment? */
static int unwritten(const char *text, const char *heading)
{
    Buf b = {0};
    char h[80];
    fd_body(text, 0, 0, &b);
    snprintf(h, sizeof h, "## %s\n", heading);
    int in_note = strstr(text, h) != NULL, in_body = b.s && strstr(b.s, h);
    buf_free(&b);
    return in_note && !in_body;
}

int finding_report(const Ctx *c, const Vault *v, int argc, char **argv)
{
    const char *name = NULL, *html = NULL, *docx = NULL;
    for (int i = 0; i < argc; i++) {
        if ((!strcmp(argv[i], "--html") || !strcmp(argv[i], "--docx")) && i + 1 < argc && argv[i + 1][0]) {
            *(argv[i][2] == 'h' ? &html : &docx) = argv[i + 1];
            i++;
        } else if (argv[i][0] == '-' || !argv[i][0] || name) {
            fprintf(stderr, "usage: cnotes finding report [NOTE] [--html FILE] [--docx FILE]\n"
                            "  a note with all of them (report, unless NOTE), its own parts written again each time;\n"
                            "  --html FILE: one page with everything in it; --docx FILE: a Word document (pandoc)\n");
            return 2;
        } else {
            name = argv[i];
        }
    }
    FdList l;
    fdl_load(v, &l);
    if (!l.len) {
        fprintf(stderr, "cnotes: no findings to report (cnotes finding collect, or cnotes finding new TITLE)\n");
        fdl_free(&l);
        return 1;
    }
    char now[20], rel[700], err[300] = "";
    time_t t = cn_now();
    struct tm tmv;
    strftime(now, sizeof now, "%Y-%m-%d %H:%M", localtime_r(&t, &tmv));
    snprintf(rel, sizeof rel, "%s", name ? name : "report");
    size_t rl = strlen(rel);
    if (rl > 3 && !strcmp(rel + rl - 3, ".md"))
        rel[rl - 3] = '\0';
    long at = vault_find_rel(v, rel);
    if (at < 0 && name && !strchr(rel, '/'))
        at = vault_resolve(v, rel);
    if (at >= 0 && !strstr(v->notes[at].text, "<!-- cnotes:report-")) {
        fprintf(stderr, "cnotes: %s is a note of another kind: give the report a name of its own (cnotes finding report "
                        "NAME)\n", v->notes[at].rel);
        fdl_free(&l);
        return 1;
    }
    if (at >= 0)
        snprintf(rel, sizeof rel, "%s", v->notes[at].rel);
    char *text = at >= 0 ? xstrdup(v->notes[at].text) : new_report(c, now), said[200];
    Buf b = {0};
    size_t files = 0;
    summary(&l, now, &b, said, sizeof said);
    text = put(text, "summary", "Summary", &b, 1);
    scope(v, &b);
    text = put(text, "scope", "Scope", &b, 0);
    findings(v, &l, &b);
    text = put(text, "findings", "Findings", &b, 1);
    hosts(c, v, &l, &b);
    text = put(text, "hosts", "Hosts", &b, 0);
    evidence(c->root, c->set->evidence_folder[0] ? c->set->evidence_folder : "evidence", 6, &files, &b);
    text = put(text, "evidence", "Evidence files", &b, 0);
    int rc = 0;
    if (at < 0) {
        rc = ops_create_note(c->root, rel, text, err, sizeof err);
        if (rc)
            fprintf(stderr, "cnotes: %s\n", err);
    } else {
        char *path = ops_note_path(c->root, rel);
        rc = write_file_atomic(path, text, strlen(text));
        if (rc)
            fprintf(stderr, "cnotes: cannot write %s: %s\n", path, strerror(errno));
        free(path);
    }
    if (!rc) {
        printf("%s: %s\n", rel, said);
        warn_secrets(c, text);
        int a = unwritten(text, "In short"), d = unwritten(text, "How it was done");
        if (a || d)
            printf("Yours to write in it, and left out until then: %s%s%s\n", a ? "In short" : "", a && d ? ", " : "",
                   d ? "How it was done" : "");
    }
    if (!rc && (html || docx)) {
        const char *body = text;            /* (as it is now) */
        if (!strncmp(text, "---\n", 4)) {
            const char *e = strstr(text + 3, "\n---\n");
            body = e ? e + 5 : text;
        }
        const char *h = body + strspn(body, "\n");
        char title[400];
        if (!strncmp(h, "# ", 2))
            snprintf(title, sizeof title, "%.*s", (int)(strcspn(h + 2, "\n") > 390 ? 390 : strcspn(h + 2, "\n")), h + 2);
        else
            snprintf(title, sizeof title, "%.390s", rel);
        Buf only = {0}, whole = {0}, word = {0};
        fd_body(h, 0, 0, &only);
        buf_add(&only, "", 0);
        if (html)
            page(v, &l, title, only.s, 0, &whole);
        if (docx)
            page(v, &l, title, only.s, 1, &word);
        if (html && write_file_atomic(html, whole.s, whole.len) != 0) {
            fprintf(stderr, "cnotes: cannot write %s: %s\n", html, strerror(errno));
            rc = 1;
        } else if (html) {
            printf("wrote %s\n", html);
        }
        if (docx && word_document(c->root, &word, docx) != 0)
            rc = 1;
        else if (docx)
            printf("wrote %s\n", docx);
        buf_free(&only);
        buf_free(&whole);
        buf_free(&word);
    }
    free(text);
    fdl_free(&l);
    return rc ? 1 : 0;
}

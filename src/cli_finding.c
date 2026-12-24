/*
 * Findings: what is wrong, how bad it is, where, and what to do about it.
 *
 * cnotes findings [HOST] [--all] [--json | --csv | --xlsx FILE]
 * cnotes finding collect [HOST...] [--dry-run]
 * cnotes finding new TITLE [--severity LEVEL] [--cvss VECTOR] [--at HOST[:PORT]]...
 * cnotes finding at ID HOST[:PORT] [WORDS...]
 * cnotes finding rate ID LEVEL|VECTOR
 * cnotes finding fixed|open ID [HOST] [--why TEXT]
 * cnotes finding accept|false ID [HOST] --why TEXT
 * cnotes finding merge FROM INTO
 * cnotes finding ID
 * cnotes finding report [NOTE] [--html FILE] [--docx FILE]    (cli_findreport.c)
 * cnotes cvss VECTOR
 *
 * collect reads what is there already: the parts harden, nmap and patches
 * keep for a host, the newest ir and drift of its note, and every scanner's
 * file in the evidence folder. It runs nothing and asks no machine. Each
 * finding is a note in findings/ (findings.h).
 */
#define _XOPEN_SOURCE 700
#include "cli_finding.h"
#include "cvss.h"
#include "evidence.h"
#include "findtools.h"
#include "hosts.h"
#include "json.h"
#include "meta.h"
#include "ops.h"
#include "printout.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void usage(void)
{
    fputs("usage: cnotes findings [HOST] [--all] [--json | --csv | --xlsx FILE]\n"
          "       cnotes finding collect [HOST...] [--dry-run]\n"
          "       cnotes finding new TITLE [--severity LEVEL] [--cvss VECTOR] [--at HOST[:PORT]]...\n"
          "       cnotes finding at ID HOST[:PORT] [WORDS]\n"
          "       cnotes finding rate ID critical|high|medium|low|info|VECTOR\n"
          "       cnotes finding fixed|open ID [HOST] [--why TEXT]\n"
          "       cnotes finding accept|false ID [HOST] --why TEXT\n"
          "       cnotes finding merge ID INTO-ID\n"
          "       cnotes finding ID\n"
          "       cnotes finding report [NOTE] [--html FILE] [--docx FILE]\n", stderr);
}

static void now_text(char out[20])
{
    time_t t = cn_now();
    struct tm tmv;
    strftime(out, 20, "%Y-%m-%d %H:%M", localtime_r(&t, &tmv));
}

void fd_count(char *out, size_t n, size_t k, const char *one)
{
    snprintf(out, n, "%zu %s%s", k, one, k == 1 ? "" : "s");
}

/* --- the ones there are ---------------------------------------------------- */

static int list_cmp(const void *a, const void *b)
{
    return fd_cmp(a, b);
}

void fdl_load(const Vault *v, FdList *out)
{
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < v->count; i++) {
        if (!fd_is(&v->notes[i]))
            continue;
        if (out->len == out->cap) {
            out->cap = out->cap ? out->cap * 2 : 32;
            out->items = xrealloc(out->items, out->cap * sizeof *out->items);
        }
        fd_read(&v->notes[i], &out->items[out->len]);
        out->items[out->len++].note = i;
    }
    if (out->len)
        qsort(out->items, out->len, sizeof *out->items, list_cmp);
}

void fdl_free(FdList *l)
{
    for (size_t i = 0; i < l->len; i++)
        fd_free(&l->items[i]);
    free(l->items);
    memset(l, 0, sizeof *l);
}

size_t findings_count(const Vault *v, size_t *open)
{
    FdList l;
    fdl_load(v, &l);
    size_t n = l.len;
    *open = 0;
    for (size_t i = 0; i < l.len; i++)
        *open += l.items[i].state == FD_OPEN;
    fdl_free(&l);
    return n;
}

/* The one `word` names: its number, or its note. NULL, said. */
static Finding *pick(const Vault *v, FdList *l, const char *word)
{
    long num = fd_number(word);
    Finding *f = NULL;
    for (size_t i = 0; i < l->len; i++)
        if (num >= 0 && l->items[i].id[0] && fd_number(l->items[i].id) == num) {
            if (f) {
                fprintf(stderr, "cnotes: two notes are %s: %s and %s. Give one another number (its line finding:)\n",
                        f->id, v->notes[f->note].rel, v->notes[l->items[i].note].rel);
                return NULL;
            }
            f = &l->items[i];
        }
    long n = f ? -1 : vault_resolve(v, word);
    for (size_t i = 0; n >= 0 && i < l->len && !f; i++)
        if (l->items[i].note == (size_t)n)
            f = &l->items[i];
    if (!f)
        fprintf(stderr, "cnotes: no finding %s (cnotes findings --all lists them)\n", word);
    return f;
}

static const char *name_of(const Vault *v, const Finding *f)
{
    return f->id[0] ? f->id : v->notes[f->note].rel;
}

/* `text` in place of the finding's note. 0, or 1 said. */
static int put_note(const Ctx *c, const char *rel, const char *text)
{
    char *path = ops_note_path(c->root, rel);
    int rc = write_file_atomic(path, text, strlen(text));
    if (rc != 0)
        fprintf(stderr, "cnotes: cannot write %s: %s\n", path, strerror(errno));
    free(path);
    return rc != 0;
}

/* A number no finding has or had: past the highest there is, the trash's
 * too. */
static long next_number(const Ctx *c, const FdList *l)
{
    long top = 0;
    for (size_t i = 0; i < l->len; i++) {
        long n = l->items[i].id[0] ? fd_number(l->items[i].id) : 0;
        top = n > top ? n : top;
    }
    Buf p = {0};
    buf_adds(&p, c->root);
    buf_adds(&p, "/.trash/" FD_FOLDER);
    DIR *d = opendir(p.s);
    buf_free(&p);
    for (struct dirent *e; d && (e = readdir(d));) {
        char id[16];
        snprintf(id, sizeof id, "%.*s", (int)(strcspn(e->d_name, " .") > 15 ? 0 : strcspn(e->d_name, " .")), e->d_name);
        long n = id[0] == 'F' ? fd_number(id) : 0;
        top = n > top ? n : top;
    }
    if (d)
        closedir(d);
    return top + 1;
}

/* A new finding's note. Its vault path into `rel`. 0, or 1 said. */
static int make_note(const Ctx *c, const FdFound *f, long num, char *rel, size_t n)
{
    char id[24], now[20], err[300];
    snprintf(id, sizeof id, "F-%03ld", num);
    now_text(now);
    char *file = fd_file_name(id, f->title), *text = fd_note(id, f, now);
    snprintf(rel, n, FD_FOLDER "/%s", file);
    free(file);
    int rc = ops_create_note(c->root, rel, text, err, sizeof err);
    free(text);
    if (rc != 0)
        fprintf(stderr, "cnotes: %s\n", err);
    return rc != 0;
}

/* --- hosts ----------------------------------------------------------------- */

typedef struct {
    char *word;             /* an address, a name */
    size_t note;
} HostWord;
typedef struct {
    HostWord *items;
    size_t len, cap;
} HostWords;

static void host_word(HostWords *h, const char *word, size_t note)
{
    if (!word || !*word)
        return;
    if (h->len == h->cap) {
        h->cap = h->cap ? h->cap * 2 : 64;
        h->items = xrealloc(h->items, h->cap * sizeof *h->items);
    }
    h->items[h->len].word = str_fold_key(word);
    h->items[h->len++].note = note;
}

static int host_word_cmp(const void *a, const void *b)
{
    const HostWord *x = a, *y = b;
    int d = strcmp(x->word, y->word);
    return d ? d : x->note < y->note ? -1 : x->note > y->note;
}

/* What each host's note may be called by a scanner. */
static void host_words(const Ctx *c, const Vault *v, HostWords *out)
{
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!hosts_is_session(n, c->set->ssh_folder))
            continue;
        static const char *const P[] = { "host", "dns_name", "ip" };
        for (int k = 0; k < 3; k++) {
            const Property *p = props_get(&n->props, P[k]);
            const char *s = p && p->values.len ? p->values.items[0] : NULL;
            const char *at = s ? strrchr(s, '@') : NULL;
            host_word(out, at ? at + 1 : s, i);
        }
        host_word(out, n->title, i);
        for (size_t k = 0; k < n->aliases.len; k++)
            host_word(out, n->aliases.items[k], i);
    }
    if (out->len)
        qsort(out->items, out->len, sizeof *out->items, host_word_cmp);
}

static void host_words_free(HostWords *h)
{
    for (size_t i = 0; i < h->len; i++)
        free(h->items[i].word);
    free(h->items);
}

static long host_note(const HostWords *h, const char *addr)
{
    HostWord key = { str_fold_key(addr), 0 };
    size_t lo = 0, hi = h->len;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (strcmp(h->items[mid].word, key.word) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    long out = lo < h->len && !strcmp(h->items[lo].word, key.word) ? (long)h->items[lo].note : -1;
    free(key.word);
    return out;
}

/* A place's address as its host's note, if it has one. */
static void to_note(const Vault *v, const HostWords *h, FdPlace *x)
{
    long n = x->link ? -1 : host_note(h, x->host);
    if (n < 0)
        return;
    Buf b = {0};
    ops_link_text(v, (size_t)n, 0, &b);
    x->link = buf_take(&b);
    free(x->host);
    x->host = xstrdup(v->notes[n].title);
}

/* "web01:443", "web01", "https://web01/x", "[::1]:22" or "::1" as a host and
 * where on it. */
static void split_place(const char *in, char *host, size_t hn, char *where, size_t wn)
{
    const char *url = strstr(in, "://");
    where[0] = '\0';
    if (url) {
        const char *h = url + 3;
        size_t l = strcspn(h, "/?#");
        for (size_t i = 0; i < l; i++)
            if (h[i] == '@') {
                h += i + 1;
                l = strcspn(h, "/?#");
                i = 0;
            }
        snprintf(host, hn, "%.*s", *h == '[' ? (int)strcspn(h + 1, "]") : (int)(strcspn(h, ":") < l ? strcspn(h, ":") : l),
                 *h == '[' ? h + 1 : h);
        snprintf(where, wn, "%.*s://%s", (int)(url - in), in, h);
        return;
    }
    const char *colon = strrchr(in, ':'), *b = *in == '[' ? strchr(in, ']') : NULL;
    if (b) {
        snprintf(host, hn, "%.*s", (int)(b - in - 1), in + 1);
        snprintf(where, wn, "%s", b[1] == ':' ? b + 2 : "");
    } else if (colon && colon == strchr(in, ':')) {
        snprintf(host, hn, "%.*s", (int)(colon - in), in);
        snprintf(where, wn, "%s", colon + 1);
    } else {
        snprintf(host, hn, "%s", in);
    }
}

/* --- the list -------------------------------------------------------------- */

typedef struct {
    int all, json, csv, dry;
    const char *xlsx;
    const char *host;
} ListOpts;

static int on_host(const Finding *f, const char *host)
{
    for (size_t i = 0; i < f->places.len; i++)
        if (str_ieq(f->places.items[i].host, host))
            return 1;
    return 0;
}

static int shown(const Finding *f, const ListOpts *o)
{
    return (o->all || f->state == FD_OPEN) && (!o->host || on_host(f, o->host));
}

static void jstr(const char *key, const char *s, int first)
{
    printf("%s\"%s\":", first ? "" : ",", key);
    json_put_str(stdout, s);
}

static void list_json(const Vault *v, const FdList *l, const ListOpts *o)
{
    int k = 0;
    putchar('[');
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        char score[12] = "";
        if (!shown(f, o))
            continue;
        if (f->score >= 0)
            cvss_text(f->score, score, sizeof score);
        printf("%s{", k++ ? "," : "");
        jstr("id", f->id, 1);
        jstr("title", f->title, 0);
        jstr("severity", fd_level(f->level), 0);
        printf(",\"score\":%s", score[0] ? score : "null");
        jstr("cvss", f->cvss, 0);
        jstr("status", fd_state(f->state), 0);
        jstr("tool", f->tool, 0);
        jstr("found", f->found, 0);
        jstr("note", v->notes[f->note].rel, 0);
        printf(",\"keys\":[");
        for (size_t j = 0; j < f->keys.len; j++) {
            fputs(j ? "," : "", stdout);
            json_put_str(stdout, f->keys.items[j]);
        }
        printf("],\"places\":[");
        for (size_t j = 0; j < f->places.len; j++) {
            const FdPlace *x = &f->places.items[j];
            fputs(j ? ",{" : "{", stdout);
            jstr("host", x->host, 1);
            jstr("where", x->where, 0);
            jstr("state", fd_state(x->state), 0);
            jstr("since", x->since, 0);
            jstr("seen", x->seen, 0);
            jstr("what", x->what, 0);
            putchar('}');
        }
        printf("]}");
    }
    printf("]\n");
}

/* One row for each place, for a spreadsheet: each cell quoted, and none a
 * formula (a leading = + - @ gets a ' before it). */
static void csv_cell(const char *s, int first)
{
    if (!first)
        putchar(',');
    putchar('"');
    if (strchr("=+-@", *s) && *s)
        putchar('\'');
    for (; *s; s++) {
        if (*s == '"')
            putchar('"');
        putchar(*s);
    }
    putchar('"');
}

/* The rows as --csv prints them, or (flat JSON) as --xlsx takes them. */
static void list_rows(const Vault *v, const FdList *l, const ListOpts *o, int json)
{
    static const char *const COLS[] = { "id", "severity", "score", "title", "status", "host", "where", "state", "seen",
                                        "what", "cvss", "tool", "found", "note" };
    enum { NCOLS = sizeof COLS / sizeof COLS[0] };
    int rows = 0;
    if (json)
        putchar('[');
    else
        for (int k = 0; k < NCOLS; k++)
            printf("%s%s", k ? "," : "", COLS[k]);
    if (!json)
        putchar('\n');
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        char score[12] = "";
        if (!shown(f, o))
            continue;
        if (f->score >= 0)
            cvss_text(f->score, score, sizeof score);
        for (size_t j = 0; j < (f->places.len ? f->places.len : 1); j++) {
            const FdPlace *x = f->places.len ? &f->places.items[j] : NULL;
            const char *val[NCOLS] = { f->id, fd_level(f->level), score, f->title, fd_state(f->state), x ? x->host : "",
                x ? x->where : "", x ? fd_state(x->state) : "", x ? x->seen : "", x ? x->what : "", f->cvss, f->tool,
                f->found, v->notes[f->note].rel };
            if (json)
                fputs(rows++ ? ",{" : "{", stdout);
            for (int k = 0; k < NCOLS; k++) {
                if (json && k == 2 && score[0])
                    printf(",\"score\":%s", score);
                else if (json)
                    jstr(COLS[k], val[k], !k);
                else
                    csv_cell(val[k], !k);
            }
            putchar(json ? '}' : '\n');
        }
    }
    if (json)
        printf("]\n");
}

static const ListOpts *g_opts;              /* (xlsx_command's function takes none) */

static int rows_for_xlsx(const Ctx *c, const Vault *v)
{
    (void)c;
    FdList l;
    fdl_load(v, &l);
    list_rows(v, &l, g_opts, 1);
    fdl_free(&l);
    return 0;
}

static size_t hosts_of(const Finding *f, int open_only, char *first, size_t n)
{
    size_t k = 0;
    first[0] = '\0';
    for (size_t i = 0; i < f->places.len; i++) {
        const FdPlace *x = &f->places.items[i];
        if (open_only && x->state != FD_OPEN)
            continue;
        size_t j = 0;
        while (j < i && !(str_ieq(f->places.items[j].host, x->host) &&
                          (!open_only || f->places.items[j].state == FD_OPEN)))
            j++;
        if (j == i && !k++)
            snprintf(first, n, "%s", x->host);
    }
    return k;
}

static void list_text(const Vault *v, const FdList *l, const ListOpts *o)
{
    size_t n[FD_LEVELS] = { 0 }, open = 0, others = 0;
    int idw = 5;
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        int w = (int)strlen(f->id[0] ? f->id : "-");
        idw = shown(f, o) && w > idw ? w : idw;
        if (o->host && !on_host(f, o->host))
            continue;
        if (f->state == FD_OPEN)
            n[f->level]++, open++;
        else
            others++;
    }
    for (size_t i = 0; i < l->len; i++) {
        const Finding *f = &l->items[i];
        char score[12] = "", first[80], where[100], state[40] = "";
        if (!shown(f, o))
            continue;
        if (f->score >= 0)
            cvss_text(f->score, score, sizeof score);
        size_t h = hosts_of(f, f->state == FD_OPEN, first, sizeof first);
        if (h > 1)
            snprintf(where, sizeof where, "%zu hosts", h);
        else
            snprintf(where, sizeof where, "%.60s", h ? first : "-");
        if (o->all)
            snprintf(state, sizeof state, "%-15s", fd_state(f->state));
        printf("%-*s  %-9s %4s  %s%-16s %s\n", idw, f->id[0] ? f->id : "-", fd_level(f->level), score, state, where,
               f->title);
    }
    if (!l->len) {
        printf("No findings yet. `cnotes finding collect` makes them from what harden, patches, ir, drift, nmap and the\n"
               "scanners' files say; `cnotes finding new TITLE` is one of your own.\n");
        return;
    }
    if (!open) {
        printf("%sNothing open", o->all && others ? "\n" : "");
    } else {
        printf("\n%zu open:", open);
        for (int k = 0, any = 0; k < FD_LEVELS; k++)
            if (n[k])
                printf("%s %zu %s", any++ ? "," : "", n[k], fd_level(k));
    }
    if (others && !o->all)
        printf("%s%zu fixed, accepted or false (--all)", open ? ". " : "; ", others);
    printf("\n");
    if (n[FD_UNRATED])
        printf("Not rated is for you to say: cnotes finding rate ID high (or a CVSS vector)\n");
    (void)v;
}

int cmd_findings(const Ctx *c, const Vault *v)
{
    ListOpts o = { c->all, c->json, c->csv, 0, c->xlsx, NULL };
    for (int i = 0; i < c->argc; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "--all"))
            o.all = 1;
        else if (!strcmp(a, "--json"))
            o.json = 1;
        else if (!strcmp(a, "--csv"))
            o.csv = 1;
        else if (!strcmp(a, "--xlsx") && i + 1 < c->argc && c->argv[i + 1][0])
            o.xlsx = c->argv[++i];
        else if (a[0] == '-' || !a[0] || o.host) {
            usage();
            return 2;
        } else {
            o.host = a;
        }
    }
    if (o.xlsx) {
        Ctx cc = *c;
        cc.xlsx = o.xlsx;
        cc.json = 1;
        g_opts = &o;
        return xlsx_command(&cc, v, "findings", rows_for_xlsx);
    }
    FdList l;
    fdl_load(v, &l);
    if (o.host) {                           /* a host by its address, too */
        HostWords h;
        host_words(c, v, &h);
        long n = host_note(&h, o.host);
        if (n >= 0)
            o.host = v->notes[n].title;
        host_words_free(&h);
    }
    if (o.json)
        list_json(v, &l, &o);
    else if (o.csv)
        list_rows(v, &l, &o, 0);
    else
        list_text(v, &l, &o);
    fdl_free(&l);
    return 0;
}

/* --- collect --------------------------------------------------------------- */

/* The scanner's files under evidence/TOOL, sorted, vault-relative; one
 * folder down too. */
static void evidence_files(const char *root, const char *dir, int deeper, StrVec *out)
{
    Buf p = {0};
    buf_adds(&p, root);
    buf_adds(&p, "/");
    buf_adds(&p, dir);
    DIR *d = opendir(p.s);
    for (struct dirent *e; d && (e = readdir(d));) {
        if (e->d_name[0] == '.')
            continue;
        Buf f = {0}, r = {0};
        buf_adds(&f, p.s);
        buf_adds(&f, "/");
        buf_adds(&f, e->d_name);
        buf_adds(&r, dir);
        buf_adds(&r, "/");
        buf_adds(&r, e->d_name);
        struct stat st;
        int there = lstat(f.s, &st) == 0;   /* (a link leads out of the vault, maybe) */
        if (there && S_ISDIR(st.st_mode) && deeper)
            evidence_files(root, r.s, deeper - 1, out);
        else if (there && S_ISREG(st.st_mode))
            sv_push(out, xstrdup(r.s));
        buf_free(&f);
        buf_free(&r);
    }
    if (d)
        closedir(d);
    buf_free(&p);
}

static int by_natural(const void *a, const void *b)
{
    return fd_natural(*(char *const *)a, *(char *const *)b);
}

static int ends(const char *s, const char *with)
{
    size_t n = strlen(s), k = strlen(with);
    return n > k && str_ieq(s + n - k, with);
}

/* Every file of every scanner. How many could be read. */
static int read_scans(const Ctx *c, FdFounds *out, int quiet)
{
    static const char *const T[] = { "nmap", "nuclei", "nessus", "burp", "nikto", "testssl" };
    int read = 0;
    for (size_t t = 0; t < sizeof T / sizeof T[0]; t++) {
        char dir[600];
        StrVec files = {0};
        ev_dir(c->set, T[t], dir, sizeof dir);
        evidence_files(c->root, dir, 1, &files);
        if (files.len)
            qsort(files.items, files.len, sizeof *files.items, by_natural);
        for (size_t i = 0; i < files.len; i++) {
            if (!strcmp(T[t], "nmap") && !ends(files.items[i], ".xml"))
                continue;                   /* (its other two forms say the same) */
            char *path = NULL, sha[65] = "", when[20];
            Buf p = {0};
            buf_adds(&p, c->root);
            buf_adds(&p, "/");
            buf_adds(&p, files.items[i]);
            path = buf_take(&p);
            struct stat st;
            size_t len = 0;
            char *text = stat(path, &st) == 0 ? read_file_len(path, &len) : NULL;
            if (!text || ev_sha256_file(path, sha) != 0) {
                fprintf(stderr, "cnotes: cannot read %s\n", path);
                free(text);
                free(path);
                continue;
            }
            free(path);
            struct tm tmv;
            strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&st.st_mtime, &tmv));
            Buf line = {0};
            char *code = fd_code(files.items[i], 500);
            buf_adds(&line, code);
            buf_adds(&line, ", SHA-256 `");
            buf_adds(&line, sha);
            buf_adds(&line, "`");
            free(code);
            int n = fd_from_scan(T[t], text, len, when, line.s, out);
            buf_free(&line);
            free(text);
            if (n < 0) {
                fprintf(stderr, "cnotes: %s is not a file of %s's that cnotes reads: left out\n", files.items[i], T[t]);
                continue;
            }
            read++;
            if (!quiet && (n || strcmp(T[t], "nmap")))
                printf("read %s: %d\n", files.items[i], n);
        }
        sv_free(&files);
    }
    return read;
}

/* What cnotes's own checks keep for the hosts. */
static void read_hosts(const Ctx *c, const Vault *v, const IdxVec *only, FdFounds *out, int quiet)
{
    const char *folder = c->set->ssh_folder;
    int n[4] = { 0 };
    for (size_t i = 0; i < v->count; i++) {
        const Note *note = &v->notes[i];
        if (!hosts_is_session(note, folder))
            continue;
        size_t k = 0;
        while (only && k < only->len && only->items[k] != i)
            k++;
        if (only && k == only->len)
            continue;
        Buf link = {0};
        ops_link_text(v, i, 0, &link);
        FdHost h = { note->title, link.s };
        char *part = hosts_get_part(note->text, "harden");
        if (part) {
            fd_from_harden(part, &h, out);
            n[0]++;
        }
        free(part);
        const char *b = strstr(note->text, "<!-- cnotes:nmap:"), *e = b ? strstr(b, "<!-- /cnotes:nmap -->") : NULL;
        if (e) {
            part = xstrndup(b, (size_t)(e - b));
            fd_from_services(part, &h, out);
            free(part);
            n[2]++;
        }
        Buf p = {0};                        /* HOSTS/patches/LAB/WEB01.txt */
        buf_adds(&p, c->root);
        buf_adds(&p, "/");
        buf_adds(&p, folder);
        buf_adds(&p, folder[0] ? "/patches/" : "patches/");
        buf_adds(&p, folder[0] ? note->rel + strlen(folder) + 1 : note->rel);
        buf_adds(&p, ".txt");
        char *kept = read_file(p.s);
        Patches pt;
        if (kept && pt_read(kept, &pt) == 0) {
            fd_from_patches(&pt, &h, out);
            pt_free(&pt);
            n[1]++;
        }
        free(kept);
        buf_free(&p);
        size_t before = out->len;
        fd_from_looks(note->text, &h, out);
        n[3] += out->len > before;
        buf_free(&link);
    }
    static const char *const W[] = { "harden", "patches", "nmap", "ir or drift" };
    for (int k = 0, any = 0; k < 4 && !quiet; k++) {
        if (n[k])
            printf("%s%s on %d host%s", any++ ? ", " : "read ", W[k], n[k], n[k] == 1 ? "" : "s");
        if (k == 3 && any)
            printf("\n");
    }
}

static int found_cmp(const void *a, const void *b)
{
    const FdFound *x = *(const FdFound *const *)a, *y = *(const FdFound *const *)b;
    if (x->level != y->level)
        return x->level - y->level;
    if (x->places.len != y->places.len)
        return x->places.len > y->places.len ? -1 : 1;
    int d = fd_natural(x->title, y->title);
    return d ? d : strcmp(x->key, y->key);
}

static int collect(const Ctx *c, const Vault *v, int argc, char **argv)
{
    int dry = c->dry, quiet = 0;
    IdxVec only = {0};
    HostWords hw;
    host_words(c, v, &hw);
    int rc = 0;
    for (int i = 0; i < argc && !rc; i++) {
        long n = -1;
        if (!strcmp(argv[i], "--dry-run")) {
            dry = 1;
        } else if (!strcmp(argv[i], "--quiet")) {
            quiet = 1;
        } else if (!strcmp(argv[i], "all")) {
            continue;
        } else if (argv[i][0] == '-') {
            usage();
            rc = 2;
        } else if ((n = host_note(&hw, argv[i])) < 0) {
            fprintf(stderr, "cnotes: no host's note for %s\n", argv[i]);
            rc = 2;
        } else {
            iv_push(&only, (size_t)n);
        }
    }
    if (rc) {
        host_words_free(&hw);
        iv_free(&only);
        return rc;
    }
    FdFounds f = {0};
    read_hosts(c, v, only.len ? &only : NULL, &f, quiet);
    read_scans(c, &f, quiet);
    FdList l;
    fdl_load(v, &l);
    long next = next_number(c, &l);
    const FdFound **by = xmalloc((f.len + 1) * sizeof *by);
    for (size_t i = 0; i < f.len; i++) {
        FdPlaces *p = &f.items[i].places;
        size_t k = 0;
        for (size_t j = 0; j < p->len; j++) {       /* addresses to notes; other hosts out */
            to_note(v, &hw, &p->items[j]);
            size_t m = 0;
            while (m < only.len && !str_ieq(v->notes[only.items[m]].title, p->items[j].host))
                m++;
            if (only.len && m == only.len) {
                FdPlaces one = { xmalloc(sizeof *one.items), 1, 1 };
                one.items[0] = p->items[j];
                fd_places_free(&one);
            } else {
                p->items[k++] = p->items[j];
            }
        }
        p->len = k;
        fd_places_unique(p, fd_key_whole(f.items[i].key));
        by[i] = &f.items[i];
    }
    qsort(by, f.len, sizeof *by, found_cmp);
    char **text = xmalloc((l.len + 1) * sizeof *text);      /* as they are by now: two tools may */
    memset(text, 0, (l.len + 1) * sizeof *text);            /* have found one thing (merge) */
    int made = 0, changed = 0, same = 0, failed = 0, unrated = 0;
    for (size_t i = 0; i < f.len; i++) {
        const FdFound *x = by[i];
        Finding *was = NULL;
        for (size_t k = 0; k < l.len && !was; k++)
            if (sv_has_i(&l.items[k].keys, x->key))
                was = &l.items[k];
        if (!was) {
            char rel[700] = "", hosts[40];
            size_t open = 0;
            for (size_t k = 0; k < x->places.len; k++)
                open += x->places.items[k].state == FD_OPEN;
            if (!open)
                continue;
            if (!dry && make_note(c, x, next, rel, sizeof rel) != 0) {
                failed++;
                continue;
            }
            unrated += x->level == FD_UNRATED;
            fd_count(hosts, sizeof hosts, open, "place");
            if (!quiet)
                printf("  %s F-%03ld  %-9s %s (%s)\n", dry ? "would make" : "new", next, fd_level(x->level), x->title, hosts);
            next++;
            made++;
            continue;
        }
        for (size_t k = 0; k < was->places.len; k++)    /* (an address may have a note by now) */
            to_note(v, &hw, &was->places.items[k]);
        FdChange ch;
        char **mine = &text[was - l.items];
        const char *had = *mine ? *mine : v->notes[was->note].text;
        char *now = fd_merge(had, was, x, &ch);
        if (!strcmp(now, had)) {
            same++;
        } else if (!dry && put_note(c, v->notes[was->note].rel, now) != 0) {
            failed++;
        } else {
            changed++;
            char what[120] = "";
            size_t w = 0;
            if (ch.added)
                w += (size_t)snprintf(what + w, sizeof what - w, "%d new", ch.added);
            if (ch.fixed)
                w += (size_t)snprintf(what + w, sizeof what - w, "%s%d %s", w ? ", " : "", ch.fixed,
                                      fd_key_whole(x->key) ? "no longer there" : "fixed");
            if (ch.back)
                snprintf(what + w, sizeof what - w, "%s%d back", w ? ", " : "", ch.back);
            if (!quiet && what[0])
                printf("  %s %s  %-9s %s (%s)\n", dry ? "would change" : "changed", name_of(v, was), fd_level(was->level),
                       was->title, what);
            Note n = v->notes[was->note];   /* read again, as it is now */
            memset(&n.tags, 0, sizeof n.tags);
            memset(&n.aliases, 0, sizeof n.aliases);
            memset(&n.props, 0, sizeof n.props);
            n.text = now;
            meta_parse(&n);
            size_t at = was->note;
            fd_free(was);
            fd_read(&n, was);
            was->note = at;
            sv_free(&n.tags);
            sv_free(&n.aliases);
            props_free(&n.props);
            free(*mine);
            *mine = now;
            now = NULL;
        }
        free(now);
    }
    if (!f.len && !made)
        printf("Nothing to collect from yet: run cnotes harden, patches, ir, drift or nmap on a host, or bring in a\n"
               "scanner's file with cnotes import.\n");
    else
        printf("%d new, %d changed, %d the same%s\n", made, changed, same, dry ? " (nothing written)" : "");
    if (unrated && !dry && !quiet)
        printf("%d not rated, since the tool does not say how bad: cnotes finding rate ID high (or a CVSS vector)\n",
               unrated);
    for (size_t i = 0; i < l.len; i++)
        free(text[i]);
    free(text);
    free(by);
    fdl_free(&l);
    fd_founds_free(&f);
    host_words_free(&hw);
    iv_free(&only);
    return failed ? 1 : 0;
}

/* --- one finding ----------------------------------------------------------- */

/* A level or a vector into both. 0, or -1 said. */
static int rating(const char *s, int *level, char *vector, size_t n)
{
    CvssScore sc;
    char err[200];
    int l = fd_level_parse(s);
    vector[0] = '\0';
    if (l >= 0) {
        *level = l;
        return 0;
    }
    if (!strchr(s, '/')) {
        fprintf(stderr, "cnotes: %s is no severity (critical, high, medium, low, info) and no CVSS vector\n", s);
        return -1;
    }
    if (strlen(s) >= n || cvss_score(s, &sc, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: not a CVSS vector: %s (cnotes cvss lists the metrics)\n", strlen(s) >= n ? "too long" : err);
        return -1;
    }
    if (str_istarts(s, "CVSS:", NULL))
        snprintf(vector, n, "%s", s);
    else
        snprintf(vector, n, "CVSS:%d.%d/%.200s", sc.version / 10, sc.version % 10, s);
    for (char *p = vector; *p && strncmp(vector, "CVSS:4", 6); p++)
        *p = (char)toupper((unsigned char)*p);
    *level = fd_level_parse(cvss_severity(sc.score));
    return 0;
}

static int finding_new(const Ctx *c, const Vault *v, int argc, char **argv)
{
    FdFounds all = {0};
    Buf title = {0};
    int level = FD_UNRATED, by_vector = FD_UNRATED, bad = 0, any = 0;
    char vector[240] = "";
    StrVec at = {0};
    for (int i = 0; i < argc && !bad; i++) {
        const char *a = argv[i], *val = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--severity") || !strcmp(a, "--cvss")) {
            char none[240];
            int l = FD_UNRATED;
            if (!val || rating(val, &l, a[2] == 'c' ? vector : none, sizeof vector) != 0 || (a[2] == 'c' && !vector[0])) {
                if (!val || (a[2] == 'c' && !vector[0] && strchr(val, '/') == NULL))
                    fprintf(stderr, "cnotes: %s needs %s\n", a, a[2] == 'c' ? "a vector (CVSS:3.1/AV:N/...)" : "a level");
                bad = 1;
            } else if (a[2] == 'c') {
                by_vector = l;
            } else {
                level = l;
                any = 1;
            }
            i++;
        } else if (!strcmp(a, "--at")) {
            bad = !val || !*val;
            if (!bad)
                sv_push(&at, xstrdup(val));
            i++;
        } else if (a[0] == '-') {
            bad = 1;
        } else {
            buf_adds(&title, title.len ? " " : "");
            buf_adds(&title, a);
        }
    }
    if (bad || !title.len || !title.s[strspn(title.s, " ")]) {
        usage();
        buf_free(&title);
        sv_free(&at);
        return 2;
    }
    FdFound *f = fd_found(&all, "", title.s, any ? level : by_vector, "");
    snprintf(f->cvss, sizeof f->cvss, "%s", vector);
    HostWords hw;
    host_words(c, v, &hw);
    for (size_t i = 0; i < at.len; i++) {
        char host[300], where[600], now[20];
        split_place(at.items[i], host, sizeof host, where, sizeof where);
        now_text(now);
        to_note(v, &hw, fd_place(&f->places, host, where, FD_OPEN, now, ""));
    }
    FdList l;
    fdl_load(v, &l);
    char rel[700];
    int rc = make_note(c, f, next_number(c, &l), rel, sizeof rel);
    if (!rc)
        printf("%s\n", rel);
    fdl_free(&l);
    host_words_free(&hw);
    fd_founds_free(&all);
    buf_free(&title);
    sv_free(&at);
    return rc;
}

static int finding_at(const Ctx *c, const Vault *v, const Finding *f, int argc, char **argv)
{
    char host[300], where[600], now[20];
    split_place(argv[0], host, sizeof host, where, sizeof where);
    Buf words = {0};
    buf_add(&words, "", 0);
    for (int i = 1; i < argc; i++) {
        buf_adds(&words, i > 1 ? " " : "");
        buf_adds(&words, argv[i]);
    }
    now_text(now);
    FdFounds one = {0};
    FdFound *x = fd_found(&one, "", "", f->level, "");
    FdPlace *p = fd_place(&x->places, host, where, FD_OPEN, now, words.s);
    HostWords hw;
    host_words(c, v, &hw);
    to_note(v, &hw, p);
    host_words_free(&hw);
    char *put = NULL;
    int again = 0;
    if (!words.len)                         /* (the words that are there stay) */
        for (size_t i = 0; i < f->places.len; i++)
            if (str_ieq(f->places.items[i].host, p->host) && str_ieq(f->places.items[i].where, where)) {
                free(p->what);
                p->what = xstrdup(f->places.items[i].what);
            }
    Finding open = *f;                      /* accepted or not, this place is open */
    open.state = FD_OPEN;
    open.tool_level = -1;
    FdChange ch;
    put = fd_merge(v->notes[f->note].text, &open, x, &ch);
    again = !ch.added;
    int rc = put_note(c, v->notes[f->note].rel, put);
    if (!rc)
        printf("%s: %s%s%s%s\n", name_of(v, f), again ? "still " : "", p->host, where[0] ? " " : "", where);
    free(put);
    buf_free(&words);
    fd_founds_free(&one);
    return rc;
}

static int finding_state(const Ctx *c, const Vault *v, const Finding *f, int state, const char *host, const char *why)
{
    char now[20];
    now_text(now);
    HostWords hw;
    host_words(c, v, &hw);
    long n = host ? host_note(&hw, host) : -1;
    host_words_free(&hw);
    if (n >= 0 && !on_host(f, host))
        host = v->notes[n].title;
    char *text = fd_set_state(v->notes[f->note].text, f, host, state, why, now);
    if (!text) {
        fprintf(stderr, "cnotes: %s is not on %s (its places are the hosts in its table)\n", name_of(v, f), host);
        return 1;
    }
    int rc = put_note(c, v->notes[f->note].rel, text);
    free(text);
    if (!rc)
        printf("%s: %s%s%s\n", name_of(v, f), state == FD_OPEN ? "open again" : fd_state(state), host ? " on " : "",
               host ? host : "");
    return rc;
}

static int finding_rate(const Ctx *c, const Vault *v, const Finding *f, const char *to)
{
    int level;
    char vector[240];
    if (rating(to, &level, vector, sizeof vector) != 0)
        return 2;
    char *text = hosts_set_prop(v->notes[f->note].text, "severity", fd_level(level));
    if (vector[0]) {
        char *with = hosts_set_prop(text, "cvss", vector);
        free(text);
        text = with;
    }
    int rc = put_note(c, v->notes[f->note].rel, text);
    free(text);
    CvssScore sc;
    char err[200], score[12];
    const char *vec = vector[0] ? vector : f->cvss;
    if (!rc && vec[0] && cvss_score(vec, &sc, err, sizeof err) == 0) {
        cvss_text(sc.score, score, sizeof score);
        printf("%s: %s, %s by %s%s\n", name_of(v, f), fd_level(level), score, vec,
               strcmp(cvss_severity(sc.score), fd_level(level)) ? " (which says otherwise: yours counts)" : "");
    } else if (!rc) {
        printf("%s: %s\n", name_of(v, f), fd_level(level));
    }
    return rc;
}

static int finding_merge(const Ctx *c, const Vault *v, const Finding *from, const Finding *into)
{
    if (from == into) {
        fprintf(stderr, "cnotes: that is one finding\n");
        return 2;
    }
    const Note *a = &v->notes[from->note], *b = &v->notes[into->note];
    Buf keys = {0};
    buf_adds(&keys, "[");
    for (int k = 0; k < 2; k++) {
        const StrVec *s = k ? &from->keys : &into->keys;
        for (size_t i = 0; i < s->len; i++) {
            if (k && sv_has_i(&into->keys, s->items[i]))
                continue;
            buf_adds(&keys, keys.len > 1 ? ", " : "");
            buf_adds(&keys, s->items[i]);
        }
    }
    buf_adds(&keys, "]");
    FdPlaces p = {0};
    for (int k = 0; k < 2; k++) {
        const FdPlaces *s = k ? &from->places : &into->places;
        for (size_t i = 0; i < s->len; i++) {
            const FdPlace *x = &s->items[i];
            FdPlace *y = fd_place(&p, x->host, x->where, x->state, x->seen, x->what);
            y->link = x->link ? xstrdup(x->link) : NULL;
            snprintf(y->since, sizeof y->since, "%s", x->since);
        }
    }
    fd_places_unique(&p, 1);
    StrVec files = {0};                     /* the files of the one that goes */
    char *part = hosts_get_part(a->text, FD_PART);
    for (const char *q = part ? strstr(part, "\nFrom:\n") : NULL; q && *q;) {
        size_t l = strcspn(q, "\n");
        if (l > 2 && !strncmp(q, "- ", 2))
            sv_push(&files, xstrndup(q + 2, l - 2));
        q += l + (q[l] == '\n');
    }
    free(part);
    char now[20];
    now_text(now);
    char *t1 = hosts_set_prop(b->text, "keys", keys.s);
    char *t2 = p.len ? fd_put_places(t1, &p, &files, fd_state_of(&p, into->state)) : xstrdup(t1);
    Buf line = {0};
    char *title = fd_words_line(from->title, 200);
    buf_adds(&line, "- ");
    buf_adds(&line, now);
    buf_adds(&line, ", ");
    buf_adds(&line, from->id[0] ? from->id : a->title);
    buf_adds(&line, " (");
    buf_adds(&line, title);
    buf_adds(&line, ") is this one too");
    free(title);
    char *t3 = fd_section_add(t2, "Decided", line.s);
    int rc = put_note(c, b->rel, t3);
    char err[400] = "";
    DeleteReport del;
    if (!rc && ops_delete(v, c->set, from->note, 0, &del, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        rc = 1;
    }
    if (!rc)
        printf("%s is part of %s now; its own note is in the trash, with what you wrote there\n", name_of(v, from),
               name_of(v, into));
    if (!rc && from->level < into->level)
        printf("It was rated %s, %s is %s: cnotes finding rate %s %s if that is what it is\n", fd_level(from->level),
               name_of(v, into), fd_level(into->level), name_of(v, into), fd_level(from->level));
    free(t1);
    free(t2);
    free(t3);
    buf_free(&line);
    buf_free(&keys);
    sv_free(&files);
    fd_places_free(&p);
    return rc;
}

static void show(const Vault *v, const Finding *f)
{
    const Note *n = &v->notes[f->note];
    char score[12] = "", title[500];
    if (f->score >= 0)
        cvss_text(f->score, score, sizeof score);
    snprintf(title, sizeof title, "%s%s%.400s", f->id, f->id[0] ? " " : "", f->title);
    Buf body = {0}, out = {0};
    fd_body(n->text, n->body_off, 0, &body);
    buf_add(&body, "", 0);
    PrintOpts po = { 0 };
    printout(title, body.s, 0, &po, &out);
    printf("%s, %s%s%s%s%s\n%s\n\n", fd_state(f->state), fd_level(f->level), score[0] ? ", " : "", score,
           score[0] ? " by " : "", score[0] ? f->cvss : "", n->rel);
    fputs(out.s ? out.s : "", stdout);
    buf_free(&body);
    buf_free(&out);
}

int cmd_finding(const Ctx *c, const Vault *v)
{
    if (!c->argc)
        return cmd_findings(c, v);
    const char *sub = c->argv[0];
    int argc = c->argc - 1;
    char **argv = c->argv + 1;
    if (!strcmp(sub, "collect"))
        return collect(c, v, argc, argv);
    if (!strcmp(sub, "new"))
        return finding_new(c, v, argc, argv);
    if (!strcmp(sub, "report"))
        return finding_report(c, v, argc, argv);
    if (!strcmp(sub, "list")) {
        Ctx cc = *c;
        cc.argc = argc;
        cc.argv = argv;
        return cmd_findings(&cc, v);
    }
    static const struct { const char *word; int state; } S[] = {
        { "fixed", FD_FIXED }, { "open", FD_OPEN }, { "accept", FD_ACCEPTED }, { "false", FD_FALSE } };
    int state = -1;
    for (size_t k = 0; k < 4; k++)
        if (!strcmp(sub, S[k].word))
            state = S[k].state;
    int at = !strcmp(sub, "at"), rate = !strcmp(sub, "rate"), merge = !strcmp(sub, "merge");
    const char *why = NULL, *words[3] = { NULL };
    int n = 0, bad = 0;
    if (state >= 0) {
        for (int i = 0; i < argc && !bad; i++) {
            if (!strcmp(argv[i], "--why") && i + 1 < argc)
                why = argv[++i];
            else if (argv[i][0] == '-' || n == 2)
                bad = 1;
            else
                words[n++] = argv[i];
        }
        bad |= !n;
        if (!bad && (state == FD_ACCEPTED || state == FD_FALSE) && (!why || !why[strspn(why, " ")])) {
            fprintf(stderr, "cnotes: %s needs --why \"...\": whoever reads the report will ask\n", sub);
            return 2;
        }
    } else if (at || rate || merge) {
        bad = at ? argc < 2 || !argv[1][0] : argc != 2;
        for (n = 0; !bad && n < 2; n++)
            words[n] = argv[n];
    } else if (argc || sub[0] == '-') {
        bad = 1;
    }
    if (bad) {
        usage();
        return 2;
    }
    FdList l;
    fdl_load(v, &l);
    Finding *f = pick(v, &l, state >= 0 || at || rate || merge ? words[0] : sub);
    int rc = f ? 0 : 1;
    if (f && state >= 0) {
        rc = finding_state(c, v, f, state, words[1], why);
    } else if (f && at) {
        rc = finding_at(c, v, f, argc - 1, argv + 1);
    } else if (f && rate) {
        rc = finding_rate(c, v, f, words[1]);
    } else if (f && merge) {
        Finding *into = pick(v, &l, words[1]);
        rc = into ? finding_merge(c, v, f, into) : 1;
    } else if (f) {
        show(v, f);
    }
    fdl_free(&l);
    return rc;
}

/* --- cnotes cvss (no vault) ------------------------------------------------ */

static void metric_help(int version)
{
    printf("CVSS %d.%d, the metrics a vector must have:\n\n", version / 10, version % 10);
    for (const CvssMetric *m = cvss_metrics(version); m->id && m->base; m++) {
        printf("  %-3s %s\n", m->id, m->name);
        for (size_t k = 0; m->values[k]; k++)
            printf("      %s:%c  %s\n", m->id, m->values[k], m->words[k]);
    }
}

int cmd_cvss(int argc, char **argv, int json)
{
    const char *v = NULL;
    int four = 0;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--json"))
            json = 1;
        else if (!strcmp(argv[i], "4") || !strcmp(argv[i], "4.0"))
            four = 1;
        else if (!strcmp(argv[i], "3") || !strcmp(argv[i], "3.1"))
            four = 0;
        else if (argv[i][0] == '-' || v) {
            fprintf(stderr, "usage: cnotes cvss VECTOR [--json]     its score, and what it says in words\n"
                            "       cnotes cvss [3.1 | 4.0]         the metrics and their values\n");
            return 2;
        } else {
            v = argv[i];
        }
    }
    if (!v) {
        metric_help(four ? 40 : 31);
        printf("\n  cnotes cvss %s\n", four ? "CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N"
                                              : "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H");
        if (!four)
            printf("  cnotes cvss 4.0          the metrics of version 4.0\n");
        return 0;
    }
    CvssScore sc;
    char err[200], score[12], base[12];
    if (cvss_score(v, &sc, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s (cnotes cvss%s lists the metrics)\n", err, strstr(v, "4.0") ? " 4.0" : "");
        return 2;
    }
    cvss_text(sc.score, score, sizeof score);
    cvss_text(sc.base, base, sizeof base);
    if (json) {
        printf("{\"version\":\"%d.%d\",\"score\":%s,\"base_score\":%s", sc.version / 10, sc.version % 10, score, base);
        jstr("severity", cvss_severity(sc.score), 0);
        jstr("vector", v, 0);
        printf("}\n");
        return 0;
    }
    printf("%s %s (CVSS %d.%d", score, cvss_severity(sc.score), sc.version / 10, sc.version % 10);
    if (sc.base != sc.score)
        printf(", base score %s", base);
    printf(")\n\n");
    for (const CvssMetric *m = cvss_metrics(sc.version); m->id; m++) {
        char val = cvss_value(v, m->id);
        const char *p = val ? strchr(m->values, val) : NULL;
        const CvssMetric *w = m;            /* MAV's words are AV's, a place on */
        size_t k = p ? (size_t)(p - m->values) : 0;
        if (!p || val == 'X')
            continue;
        if (!m->words[0]) {
            for (w = cvss_metrics(sc.version); w->id && strcmp(w->id, m->id + 1); w++)
                ;
            const char *q = w->id ? strchr(w->values, val) : NULL;
            k = q ? (size_t)(q - w->values) : 0;
            w = q ? w : NULL;
        }
        printf("  %-3s:%c  %s: %s\n", m->id, val, m->name, w && w->words[k] ? w->words[k] : val == 'S' ? "safety" : "");
    }
    return 0;
}

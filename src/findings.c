/*
 * Findings (findings.h): the note's format, what a collection changes in
 * it, and its words for a report.
 */
#define _XOPEN_SOURCE 700
#include "findings.h"

#include "cvss.h"
#include "hosts.h"
#include "props.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- words ----------------------------------------------------------------- */

static const char *const LEVELS[FD_LEVELS] = { "critical", "high", "medium", "low", "info", "not rated" };

const char *fd_level(int level)
{
    return level >= 0 && level < FD_LEVELS ? LEVELS[level] : LEVELS[FD_UNRATED];
}

int fd_level_parse(const char *s)
{
    static const struct { const char *word; int level; } ALSO[] = {
        { "unrated", FD_UNRATED }, { "informational", FD_INFO }, { "information", FD_INFO }, { "none", FD_INFO },
        { "important", FD_HIGH }, { "moderate", FD_MEDIUM }, { "warning", FD_LOW },
    };
    for (int k = 0; k < FD_LEVELS; k++)
        if (str_ieq(s, LEVELS[k]))
            return k;
    for (size_t k = 0; k < sizeof ALSO / sizeof ALSO[0]; k++)
        if (str_ieq(s, ALSO[k].word))
            return ALSO[k].level;
    return -1;
}

static const char *const STATES[FD_STATES] = { "open", "fixed", "accepted", "false positive" };

const char *fd_state(int state)
{
    return state >= 0 && state < FD_STATES ? STATES[state] : STATES[FD_OPEN];
}

int fd_state_parse(const char *s)
{
    for (int k = 0; k < FD_STATES; k++)
        if (str_ieq(s, STATES[k]))
            return k;
    return str_ieq(s, "false-positive") || str_ieq(s, "false") ? FD_FALSE
         : str_ieq(s, "closed") || str_ieq(s, "done") ? FD_FIXED : -1;
}

int fd_natural(const char *a, const char *b)
{
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            while (*a == '0' && isdigit((unsigned char)a[1]))
                a++;
            while (*b == '0' && isdigit((unsigned char)b[1]))
                b++;
            size_t x = strspn(a, "0123456789"), y = strspn(b, "0123456789");
            int d = x != y ? (x < y ? -1 : 1) : strncmp(a, b, x);
            if (d)
                return d;
            a += x;
            b += y;
            continue;
        }
        unsigned ca, cb;
        a += utf8_decode(a, &ca);
        b += utf8_decode(b, &cb);
        ca = fold_cp(ca);
        cb = fold_cp(cb);
        if (ca != cb)
            return ca < cb ? -1 : 1;
    }
    return *a ? 1 : *b ? -1 : 0;
}

/* --- somebody else's words ------------------------------------------------- */

/* The bytes of s[0..n) into b, so that Markdown sees only words. */
static void plain(Buf *b, const char *in, size_t n)
{
    Buf clean = {0};                        /* (first: what is dropped must not hide a mark) */
    buf_add(&clean, "", 0);
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)in[i] >= 0x20 ? in[i] != 0x7F : in[i] == '\t')
            buf_add(&clean, in + i, 1);
    const char *s = clean.s;
    n = clean.len;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\t')
            buf_adds(b, " ");
        else if (c == '<' || c == '[' || c == '`' || c == '\\' ||
                 ((c == '*' || c == '_' || c == '=' || c == '~' || c == '%' || c == '$') && i + 1 < n &&
                  s[i + 1] == (char)c)) {
            /* (<, not "< 1.2.3": only what may open a tag; a doubled mark: bold and the like) */
            if (c == '<' && !(i + 1 < n && (isalpha((unsigned char)s[i + 1]) || strchr("/!?", s[i + 1])))) {
                buf_adds(b, "<");
                continue;
            }
            if (n - i >= 4 && !strncmp(s + i, "<!--", 4)) {     /* (never one of cnotes's own marks) */
                buf_adds(b, "\\<! --");
                i += 3;
                continue;
            }
            buf_adds(b, "\\");
            buf_add(b, s + i, 1);
        } else if (c == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t') && i + 1 < n &&
                   s[i + 1] != ' ' && s[i + 1] != '#') {
            buf_adds(b, "\\#");             /* (a #tag) */
        } else {
            buf_add(b, s + i, 1);
        }
    }
    buf_free(&clean);
}

static void trim(const char **s, size_t *n)
{
    while (*n && isspace((unsigned char)**s))
        (*s)++, (*n)--;
    while (*n && isspace((unsigned char)(*s)[*n - 1]))
        (*n)--;
}

char *fd_words(const char *s)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    int blank = 1;                          /* one empty line at most, none first */
    for (const char *p = s; *p;) {
        size_t l = strcspn(p, "\n"), n = l;
        const char *q = p;
        trim(&q, &n);
        p += l + (p[l] == '\n');
        if (!n) {
            if (!blank)
                buf_adds(&b, "\n");
            blank = 1;
            continue;
        }
        blank = 0;
        int bullet = n > 2 && strchr("-*+", *q) && q[1] == ' ';
        if (bullet) {                       /* a list stays one; its boxes are no tasks: [ is escaped */
            buf_adds(&b, "- ");
            q += 2;
            n -= 2;
            trim(&q, &n);
        } else if (strchr("#>|-=+~*_:", *q)) {
            buf_adds(&b, "\\");             /* a heading, quote, table, rule or fence it is not */
        } else if (isdigit((unsigned char)*q)) {
            size_t d = strspn(q, "0123456789");
            if (d < n && (q[d] == '.' || q[d] == ')') && (d + 1 == n || q[d + 1] == ' ')) {
                buf_add(&b, q, d);          /* "1. ": left as a list */
                buf_add(&b, q + d, 1);
                q += d + 1;
                n -= d + 1;
            }
        }
        plain(&b, q, n);
        buf_adds(&b, "\n");
    }
    while (b.len && b.s[b.len - 1] == '\n')
        b.s[--b.len] = '\0';
    return buf_take(&b);
}

/* s on one line, `max` bytes at most: cut between characters, "..." then.
 * "<!--" is "<! --", as hosts_put_part has it. */
static char *one_line(const char *s, size_t max)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c == 0x7F || c == ' ') {
            if (b.len && b.s[b.len - 1] != ' ')
                buf_adds(&b, " ");
        } else {
            buf_adds(&b, c == '-' && b.len >= 2 && !strcmp(b.s + b.len - 2, "<!") && s[1] == '-' ? " " : "");
            buf_add(&b, s, 1);
        }
    }
    while (b.len && b.s[b.len - 1] == ' ')
        b.s[--b.len] = '\0';
    if (b.len > max) {
        size_t n = max > 3 ? max - 3 : 0;
        while (n && ((unsigned char)b.s[n] & 0xC0) == 0x80)
            n--;
        b.s[b.len = n] = '\0';
        buf_adds(&b, "...");
    }
    return buf_take(&b);
}

char *fd_words_line(const char *s, size_t max)
{
    char *l = one_line(s, max);
    Buf b = {0};
    buf_add(&b, "", 0);
    if (strchr("#>|-=+~*_:", *l) && *l)
        buf_adds(&b, "\\");
    plain(&b, l, strlen(l));
    free(l);
    return buf_take(&b);
}

char *fd_code(const char *s, size_t max)
{
    char *l = one_line(s, max);
    Buf b = {0};
    buf_adds(&b, "`");
    for (const char *p = l; *p; p++)
        buf_add(&b, *p == '`' ? "'" : p, 1);
    buf_adds(&b, b.len > 1 ? "`" : " `");
    free(l);
    return buf_take(&b);
}

void fd_when(const char *s, char out[20])
{
    size_t n = strspn(s, "0123456789-");
    if (n == 10 && s[10] == ' ' && strspn(s + 11, "0123456789") == 2 && s[13] == ':' && strspn(s + 14, "0123456789") >= 2)
        n = 16;
    snprintf(out, 20, "%.*s", n == 10 || n == 16 ? (int)n : 0, s);
}

#define WHERE_MAX 300

/* --- places ---------------------------------------------------------------- */

FdPlace *fd_place(FdPlaces *p, const char *host, const char *where, int state, const char *seen, const char *what)
{
    if (p->len == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 8;
        p->items = xrealloc(p->items, p->cap * sizeof *p->items);
    }
    FdPlace *x = &p->items[p->len++];
    memset(x, 0, sizeof *x);
    x->host = one_line(host, 250);
    x->where = one_line(where ? where : "", WHERE_MAX);     /* as the table will have it: that is what finds */
    for (char *q = x->where; *q; q++)                       /* the row again */
        *q = *q == '`' ? '\'' : *q;
    x->state = state;
    fd_when(seen ? seen : "", x->seen);
    x->what = one_line(what ? what : "", 1200);
    return x;
}

static void place_free(FdPlace *x)
{
    free(x->host);
    free(x->link);
    free(x->where);
    free(x->what);
    free(x->fix);
}

void fd_places_free(FdPlaces *p)
{
    for (size_t i = 0; i < p->len; i++)
        place_free(&p->items[i]);
    free(p->items);
    memset(p, 0, sizeof *p);
}

/* The same host and port or address (`whole`: and the same words)? */
static int same_place(const FdPlace *a, const FdPlace *b, int whole)
{
    return str_ieq(a->host, b->host) && str_ieq(a->where, b->where) && (!whole || !strcmp(a->what, b->what));
}

static int place_cmp(const void *a, const void *b)
{
    const FdPlace *x = a, *y = b;
    int d = fd_natural(x->host, y->host);
    d = d ? d : fd_natural(x->where, y->where);
    return d ? d : strcmp(x->what, y->what);
}

void fd_places_unique(FdPlaces *p, int whole)
{
    if (p->len)
        qsort(p->items, p->len, sizeof *p->items, place_cmp);
    size_t k = 0;
    for (size_t i = 0; i < p->len; i++) {
        FdPlace *x = &p->items[i], *had = k ? &p->items[k - 1] : NULL;
        if (!had || !same_place(had, x, whole)) {
            if (k != i)
                p->items[k] = *x;
            k++;
            continue;
        }
        /* one open and one not is open; else the newer one */
        int take = (had->state != FD_OPEN && x->state == FD_OPEN) ||
                   (had->state == x->state && strcmp(x->seen, had->seen) > 0);
        if (take) {
            place_free(had);
            *had = *x;
        } else {
            place_free(x);
        }
    }
    p->len = k;
}

int fd_state_of(const FdPlaces *p, int if_none)
{
    int have[FD_STATES] = { 0 };
    for (size_t i = 0; i < p->len; i++)
        have[p->items[i].state]++;
    for (int k = 0; k < FD_STATES; k++)
        if (have[k])
            return k;
    return if_none;
}

/* --- what tools found ------------------------------------------------------ */

static size_t key_hash(const char *s)
{
    size_t h = 1469598103u;
    for (; *s; s++)
        h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

FdFound *fd_found(FdFounds *f, const char *key, const char *title, int level, const char *tool)
{
    if ((f->len + 1) * 2 > f->slots) {
        free(f->table);
        f->slots = f->slots ? f->slots * 2 : 64;
        f->table = xmalloc(f->slots * sizeof *f->table);
        memset(f->table, 0, f->slots * sizeof *f->table);
        for (size_t i = 0; i < f->len; i++) {
            size_t h = key_hash(f->items[i].key) & (f->slots - 1);
            while (f->table[h])
                h = (h + 1) & (f->slots - 1);
            f->table[h] = i + 1;
        }
    }
    size_t h = key_hash(key) & (f->slots - 1);
    for (; f->table[h]; h = (h + 1) & (f->slots - 1))
        if (!strcmp(f->items[f->table[h] - 1].key, key))
            return &f->items[f->table[h] - 1];
    if (f->len == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 16;
        f->items = xrealloc(f->items, f->cap * sizeof *f->items);
    }
    FdFound *x = &f->items[f->len++];
    f->table[h] = f->len;
    memset(x, 0, sizeof *x);
    x->key = xstrdup(key);
    x->title = one_line(title, 200);
    x->tool = xstrdup(tool);
    x->level = level;
    return x;
}

void fd_founds_free(FdFounds *f)
{
    for (size_t i = 0; i < f->len; i++) {
        FdFound *x = &f->items[i];
        free(x->key);
        free(x->title);
        free(x->tool);
        free(x->about);
        free(x->fix);
        sv_free(&x->refs);
        sv_free(&x->files);
        fd_places_free(&x->places);
    }
    free(f->items);
    free(f->table);
    memset(f, 0, sizeof *f);
}

char *fd_key(const char *tool, const char *id)
{
    Buf b = {0};
    buf_adds(&b, tool);
    buf_adds(&b, "/");
    size_t n = 0;
    for (; *id && n < 120; id++, n++) {
        unsigned char c = (unsigned char)*id;
        buf_add(&b, isalnum(c) || strchr("._-", c) || c >= 0x80 ? id : "-", 1);
    }
    while (*id && ((unsigned char)*id & 0xC0) == 0x80)      /* (a character is not cut in two) */
        buf_add(&b, id++, 1);
    return buf_take(&b);
}

int fd_key_whole(const char *key)
{
    return !strncmp(key, "ir/", 3) || !strncmp(key, "drift/", 6);
}

/* --- reading the note ------------------------------------------------------ */

long fd_number(const char *s)
{
    if ((*s == 'F' || *s == 'f') && s[1] == '-')
        s += 2;
    size_t n = strspn(s, "0123456789");
    return n && n < 8 && !s[n] ? strtol(s, NULL, 10) : -1;
}

static const char *prop(const Note *n, const char *name)
{
    const Property *p = props_get(&n->props, name);
    return p && p->values.len ? p->values.items[0] : NULL;
}

int fd_is(const Note *n)
{
    if (props_get(&n->props, "finding"))
        return 1;
    size_t l = strlen(FD_FOLDER);
    return !strncmp(n->rel, FD_FOLDER "/", l + 1) && !str_ieq(n->title, "README");
}

/* The next cell of a table's row at *p (past its "|"), trimmed, its "\|" as
 * "|". NULL at the row's end. Caller frees. */
static char *next_cell(const char **p, const char *e)
{
    const char *q = *p;
    if (q >= e)
        return NULL;
    Buf b = {0};
    buf_add(&b, "", 0);
    while (q < e && *q != '|') {
        if (*q == '\\' && q + 1 < e && q[1] == '|')
            q++;
        buf_add(&b, q++, 1);
    }
    if (q >= e && !strspn(b.s, " \t\r") && !*b.s) {
        buf_free(&b);
        *p = e;
        return NULL;
    }
    int last = q >= e;
    *p = last ? e : q + 1;
    const char *t = b.s;
    size_t n = b.len;
    trim(&t, &n);
    char *out = xstrndup(t, n);
    buf_free(&b);
    if (last && !*out) {                    /* (what is after the last "|") */
        free(out);
        return NULL;
    }
    return out;
}

/* The rows of the table in `part`. */
static void read_places(const char *part, FdPlaces *out)
{
    int rows = 0;
    for (const char *p = part; *p;) {
        size_t l = strcspn(p, "\n");
        const char *q = p, *e = p + l;
        p += l + (p[l] == '\n');
        while (q < e && (*q == ' ' || *q == '\t'))
            q++;
        if (q >= e || *q != '|' || rows++ < 2)      /* (its head, and the line under it) */
            continue;
        q++;
        char *cells[5] = { NULL };
        for (int k = 0; k < 5; k++)
            cells[k] = next_cell(&q, e);
        if (cells[0] && *cells[0]) {
            char *host = cells[0], *link = NULL;
            size_t n = strlen(host);
            if (n > 4 && !strncmp(host, "[[", 2) && !strcmp(host + n - 2, "]]")) {
                link = xstrdup(host);
                char *bar = strchr(host, '|'), *slash;
                host[n - 2] = '\0';
                char *name = bar ? bar + 1 : host + 2;
                slash = bar ? NULL : strrchr(name, '/');
                name = slash ? slash + 1 : name;
                memmove(host, name, strlen(name) + 1);
            }
            const char *where = cells[1] ? cells[1] : "", *st = cells[2] ? cells[2] : "";
            size_t wl = strlen(where);
            char *w = wl > 2 && where[0] == '`' && where[wl - 1] == '`' ? xstrndup(where + 1, wl - 2)
                                                                       : xstrdup(where);
            FdPlace *x = fd_place(out, host, w, FD_OPEN, "", cells[4] ? cells[4] : "");
            free(w);
            x->link = link;
            for (int k = FD_FIXED; k < FD_STATES; k++) {
                size_t sl = strlen(STATES[k]);
                if (strlen(st) >= sl && str_ieq_n(st, sl, STATES[k])) {
                    x->state = k;
                    st += sl;
                    fd_when(st + strspn(st, " "), x->since);
                    break;
                }
            }
            fd_when(cells[3] ? cells[3] : "", x->seen);
        }
        for (int k = 0; k < 5; k++)
            free(cells[k]);
    }
}

/* The note's own title: its first "# " line's words, else the file's name
 * without its number. */
static char *title_of(const Note *n)
{
    const char *p = n->text + n->body_off;
    p += strspn(p, " \t\r\n");
    if (p[0] == '#' && p[1] == ' ') {
        char *t = xstrndup(p + 2, strcspn(p + 2, "\n"));
        char *one = one_line(t, 400);
        free(t);
        size_t k = 0;
        for (const char *q = one; *q; q++) {    /* (what was escaped is the character itself) */
            q += *q == '\\' && ispunct((unsigned char)q[1]);
            one[k++] = *q;
        }
        one[k] = '\0';
        if (k)
            return one;
        free(one);
    }
    const char *t = n->title;
    if (!strncmp(t, "F-", 2)) {
        size_t d = strspn(t + 2, "0123456789");
        if (d && t[2 + d] == ' ')
            t += 3 + d;
    }
    return xstrdup(t);
}

void fd_read(const Note *n, Finding *out)
{
    memset(out, 0, sizeof *out);
    const char *s = prop(n, "finding");
    long num = s ? fd_number(s) : -1;
    if (num >= 0)
        snprintf(out->id, sizeof out->id, "F-%03ld", num);
    out->title = title_of(n);
    s = prop(n, "tool");
    out->tool = xstrdup(s ? s : "");
    s = prop(n, "severity");
    int k = s ? fd_level_parse(s) : -1;
    int own = k;
    s = prop(n, "tool_severity");
    out->tool_level = s && fd_level_parse(s) == own ? own : -1;
    s = prop(n, "cvss");
    snprintf(out->cvss, sizeof out->cvss, "%s", s ? s : "");
    CvssScore sc;
    char err[200];
    out->score = out->cvss[0] && cvss_score(out->cvss, &sc, err, sizeof err) == 0 ? sc.score : -1;
    out->level = k >= 0 ? k : out->score >= 0 ? fd_level_parse(cvss_severity(out->score)) : FD_UNRATED;
    s = prop(n, "found");
    fd_when(s ? s : "", out->found);
    const Property *keys = props_get(&n->props, "keys");
    for (size_t i = 0; keys && i < keys->values.len; i++)
        sv_push(&out->keys, xstrdup(keys->values.items[i]));
    char *part = hosts_get_part(n->text, FD_PART);
    if (part)
        read_places(part, &out->places);
    free(part);
    s = prop(n, "status");
    k = s ? fd_state_parse(s) : -1;
    out->state = k >= 0 ? k : fd_state_of(&out->places, FD_OPEN);
}

void fd_free(Finding *f)
{
    sv_free(&f->keys);
    free(f->title);
    free(f->tool);
    fd_places_free(&f->places);
    memset(f, 0, sizeof *f);
}

int fd_open_places(const Finding *f)
{
    int n = 0;
    for (size_t i = 0; i < f->places.len; i++)
        n += f->places.items[i].state == FD_OPEN;
    return n;
}

int fd_cmp(const Finding *a, const Finding *b)
{
    if (a->level != b->level)
        return a->level < b->level ? -1 : 1;
    if (a->score != b->score)
        return a->score > b->score ? -1 : 1;
    int x = fd_open_places(a), y = fd_open_places(b);
    if (x != y)
        return x > y ? -1 : 1;
    int d = fd_natural(a->id, b->id);
    return d ? d : fd_natural(a->title, b->title);
}

/* --- writing it ------------------------------------------------------------ */

char *fd_file_name(const char *id, const char *title)
{
    char *t = one_line(title, 90);
    Buf b = {0};
    buf_adds(&b, id);
    buf_adds(&b, " ");
    size_t start = b.len;
    int gap = 1;
    for (const char *p = t; *p; p++) {      /* what a link or a file system cannot have is a space */
        int bad = strchr("/\\:*?\"<>|#^[]`%", *p) != NULL || (unsigned char)*p < 0x20;
        if (bad || *p == ' ') {
            if (!gap)
                buf_adds(&b, " ");
            gap = 1;
        } else {
            buf_add(&b, p, 1);
            gap = 0;
        }
    }
    free(t);
    while (b.len > start && strchr(" .", b.s[b.len - 1]))
        b.s[--b.len] = '\0';
    if (b.len == start)                     /* (only its number is left) */
        b.s[--b.len] = '\0';
    return buf_take(&b);
}

static void cell(Buf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '|')
            buf_adds(b, "\\|");
        else
            buf_add(b, (unsigned char)*s < 0x20 ? " " : s, 1);
    }
}

/* The "where" part's body. */
static void places_body(const FdPlaces *p, const StrVec *files, int state, Buf *b)
{
    if (p->len)
        buf_adds(b, "| Host | Port or address | State | Last seen | What was found |\n|---|---|---|---|---|\n");
    else
        buf_adds(b, state == FD_OPEN ? "No place named yet: `cnotes finding at ID HOST[:PORT] [WORDS]`.\n"
                                     : "Nothing is left to look at.\n");
    for (size_t i = 0; i < p->len; i++) {
        const FdPlace *x = &p->items[i];
        buf_adds(b, "| ");
        cell(b, x->link ? x->link : x->host);
        buf_adds(b, " | ");
        if (x->where[0]) {
            char *c = fd_code(x->where, WHERE_MAX);
            cell(b, c);
            free(c);
        }
        buf_adds(b, " | ");
        buf_adds(b, fd_state(x->state));
        if (x->state != FD_OPEN && x->since[0]) {
            buf_adds(b, " ");
            buf_adds(b, x->since);
        }
        buf_adds(b, " | ");
        buf_adds(b, x->seen);
        buf_adds(b, " | ");
        cell(b, x->what);
        buf_adds(b, " |\n");
    }
    for (size_t i = 0; files && i < files->len; i++) {
        buf_adds(b, i ? "" : "\nFrom:\n\n");
        buf_adds(b, "- ");
        buf_adds(b, files->items[i]);
        buf_adds(b, "\n");
    }
}

/* The files its table was made from, as they are listed under it. */
static void read_files(const char *text, StrVec *out)
{
    char *part = hosts_get_part(text, FD_PART);
    const char *p = part ? strstr(part, "\nFrom:\n") : NULL;
    for (p = p ? p + 7 : ""; *p;) {
        size_t l = strcspn(p, "\n");
        if (l > 2 && !strncmp(p, "- ", 2))
            sv_push(out, xstrndup(p + 2, l - 2));
        p += l + (p[l] == '\n');
    }
    free(part);
}

char *fd_put_places(const char *text, const FdPlaces *p, const StrVec *files, int state)
{
    StrVec all = {0};
    read_files(text, &all);
    for (size_t i = 0; files && i < files->len; i++) {
        size_t k = 0, l = strcspn(files->items[i], ",");    /* (the same file, its hash new) */
        while (k < all.len && !(strcspn(all.items[k], ",") == l && !strncmp(all.items[k], files->items[i], l)))
            k++;
        if (k < all.len) {
            free(all.items[k]);
            all.items[k] = xstrdup(files->items[i]);
        } else {
            sv_push(&all, xstrdup(files->items[i]));
        }
    }
    Buf b = {0};
    places_body(p, &all, state, &b);
    sv_free(&all);
    char *with = hosts_put_part(text, FD_PART, "Where", b.s);
    buf_free(&b);
    char *out = hosts_set_prop(with, "status", fd_state(state));
    free(with);
    return out;
}

/* A property's value, quoted when it has to be. */
static void yaml(Buf *b, const char *name, const char *val)
{
    buf_adds(b, name);
    buf_adds(b, ": ");
    buf_adds(b, val);
    buf_adds(b, "\n");
}

static int fix_cmp(const void *a, const void *b)
{
    const FdPlace *x = *(const FdPlace *const *)a, *y = *(const FdPlace *const *)b;
    int d = strcmp(x->fix, y->fix);
    return d ? d : fd_natural(x->host, y->host);
}

/* What to do on each host, the same once: "- On web01, web02: ...", or alone
 * if it is the same for all. `had` leaves out what it has already. */
static void host_fixes(const FdPlaces *p, const char *had, Buf *b)
{
    const FdPlace **by = xmalloc((p->len + 1) * sizeof *by);
    size_t n = 0;
    for (size_t i = 0; i < p->len; i++)
        if (p->items[i].fix && p->items[i].state == FD_OPEN && (!had || !strstr(had, p->items[i].fix)))
            by[n++] = &p->items[i];
    qsort(by, n, sizeof *by, fix_cmp);
    int same = n && !strcmp(by[0]->fix, by[n - 1]->fix);
    for (size_t i = 0; i < n;) {
        size_t k = i;
        if (!same || had)
            buf_adds(b, "- On ");
        for (; k < n && !strcmp(by[k]->fix, by[i]->fix); k++) {
            if ((same && !had) || (k > i && !strcmp(by[k]->host, by[k - 1]->host)))
                continue;
            buf_adds(b, k > i ? ", " : "");
            buf_adds(b, by[k]->host);
        }
        buf_adds(b, same && !had ? "" : ": ");
        buf_adds(b, by[i]->fix);
        buf_adds(b, "\n");
        i = k;
    }
    free(by);
}

char *fd_note(const char *id, const FdFound *f, const char *now)
{
    Buf b = {0};
    buf_adds(&b, "---\n");
    yaml(&b, "finding", id);
    yaml(&b, "severity", fd_level(f->level));
    yaml(&b, "cvss", f->cvss);
    yaml(&b, "status", fd_state(fd_state_of(&f->places, FD_OPEN)));
    char day[11];
    snprintf(day, sizeof day, "%.10s", now);
    yaml(&b, "found", day);
    if (f->tool && f->tool[0]) {
        yaml(&b, "tool", f->tool);
        yaml(&b, "tool_severity", fd_level(f->level));
    }
    if (f->key && f->key[0]) {
        buf_adds(&b, "keys: [");
        buf_adds(&b, f->key);
        buf_adds(&b, "]\n");
    }
    buf_adds(&b, "tags: [finding]\n---\n# ");
    char *t = fd_words_line(f->title, 200);
    buf_adds(&b, t);
    free(t);
    buf_adds(&b, "\n\n## What it is\n\n");
    if (f->about && f->about[0]) {
        buf_adds(&b, f->about);
        buf_adds(&b, "\n\n");
    }
    buf_adds(&b, "\n## How to fix it\n\n");
    Buf fixes = {0};
    host_fixes(&f->places, NULL, &fixes);
    if (f->fix && f->fix[0]) {
        buf_adds(&b, f->fix);
        buf_adds(&b, "\n\n");
    }
    if (fixes.len) {
        if (fixes.s[0] >= 'a' && fixes.s[0] <= 'z')     /* (it begins a paragraph here) */
            fixes.s[0] = (char)(fixes.s[0] - 32);
        buf_adds(&b, fixes.s);
        buf_adds(&b, "\n");
    }
    buf_free(&fixes);
    buf_adds(&b, "## Evidence\n\n## References\n\n");
    for (size_t i = 0; i < f->refs.len; i++) {
        buf_adds(&b, "- ");
        buf_adds(&b, f->refs.items[i]);
        buf_adds(&b, "\n");
    }
    /* the table after "What it is", where a reader wants it */
    FdPlaces p = {0};
    for (size_t i = 0; i < f->places.len; i++) {
        const FdPlace *x = &f->places.items[i];
        if (x->state != FD_OPEN)
            continue;
        FdPlace *y = fd_place(&p, x->host, x->where, x->state, x->seen, x->what);
        y->link = x->link ? xstrdup(x->link) : NULL;
    }
    if (p.len)
        qsort(p.items, p.len, sizeof *p.items, place_cmp);
    Buf where = {0}, out = {0};
    places_body(&p, &f->files, FD_OPEN, &where);
    fd_places_free(&p);
    char *part = hosts_put_part("", FD_PART, "Where", where.s);
    buf_free(&where);
    char *cut = strstr(b.s, "\n\n## How to fix it\n");
    buf_add(&out, b.s, (size_t)(cut - b.s));
    while (out.len && out.s[out.len - 1] == '\n')
        out.s[--out.len] = '\0';
    buf_adds(&out, "\n\n");
    buf_adds(&out, part);
    buf_adds(&out, cut + 1);
    free(part);
    buf_free(&b);
    return buf_take(&out);
}

/* --- sections -------------------------------------------------------------- */

/* A code fence's line: its characters, or 0. */
static size_t fence(const char *l, size_t n, char *ch)
{
    size_t i = 0;
    while (i < n && i < 3 && l[i] == ' ')
        i++;
    size_t k = 0;
    while (i + k < n && (l[i] == '`' || l[i] == '~') && l[i + k] == l[i])
        k++;
    if (k >= 3)
        *ch = l[i];
    return k >= 3 ? k : 0;
}

/* The section "## heading" in `text`: where its body starts and ends (the
 * next heading of its level or higher, or one of cnotes's parts). 0 if there
 * is none. */
static int section(const char *text, const char *heading, const char **lo, const char **hi)
{
    char ch = 0;
    size_t in = 0;
    *lo = NULL;
    for (const char *p = text; *p;) {
        size_t l = strcspn(p, "\n"), f;
        char c = 0;
        f = fence(p, l, &c);
        if (f && !in) {
            in = f;
            ch = c;
        } else if (f && c == ch && f >= in) {
            in = 0;
        } else if (!in && *lo && (!strncmp(p, "# ", 2) || !strncmp(p, "## ", 3) || !strncmp(p, "<!-- cnotes:", 12))) {
            *hi = p;
            return 1;
        } else if (!in && !*lo && !strncmp(p, "## ", 3)) {
            const char *t = p + 3;
            size_t n = l - 3;
            trim(&t, &n);
            if (str_ieq_n(t, n, heading))
                *lo = p + l + (p[l] == '\n');
        }
        p += l + (p[l] == '\n');
    }
    *hi = text + strlen(text);
    return *lo != NULL;
}

char *fd_section_add(const char *text, const char *heading, const char *line)
{
    const char *lo, *hi;
    Buf b = {0};
    if (!section(text, heading, &lo, &hi)) {
        buf_adds(&b, text);
        while (b.len && b.s[b.len - 1] == '\n')
            b.s[--b.len] = '\0';
        buf_adds(&b, b.len ? "\n\n## " : "## ");
        buf_adds(&b, heading);
        buf_adds(&b, "\n\n");
        buf_adds(&b, line);
        buf_adds(&b, "\n");
        return buf_take(&b);
    }
    const char *e = hi;
    while (e > lo && isspace((unsigned char)e[-1]))
        e--;
    buf_add(&b, text, (size_t)((e > lo ? e : lo) - text));
    if (e > lo) {                           /* a list goes on; else a line between */
        const char *last = e;
        while (last > lo && last[-1] != '\n')
            last--;
        buf_adds(&b, !strncmp(last, "- ", 2) && !strncmp(line, "- ", 2) ? "\n" : "\n\n");
    } else {
        buf_adds(&b, b.len > 1 && b.s[b.len - 1] == '\n' && b.s[b.len - 2] != '\n' ? "\n" : "");
    }
    buf_adds(&b, line);
    buf_adds(&b, "\n");
    if (*hi) {
        buf_adds(&b, "\n");
        buf_adds(&b, hi);
    }
    return buf_take(&b);
}

/* --- a collection meets the note ------------------------------------------- */

static void set_what(FdPlace *x, const FdPlace *from)
{
    free(x->what);
    x->what = xstrdup(from->what);
}

char *fd_merge(const char *text, const Finding *was, const FdFound *f, FdChange *ch)
{
    memset(ch, 0, sizeof *ch);
    int whole = fd_key_whole(f->key), alone = was->keys.len < 2;    /* (else some rows are another tool's) */
    FdPlaces p = {0}, fresh = {0};
    for (size_t i = 0; i < was->places.len; i++) {
        const FdPlace *x = &was->places.items[i];
        if (whole && alone && x->state == FD_OPEN) {    /* still to be looked at? else it goes */
            size_t k = 0;
            while (k < f->places.len && !(f->places.items[k].state == FD_OPEN && same_place(x, &f->places.items[k], 1)))
                k++;
            if (k == f->places.len) {
                ch->fixed++;
                continue;
            }
        }
        FdPlace *y = fd_place(&p, x->host, x->where, x->state, x->seen, x->what);
        y->link = x->link ? xstrdup(x->link) : NULL;
        snprintf(y->since, sizeof y->since, "%s", x->since);
    }
    size_t had = p.len;
    for (size_t i = 0; i < f->places.len; i++) {
        const FdPlace *x = &f->places.items[i];
        FdPlace *y = NULL;
        for (size_t k = 0; k < had && !y; k++)
            if (same_place(&p.items[k], x, whole))
                y = &p.items[k];
        if (!y) {
            if (x->state != FD_OPEN)
                continue;                   /* (not there, and never was) */
            /* a false positive is one on any host; what was accepted was accepted
             * where it was known, and a new trace is new whatever the others were */
            int st = was->state == FD_FALSE && !whole ? FD_FALSE : FD_OPEN;
            y = fd_place(&p, x->host, x->where, st, x->seen, x->what);
            y->link = x->link ? xstrdup(x->link) : NULL;
            ch->added++;
            if (x->fix && st == FD_OPEN)
                fd_place(&fresh, x->host, x->where, FD_OPEN, "", "")->fix = xstrdup(x->fix);
            continue;
        }
        if (x->link && !y->link)
            y->link = xstrdup(x->link);
        if (x->state == FD_FIXED) {
            if (y->state == FD_OPEN && strcmp(x->seen, y->seen) >= 0) {
                y->state = FD_FIXED;
                snprintf(y->since, sizeof y->since, "%s", x->seen);
                ch->fixed++;
            }
        } else if (x->state == FD_ACCEPTED) {
            if (y->state == FD_OPEN)
                y->state = FD_ACCEPTED;
        } else if (strcmp(x->seen, y->seen) >= 0) {
            snprintf(y->seen, sizeof y->seen, "%s", x->seen);
            set_what(y, x);
            if (y->state == FD_FIXED && strcmp(x->seen, y->since) > 0) {
                y->state = FD_OPEN;         /* seen after it was fixed */
                y->since[0] = '\0';
                ch->back++;
            }
        }
    }
    if (p.len)
        qsort(p.items, p.len, sizeof *p.items, place_cmp);
    int st = fd_state_of(&p, FD_FIXED);
    if ((was->state == FD_ACCEPTED || was->state == FD_FALSE) && st != FD_OPEN)
        st = was->state;                    /* (as it was said of the whole) */
    char *out = fd_put_places(text, &p, &f->files, st);
    int rate = was->tool_level >= 0 && was->tool_level != f->level && fd_state_of(&f->places, FD_FIXED) == FD_OPEN;
    for (size_t i = 0; rate && f->level > was->tool_level && i < p.len; i++) {
        size_t k = 0;                       /* less bad, but only if this is all of them */
        while (k < f->places.len && !str_ieq(p.items[i].host, f->places.items[k].host))
            k++;
        rate = p.items[i].state != FD_OPEN || k < f->places.len;
    }
    if (rate) {                             /* rated anew by the tool, and nobody has rated it otherwise */
        char *one = hosts_set_prop(out, "severity", fd_level(f->level));
        free(out);
        out = hosts_set_prop(one, "tool_severity", fd_level(f->level));
        free(one);
    }
    Buf fixes = {0};
    host_fixes(&fresh, out, &fixes);
    for (const char *q = fixes.s ? fixes.s : ""; *q;) {
        size_t l = strcspn(q, "\n");
        char *line = xstrndup(q, l), *more = fd_section_add(out, "How to fix it", line);
        free(line);
        free(out);
        out = more;
        q += l + (q[l] == '\n');
    }
    buf_free(&fixes);
    fd_places_free(&fresh);
    fd_places_free(&p);
    return out;
}

char *fd_set_state(const char *text, const Finding *was, const char *host, int state, const char *why, const char *now)
{
    FdPlaces p = {0};
    size_t hit = 0;
    for (size_t i = 0; i < was->places.len; i++) {
        const FdPlace *x = &was->places.items[i];
        FdPlace *y = fd_place(&p, x->host, x->where, x->state, x->seen, x->what);
        y->link = x->link ? xstrdup(x->link) : NULL;
        snprintf(y->since, sizeof y->since, "%s", x->since);
        if (host && !str_ieq(host, x->host))
            continue;
        hit++;
        if (y->state != state) {
            y->state = state;
            snprintf(y->since, sizeof y->since, "%s", state == FD_OPEN ? "" : now);
        }
    }
    if (host && !hit) {
        fd_places_free(&p);
        return NULL;
    }
    char *with = p.len ? fd_put_places(text, &p, NULL, host ? fd_state_of(&p, state) : state)
                       : hosts_set_prop(text, "status", fd_state(state));
    fd_places_free(&p);
    Buf line = {0};
    char *words = fd_words_line(why ? why : "", 1000);
    buf_adds(&line, "- ");
    buf_adds(&line, now);
    buf_adds(&line, ", ");
    buf_adds(&line, state == FD_OPEN ? "opened again" : fd_state(state));
    if (host) {
        buf_adds(&line, " on ");
        buf_adds(&line, host);
    }
    if (words[0]) {
        buf_adds(&line, ": ");
        buf_adds(&line, words);
    }
    free(words);
    char *out = fd_section_add(with, "Decided", line.s);
    buf_free(&line);
    free(with);
    return out;
}

/* --- its words for a report ------------------------------------------------ */

void fd_body(const char *text, size_t body_off, int deeper, Buf *out)
{
    Buf held = {0};                         /* headings with nothing under them yet */
    char ch = 0;
    size_t in = 0;
    int titled = 0, gap = 1;
    for (const char *p = text + body_off; *p;) {
        size_t l = strcspn(p, "\n"), n = l;
        const char *line = p, *q = p;
        p += l + (p[l] == '\n');
        trim(&q, &n);
        char c = 0;
        size_t f = fence(line, l, &c);
        if (f && !in) {
            in = f;
            ch = c;
        } else if (f && c == ch && f >= in) {
            in = 0;
        } else if (!in) {
            if (!n) {
                gap = 1;
                continue;
            }
            if (n >= 7 && !strncmp(q, "<!--", 4) && !strncmp(q + n - 3, "-->", 3))
                continue;                   /* a comment, cnotes's own marks too */
            size_t h = strspn(line, "#");
            if (h && h <= 6 && line[h] == ' ') {
                if (h == 1 && !titled && !out->len) {
                    titled = 1;
                    continue;
                }
                /* the ones it holds that are not above this one had nothing in them */
                size_t keep = 0;
                for (const char *x = held.s ? held.s : ""; *x;) {
                    size_t xl = strcspn(x, "\n") + 1;
                    if (strspn(x, "#") < (h + (size_t)deeper > 6 ? 6 : h + (size_t)deeper))
                        keep = (size_t)(x - held.s) + xl;
                    x += xl;
                }
                if (held.s)
                    held.s[held.len = keep] = '\0';
                for (size_t k = 0; k < h + (size_t)deeper && k < 6; k++)
                    buf_adds(&held, "#");
                buf_add(&held, line + h, l - h);
                buf_adds(&held, "\n");
                continue;
            }
        }
        for (const char *x = held.s ? held.s : ""; *x;) {
            size_t xl = strcspn(x, "\n") + 1;
            buf_adds(out, out->len ? "\n" : "");
            buf_add(out, x, xl);
            x += xl;
            gap = 1;
        }
        held.len = 0;
        if (held.s)
            held.s[0] = '\0';
        if (gap && out->len && !in)
            buf_adds(out, "\n");
        else if (gap && out->len && f)
            buf_adds(out, "\n");
        gap = 0;
        buf_add(out, line, l);
        buf_adds(out, "\n");
    }
    buf_free(&held);
}

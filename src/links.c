#include "links.h"
#include "attach.h"

#include <ctype.h>
#include <stdio.h>
#include <time.h>

#include "datefmt.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <strings.h>

char *links_clean_target(const char *s, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++)
        if (s[i] == '|' || s[i] == '#')
            break;
    /* Inside tables Obsidian escapes the alias pipe: [[Note\|alias]]. */
    if (i < len && s[i] == '|' && i > 0 && s[i - 1] == '\\')
        i--;
    len = i;

    while (len > 0 && isspace((unsigned char)*s)) {
        s++;
        len--;
    }
    while (len > 0 && isspace((unsigned char)s[len - 1]))
        len--;
    if (len > 3 && strncmp(s + len - 3, ".md", 3) == 0)
        len -= 3;
    int dot = 0;                            /* [[./Name]]: this folder's Name */
    for (;;) {
        if (len > 0 && s[0] == '/') {
            s++;
            len--;
        } else if (len >= 2 && s[0] == '.' && s[1] == '/') {
            dot = 1;
            s += 2;
            len -= 2;
        } else {
            break;
        }
    }
    if (!len)
        return NULL;
    if (!dot || (len >= 3 && !strncmp(s, "../", 3)))
        return xstrndup(s, len);
    char *out = xmalloc(len + 3);           /* kept, so it resolves from the */
    memcpy(out, "./", 2);                   /* note's own folder */
    memcpy(out + 2, s, len);
    out[len + 2] = '\0';
    return out;
}

void links_scan_init(LinkScan *s, const char *text)
{
    s->p = text;
    s->line = text;
    s->line_start = 1;
    s->fence_ch = 0;
    s->fence_len = 0;
    s->comment = 0;
}

/* If the line at p is a code fence (up to 3 spaces, then 3+ ` or ~), returns
 * its character and sets *run to its length; otherwise returns 0. */
static char fence_at(const char *p, size_t *run)
{
    int sp = 0;
    while (*p == ' ' && sp < 4) {
        p++;
        sp++;
    }
    if (sp > 3 || (*p != '`' && *p != '~'))
        return 0;
    size_t n = 0;
    while (p[n] == *p)
        n++;
    if (n < 3)
        return 0;
    *run = n;
    return *p;
}

static const char *next_line(const char *p)
{
    const char *eol = strchr(p, '\n');
    return eol ? eol + 1 : p + strlen(p);
}

int links_scan_next(LinkScan *s, LinkSpan *out)
{
    const char *p = s->p;
    while (*p) {
        if (s->line_start && s->comment) {
            s->line_start = 0;
            s->line = p;
        }
        if (s->comment) {           /* a comment hides its links, as Obsidian */
            const char *cl = s->comment == '%' ? "%%" : "-->";
            size_t cn = strlen(cl);
            const char *q = p;
            while (*q && *q != '\n' && strncmp(q, cl, cn) != 0)
                q++;
            if (*q && *q != '\n') {
                p = q + cn;
                s->comment = 0;
            } else if (*q == '\n') {
                p = q + 1;
                s->line_start = 1;
            } else {
                p = q;
            }
            continue;
        }
        if (s->line_start) {
            s->line_start = 0;
            s->line = p;
            size_t run = 0;
            char fc = fence_at(p, &run);
            if (fc && (!s->fence_ch || (fc == s->fence_ch && run >= s->fence_len))) {
                if (s->fence_ch) {
                    s->fence_ch = 0;
                } else {
                    s->fence_ch = fc;
                    s->fence_len = run;
                }
                p = next_line(p);
                s->line_start = 1;
                continue;
            }
            if (s->fence_ch) {
                p = next_line(p);
                s->line_start = 1;
                continue;
            }
        }
        p += strcspn(p, "\n`[%<\\");        /* straight to what can matter */
        if (!*p)
            break;
        if (*p == '\\') {                   /* \[ is a bracket, not a link */
            p += p[1] && ispunct((unsigned char)p[1]) ? 2 : 1;
            continue;
        }
        if (*p == '%' || *p == '<') {
            if (p[0] == '%' && p[1] == '%') {
                s->comment = '%';
                p += 2;
            } else if (!strncmp(p, "<!--", 4)) {
                s->comment = '<';
                p += 4;
            } else {
                p++;
            }
            continue;
        }
        if (*p == '\n') {
            p++;
            s->line_start = 1;
            continue;
        }
        if (*p == '`') {            /* code span: a run of n backticks ... */
            size_t n = 0;
            while (p[n] == '`')
                n++;
            const char *q = p + n, *close = NULL;
            while (*q && *q != '\n') {
                if (*q == '`') {
                    size_t m = 0;
                    while (q[m] == '`')
                        m++;
                    if (m == n) {   /* ... closed by a run of exactly n */
                        close = q;
                        break;
                    }
                    q += m;
                } else {
                    q++;
                }
            }
            p = close ? close + n : p + n;
            continue;
        }
        if (p[0] == '[' && p[1] == '[') {
            const char *start = p + 2, *end = start;
            while (*end && *end != '\n' && !(end[0] == ']' && end[1] == ']'))
                end++;
            if (end[0] == ']' && end[1] == ']') {
                out->open = p;
                out->inner = start;
                out->inner_end = end;
                out->close_end = end + 2;
                out->md = 0;
                out->dest = out->dest_end = NULL;
                out->angle = 0;
                s->p = end + 2;
                return 1;
            }
            p += 2;
            continue;
        }
        if (*p == '[' && links_md_at(p, s->line, out)) {
            s->p = out->close_end;
            return 1;
        }
        p++;
    }
    s->p = p;
    return 0;
}

/* A URL scheme ("https:", "mailto:", "obsidian:"): not a link in the vault. */
static int has_scheme(const char *s, const char *e)
{
    if (s >= e || !isalpha((unsigned char)*s))
        return 0;
    const char *q = s + 1;
    while (q < e && (isalnum((unsigned char)*q) || *q == '+' || *q == '-' || *q == '.'))
        q++;
    return q < e && *q == ':' && q - s >= 2;    /* "C:" is a drive, not a scheme */
}

int links_md_at(const char *p, const char *line, LinkSpan *out)
{
    if (*p != '[' || p[1] == '[' || (p > line && p[-1] == '\\'))
        return 0;
    const char *t = p + 1, *te = t;         /* the shown text: brackets may nest */
    int depth = 0;
    for (; *te && *te != '\n'; te++) {
        if (*te == '\\' && te[1] && te[1] != '\n')
            te++;
        else if (*te == '[')
            depth++;
        else if (*te == ']' && depth-- == 0)
            break;
    }
    if (*te != ']' || te[1] != '(')
        return 0;
    const char *q = line;                   /* "- [ ] (call)" is a task, not a link */
    while (q < p && (*q == ' ' || *q == '\t' || *q == '>'))
        q++;
    if (q < p && strchr("-*+", *q) && q + 1 < p && q[1] == ' ') {
        q += 2;
        while (q < p && *q == ' ')
            q++;
        if (q == p && te - t == 1)
            return 0;
    }
    const char *d = te + 2, *de, *close;
    int angle = 0;
    if (*d == '<') {                        /* <address with spaces.md> */
        angle = 1;
        d++;
        de = d;
        while (*de && *de != '\n' && *de != '>')
            de++;
        if (*de != '>')
            return 0;
        close = de + 1;
    } else {                                /* address: no spaces, parens balanced */
        de = d;
        int par = 0;
        while (*de && *de != '\n' && *de != ' ' && *de != '\t') {
            if (*de == '(')
                par++;
            else if (*de == ')' && par-- == 0)
                break;
            de++;
        }
        close = de;
    }
    while (*close == ' ' || *close == '\t')
        close++;
    if (*close == '"' || *close == '\'') {   /* an optional "title" */
        char qc = *close;
        const char *z = close + 1;
        while (*z && *z != '\n' && *z != qc)
            z++;
        if (*z != qc)
            return 0;
        close = z + 1;
        while (*close == ' ' || *close == '\t')
            close++;
    }
    if (*close != ')' || de == d || has_scheme(d, de))
        return 0;
    out->open = p;
    out->inner = t;
    out->inner_end = te;
    out->close_end = close + 1;
    out->md = 1;
    out->dest = d;
    out->dest_end = de;
    out->angle = angle;
    return 1;
}

char *links_url_decode(const char *s, size_t n)
{
    char *o = xmalloc(n + 1);
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n &&
            isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            char hex[3] = { s[i + 1], s[i + 2], 0 };
            unsigned char c = (unsigned char)strtol(hex, NULL, 16);
            o[k++] = c ? (char)c : '?';     /* never an early end of string */
            i += 2;
        } else {
            o[k++] = s[i];
        }
    }
    o[k] = '\0';
    return o;
}

/* A Markdown link's address up to '#' (hash = where '#' is, or the end). */
static const char *md_hash(const LinkSpan *sp)
{
    const char *h = sp->dest;
    while (h < sp->dest_end && *h != '#')
        h++;
    return h;
}

char *links_span_target(const LinkSpan *sp)
{
    if (!sp->md)
        return links_clean_target(sp->inner, (size_t)(sp->inner_end - sp->inner));
    const char *h = md_hash(sp);
    char *t = links_url_decode(sp->dest, (size_t)(h - sp->dest));
    size_t n = strlen(t);
    if (n > 3 && strcasecmp(t + n - 3, ".md") == 0)
        t[n -= 3] = '\0';
    size_t skip = 0;
    while (t[skip] == '/')                  /* /folder/Note: from the vault's top */
        skip++;
    if (skip)
        memmove(t, t + skip, n - skip + 1);
    if (!t[0]) {
        free(t);
        return NULL;
    }
    return t;
}

char *links_span_anchor(const LinkSpan *sp)
{
    if (!sp->md)
        return links_anchor(sp->inner, (size_t)(sp->inner_end - sp->inner));
    const char *h = md_hash(sp);
    if (h >= sp->dest_end || h + 1 == sp->dest_end)
        return NULL;
    return links_url_decode(h + 1, (size_t)(sp->dest_end - h - 1));
}

void links_parse(const char *text, StrVec *out)
{
    LinkScan sc;
    LinkSpan sp;
    links_scan_init(&sc, text);
    while (links_scan_next(&sc, &sp)) {
        char *name = links_span_target(&sp);
        if (name && !sv_has_i(out, name))
            sv_push(out, name);
        else
            free(name);
    }
}

void links_backlinks(const Vault *v, size_t target, IdxVec *out)
{
    for (size_t i = 0; i < v->count; i++) {
        if (i == target)
            continue;
        const Note *n = &v->notes[i];
        for (size_t k = 0; k < n->links.len; k++) {
            if (n->link_idx[k] == (long)target) {
                iv_push(out, i);
                break;
            }
        }
    }
}

int links_is_attachment_name(const char *target)
{
    static const char *const ext[] = {
        "png", "jpg", "jpeg", "gif", "bmp", "svg", "webp", "avif", "pdf",
        "mp3", "wav", "m4a", "ogg", "flac", "3gp", "webm", "mp4", "mov",
        "mkv", "ogv", "canvas", NULL
    };
    const char *base = strrchr(target, '/');
    base = base ? base + 1 : target;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base)
        return 0;
    for (size_t i = 0; ext[i]; i++)
        if (strcasecmp(dot + 1, ext[i]) == 0)
            return 1;
    return 0;
}

char *links_anchor(const char *s, size_t len)
{
    size_t i = 0;
    while (i < len && s[i] != '#' && s[i] != '|')
        i++;
    if (i >= len || s[i] != '#')
        return NULL;
    const char *a = s + i + 1;
    size_t n = 0;
    while (a + n < s + len && a[n] != '|')
        n++;
    if (n > 0 && a[n - 1] == '\\' && a + n < s + len)
        n--;                                /* [[Note#H\|alias]] in tables */
    while (n > 0 && isspace((unsigned char)*a)) {
        a++;
        n--;
    }
    while (n > 0 && isspace((unsigned char)a[n - 1]))
        n--;
    return n ? xstrndup(a, n) : NULL;
}

/* Heading text as compared for links: folded, the characters Obsidian drops
 * become spaces, runs of spaces become one, and the ends are trimmed. */
static char *heading_key(const char *s, size_t len)
{
    Buf b = {0};
    int space = 1;
    for (const char *p = s, *e = s + len; p < e; ) {
        unsigned cp;
        size_t n = utf8_decode(p, &cp);
        if (n == 0 || p + n > e)
            n = 1, cp = (unsigned char)*p;
        p += n;
        if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '#' || cp == '|' || cp == '^' ||
            cp == ':' || cp == '[' || cp == ']' || cp == '%') {
            space = 1;
            continue;
        }
        if (space && b.len)
            buf_add(&b, " ", 1);
        space = 0;
        cp = fold_cp(cp);
        char u[4];
        size_t k;
        if (cp < 0x80) { u[0] = (char)cp; k = 1; }
        else if (cp < 0x800) { u[0] = (char)(0xC0 | cp >> 6); u[1] = (char)(0x80 | (cp & 63)); k = 2; }
        else if (cp < 0x10000) { u[0] = (char)(0xE0 | cp >> 12); u[1] = (char)(0x80 | (cp >> 6 & 63));
                                 u[2] = (char)(0x80 | (cp & 63)); k = 3; }
        else { u[0] = (char)(0xF0 | cp >> 18); u[1] = (char)(0x80 | (cp >> 12 & 63));
               u[2] = (char)(0x80 | (cp >> 6 & 63)); u[3] = (char)(0x80 | (cp & 63)); k = 4; }
        buf_add(&b, u, k);
    }
    if (!b.s)
        buf_add(&b, "", 0);
    return buf_take(&b);
}

/* ATX heading level of the line at p (1-6), or 0; sets its text and length. */
static int heading_at(const char *p, const char **txt, size_t *tlen)
{
    int sp = 0;
    while (*p == ' ' && sp < 4)
        p++, sp++;
    if (sp > 3 || *p != '#')
        return 0;
    int lvl = 0;
    while (p[lvl] == '#')
        lvl++;
    if (lvl > 6 || (p[lvl] != ' ' && p[lvl] != '\t' && p[lvl] != '\n' &&
                    p[lvl] != '\r' && p[lvl] != '\0'))
        return 0;
    const char *t = p + lvl, *e = t;
    while (*e && *e != '\n')
        e++;
    while (t < e && (*t == ' ' || *t == '\t'))
        t++;
    const char *z = e;
    while (z > t && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r'))
        z--;
    const char *h = z;                       /* optional closing #s */
    while (h > t && h[-1] == '#')
        h--;
    if (h < z && (h == t || h[-1] == ' ' || h[-1] == '\t')) {
        z = h;
        while (z > t && (z[-1] == ' ' || z[-1] == '\t'))
            z--;
    }
    *txt = t;
    *tlen = (size_t)(z - t);
    return lvl;
}

static int blank_line(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r')
        p++;
    return *p == '\n' || *p == '\0';
}

static int list_line(const char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    if ((*p == '-' || *p == '*' || *p == '+') && (p[1] == ' ' || p[1] == '\t'))
        return 1;
    const char *q = p;
    while (isdigit((unsigned char)*q))
        q++;
    return q > p && (*q == '.' || *q == ')') && (q[1] == ' ' || q[1] == '\t');
}

/* If the line at p ends with " ^id" (or is just "^id") for this id. */
static int block_line(const char *p, const char *id, size_t idlen, int *alone)
{
    const char *e = p;
    while (*e && *e != '\n')
        e++;
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
        e--;
    if ((size_t)(e - p) < idlen + 1)
        return 0;
    const char *c = e - idlen - 1;
    if (*c != '^' || !str_ieq_n(c + 1, idlen, id))
        return 0;
    for (size_t k = 0; k < idlen; k++)
        if (!(isalnum((unsigned char)id[k]) || id[k] == '-'))
            return 0;
    if (c > p && c[-1] != ' ' && c[-1] != '\t')
        return 0;
    const char *b = p;
    while (b < c && (*b == ' ' || *b == '\t'))
        b++;
    *alone = b == c;
    return 1;
}

static const char *line_end_of(const char *p)
{
    while (*p && *p != '\n')
        p++;
    return *p ? p + 1 : p;
}

int links_find_anchor(const char *text, size_t body_off, const char *anchor,
                      size_t *at, size_t *lo, size_t *hi)
{
    const char *body = text + body_off;
    int block = anchor[0] == '^';
    char *want = NULL;
    const char *id = NULL;
    size_t idlen = 0;
    if (block) {
        id = anchor + 1;
        idlen = strlen(id);
        if (!idlen)
            return -1;
    } else {
        const char *last = strrchr(anchor, '#');
        last = last ? last + 1 : anchor;
        want = heading_key(last, strlen(last));
        if (!*want) {
            free(want);
            return -1;
        }
    }

    char fch = 0;
    size_t flen = 0;
    int found = -1, flevel = 0;
    const char *prev_blank = body;          /* start of the current paragraph */
    for (const char *p = body; *p; p = line_end_of(p)) {
        size_t run;
        char fc = fence_at(p, &run);
        if (fc && (!fch || (fc == fch && run >= flen))) {
            if (fch)
                fch = 0;
            else
                fch = fc, flen = run;
            continue;
        }
        if (fch)
            continue;
        const char *t;
        size_t tl;
        int lvl = heading_at(p, &t, &tl);
        if (found == 0) {                   /* looking for the section's end */
            if (lvl && lvl <= flevel) {
                *hi = (size_t)(p - text);
                break;
            }
            continue;
        }
        if (block) {
            int alone;
            if (blank_line(p) || lvl) {
                prev_blank = line_end_of(p);
                continue;
            }
            if (block_line(p, id, idlen, &alone)) {
                *at = (size_t)(p - text);
                if (alone) {                /* "^id" under a paragraph or table */
                    *lo = (size_t)(prev_blank - text);
                    *hi = (size_t)(p - text);
                    if (*lo == *hi)         /* nothing above: just the line */
                        *hi = (size_t)(line_end_of(p) - text);
                } else if (list_line(p)) {
                    *lo = *at;
                    *hi = (size_t)(line_end_of(p) - text);
                } else {
                    *lo = (size_t)(prev_blank - text);
                    const char *q = line_end_of(p);
                    *hi = (size_t)(q - text);
                }
                return 0;
            }
            if (list_line(p))
                prev_blank = p;             /* each item is its own block */
        } else if (lvl) {
            char *k = heading_key(t, tl);
            int eq = strcmp(k, want) == 0;
            free(k);
            if (eq) {
                found = 0;
                flevel = lvl;
                *at = *lo = (size_t)(p - text);
                *hi = strlen(text);
            }
        }
    }
    free(want);
    return found;
}

size_t links_map_offset(const IdxVec *map, size_t off)
{
    size_t best = 0;
    for (size_t k = 0; k + 1 < map->len; k += 2)
        if (map->items[k] <= off)
            best = k;
        else
            break;
    if (map->len < 2)
        return 0;
    return map->items[best + 1] + (off - map->items[best]);
}

#define EMBED_DEPTH 3

/* If the line [p, e) is just an embed, "![[...]]" or "![shown](address)",
 * fills *sp with it and returns 1. */
static int embed_line(const char *p, const char *e, LinkSpan *sp)
{
    const char *line = p;
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
        e--;
    if (e - p >= 4 && p[0] == '!' && p[1] == '[' && p[2] != '[')
        return links_md_at(p + 1, line, sp) && sp->close_end == e;
    if (e - p < 6 || strncmp(p, "![[", 3) != 0 || e[-1] != ']' || e[-2] != ']')
        return 0;
    const char *s = p + 3, *z = e - 2;
    for (const char *q = s; q + 1 < z; q++)
        if (q[0] == ']' && q[1] == ']')
            return 0;                       /* two links on the line */
    memset(sp, 0, sizeof *sp);
    sp->open = p + 1;
    sp->inner = s;
    sp->inner_end = z;
    sp->close_end = e;
    return 1;
}

static void put_marked(Buf *out, int depth, const char *s, size_t n)
{
    for (int d = 0; d < depth; d++)
        buf_add(out, (char[]){ LINKS_EMBED_MARK }, 1);
    buf_add(out, s, n);
    buf_add(out, "\n", 1);
}

static void attachment_line(const Vault *v, const char *t, char *msg, size_t n);

static void expand_range(const Vault *v, size_t note, size_t lo, size_t hi, int depth,
                         size_t *stack, Buf *out, IdxVec *map)
{
    const char *text = v->notes[note].text;
    char fch = 0;
    size_t flen = 0;
    stack[depth] = note;
    for (const char *p = text + lo, *end = text + hi; p < end; ) {
        const char *e = p;
        while (e < end && *e != '\n')
            e++;
        const char *z = e;
        if (z > p && z[-1] == '\r')
            z--;
        if (map) {
            iv_push(map, (size_t)(p - text));
            iv_push(map, out->len);
        }
        put_marked(out, depth, p, (size_t)(z - p));

        size_t run;
        char fc = fence_at(p, &run);
        if (fc && (!fch || (fc == fch && run >= flen))) {
            if (fch)
                fch = 0;
            else
                fch = fc, flen = run;
        }
        LinkSpan esp;
        if (!fch && !fc && embed_line(p, z, &esp)) {
            char *t = links_span_target(&esp);
            char *an = links_span_anchor(&esp);
            long target = t ? vault_resolve_link(v, v->notes[note].rel, t, esp.md, NULL)
                            : (long)note;
            char msg[600];
            msg[0] = '\0';
            if (target < 0) {
                if (!t || (target != LINK_ATTACHMENT && !links_is_attachment_name(t)))
                    snprintf(msg, sizeof msg, "(no note called '%s')", t ? t : "");
                else
                    attachment_line(v, t, msg, sizeof msg);
            } else {
                const Note *tn = &v->notes[target];
                int seen = 0;
                for (int d = 0; d <= depth; d++)
                    seen |= stack[d] == (size_t)target;
                size_t elo = tn->body_off, ehi = strlen(tn->text), at;
                if (an && links_find_anchor(tn->text, tn->body_off, an, &at, &elo, &ehi) != 0) {
                    snprintf(msg, sizeof msg, "(no %s '%s' in %s)",
                             an[0] == '^' ? "block" : "heading", an[0] == '^' ? an + 1 : an,
                             tn->title);
                } else if (seen && !an) {
                    snprintf(msg, sizeof msg, "(%s is already shown here)", tn->title);
                } else if (depth + 1 >= EMBED_DEPTH) {
                    snprintf(msg, sizeof msg, "(embeds nested too deep: %s)", tn->title);
                } else if (an && (size_t)target == note && elo <= (size_t)(p - text) &&
                           (size_t)(p - text) < ehi) {
                    snprintf(msg, sizeof msg, "(the section this embed is in)");
                } else {
                    while (ehi > elo && isspace((unsigned char)tn->text[ehi - 1]))
                        ehi--;                  /* no trailing blank lines */
                    expand_range(v, (size_t)target, elo, ehi, depth + 1, stack, out, NULL);
                }
            }
            if (msg[0])
                put_marked(out, depth + 1, msg, strlen(msg));
            free(t);
            free(an);
        }
        p = e < end ? e + 1 : e;
    }
}

/* An embedded file's line in the preview: what it is, its size, and how to
 * see it; or that it is not there. */
static void attachment_line(const Vault *v, const char *t, char *msg, size_t n)
{
    long at = vault_resolve_attachment(v, t);
    if (at < 0) {
        snprintf(msg, n, "(no file called '%s')", t);
        return;
    }
    const char *rel = v->attachments.items[at];
    Buf path = {0};
    buf_adds(&path, v->root);
    buf_adds(&path, "/");
    buf_adds(&path, rel);
    struct stat st;
    char size[32] = "";
    if (stat(path.s, &st) == 0) {
        double b = (double)st.st_size;
        if (b < 1024)
            snprintf(size, sizeof size, "%.0f bytes", b);
        else if (b < 1024.0 * 1024)
            snprintf(size, sizeof size, "%.0f KB", b / 1024);
        else
            snprintf(size, sizeof size, "%.1f MB", b / (1024.0 * 1024));
    }
    char kind[16];
    int w, h;
    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    if (attach_image_file(path.s, kind, sizeof kind, &w, &h) == 1) {
        if (w && h)
            snprintf(msg, n, "\xF0\x9F\x96\xBC %s \xC2\xB7 %s %d\xC3\x97%d \xC2\xB7 %s  "
                     "(V shows it)", base, kind, w, h, size);
        else
            snprintf(msg, n, "\xF0\x9F\x96\xBC %s \xC2\xB7 %s \xC2\xB7 %s  (V shows it)",
                     base, kind, size);
    } else {
        snprintf(msg, n, "\xF0\x9F\x93\x84 %s \xC2\xB7 %s  (Enter in Links opens it)",
                 base, size);
    }
    buf_free(&path);
}

void links_expand(const Vault *v, size_t note, Buf *out, IdxVec *map)
{
    size_t stack[EMBED_DEPTH + 1];
    const Note *n = &v->notes[note];
    expand_range(v, note, n->body_off, strlen(n->text), 0, stack, out, map);
    if (!out->s)
        buf_add(out, "", 0);
}

/* Whether a code point continues a word, for mention boundaries. Letters and
 * digits do; punctuation, symbols and emoji don't. CJK characters don't
 * either: those scripts don't put spaces between words. */
static int word_cp(unsigned cp)
{
    if (cp < 128)
        return isalnum((int)cp) || cp == '_';
    if ((cp >= 0x2000 && cp <= 0x2BFF) || (cp >= 0x3000 && cp <= 0x30FF) ||
        (cp >= 0x3400 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
        (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFFEF) || cp >= 0x1F000)
        return 0;
    return cp != 0xA0;
}

/* The code point that ends just before p (p > lo). */
static unsigned cp_before(const char *lo, const char *p)
{
    const char *q = p - 1;
    while (q > lo && ((unsigned char)*q & 0xC0) == 0x80)
        q--;
    unsigned cp;
    if (utf8_decode(q, &cp) == 0)
        cp = (unsigned char)*q;
    return cp;
}

static void push_mention(MentionVec *m, Mention x)
{
    if (m->len == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 16;
        m->items = xrealloc(m->items, m->cap * sizeof *m->items);
    }
    m->items[m->len++] = x;
}

/* Quick test: might `s` contain any of the names, ignoring case? Uses memchr
 * on the first byte, so most notes are ruled out at memory speed. Names that
 * start with a non-ASCII character are always "maybe". */
static int may_mention(const char *s, size_t len, const StrVec *names, size_t nn)
{
    for (size_t k = 0; k < nn; k++) {
        unsigned char c0 = (unsigned char)names->items[k][0];
        if (c0 >= 0x80)
            return 1;
        int lo = tolower(c0), up = toupper(c0);
        for (int pass = 0; pass < (lo == up ? 1 : 2); pass++) {
            const char *p = s, *e = s + len;
            while ((p = memchr(p, pass ? up : lo, (size_t)(e - p))) != NULL) {
                size_t ml;
                if (str_istarts(p, names->items[k], &ml))
                    return 1;
                p++;
            }
        }
    }
    return 0;
}

void links_mentions(const Vault *v, size_t target, MentionVec *out)
{
    const Note *tn = &v->notes[target];
    StrVec names = {0};
    sv_push(&names, xstrdup(tn->title));
    for (size_t k = 0; k < tn->aliases.len; k++)
        if (tn->aliases.items[k][0] && !sv_has_i(&names, tn->aliases.items[k]))
            sv_push(&names, xstrdup(tn->aliases.items[k]));
    unsigned first[64];
    char first_ascii[128] = {0};            /* punctuation a name starts with */
    size_t nn = names.len < 64 ? names.len : 64;
    for (size_t k = 0; k < nn; k++) {
        unsigned cp;
        if (utf8_decode(names.items[k], &cp) == 0)
            cp = (unsigned char)names.items[k][0];
        first[k] = fold_cp(cp);
        if (cp < 128)
            first_ascii[cp] = 1;
    }

    for (size_t i = 0; i < v->count; i++) {
        if (i == target || v->notes[i].excluded)   /* as Obsidian: not in */
            continue;                               /* excluded files */
        const Note *n = &v->notes[i];
        const char *body = n->text + n->body_off;
        if (!may_mention(body, strlen(body), &names, nn))
            continue;
        size_t line = 1;
        for (const char *q = n->text; q < body; q++)
            line += *q == '\n';
        char fch = 0;
        size_t flen = 0;
        int ls = 1;
        for (const char *p = body; *p; ) {
            if (ls) {
                ls = 0;
                size_t run;
                char fc = fence_at(p, &run);
                if (fc && (!fch || (fc == fch && run >= flen))) {
                    if (fch)
                        fch = 0;
                    else
                        fch = fc, flen = run;
                    p = next_line(p);
                    line++;
                    ls = 1;
                    continue;
                }
                if (fch) {
                    p = next_line(p);
                    line++;
                    ls = 1;
                    continue;
                }
            }
            if (*p == '\n') {
                p++;
                line++;
                ls = 1;
                continue;
            }
            if (*p == '`') {                    /* inline code */
                const char *e = p + 1;
                while (*e && *e != '\n' && *e != '`')
                    e++;
                p = *e == '`' ? e + 1 : p + 1;
                continue;
            }
            if (p[0] == '[' && p[1] == '[') {   /* a link already */
                const char *e = p + 2;
                while (*e && *e != '\n' && !(e[0] == ']' && e[1] == ']'))
                    e++;
                p = *e == ']' ? e + 2 : p + 2;
                continue;
            }
            if (*p == '[') {                    /* a Markdown link: [text](address) */
                const char *e = p + 1;
                while (*e && *e != '\n' && *e != ']')
                    e++;
                if (e[0] == ']' && e[1] == '(') {
                    const char *z = e + 2;
                    while (*z && *z != '\n' && *z != ')')
                        z++;
                    if (*z == ')') {
                        p = z + 1;
                        continue;
                    }
                }
            }
            if (p[0] == '#' || (p[0] == 'h' && strncmp(p, "http", 4) == 0 &&
                                (strncmp(p + 4, "://", 3) == 0 || strncmp(p + 4, "s://", 4) == 0))) {
                while (*p && *p != '\n' && *p != ' ' && *p != '\t')
                    p++;                        /* a tag or a URL */
                continue;
            }
            unsigned char b0 = (unsigned char)*p;
            if (b0 < 0x80 && !isalnum(b0) && b0 != '_' && !first_ascii[b0]) {
                p++;                            /* space or punctuation */
                continue;
            }
            unsigned cp;
            size_t cl = utf8_decode(p, &cp);
            if (cl == 0)
                cp = b0, cl = 1;
            int wc = word_cp(cp);
            if (!(wc && p > body && word_cp(cp_before(body, p)))) {
                unsigned f = fold_cp(cp);
                size_t best = 0;
                for (size_t k = 0; k < nn; k++) {
                    size_t ml;
                    if (first[k] != f || !str_istarts(p, names.items[k], &ml) || ml <= best)
                        continue;
                    unsigned after;
                    if (p[ml] && utf8_decode(p + ml, &after) && word_cp(after) &&
                        word_cp(cp_before(p, p + ml)))
                        continue;               /* "Idea" in "Ideas" */
                    int crosses = 0;
                    for (const char *z = p; z < p + ml; z++)
                        crosses |= *z == '\n' || (z[0] == '[' && z[1] == '[') || *z == '`';
                    if (!crosses)
                        best = ml;
                }
                if (best) {
                    push_mention(out, (Mention){ i, (size_t)(p - n->text), best, line });
                    p += best;
                    continue;
                }
            }
            p += cl;
            if (wc)                             /* skip the rest of the word */
                while (*p) {
                    unsigned char b = (unsigned char)*p;
                    if (b < 0x80) {
                        if (!isalnum(b) && b != '_')
                            break;
                        p++;
                    } else {
                        unsigned w;
                        size_t l = utf8_decode(p, &w);
                        if (l == 0 || !word_cp(w))
                            break;
                        p += l;
                    }
                }
        }
    }
    sv_free(&names);
}

void mentions_free(MentionVec *m)
{
    free(m->items);
    memset(m, 0, sizeof *m);
}

static void push_heading(HeadingVec *h, Heading x)
{
    if (h->len == h->cap) {
        h->cap = h->cap ? h->cap * 2 : 16;
        h->items = xrealloc(h->items, h->cap * sizeof *h->items);
    }
    h->items[h->len++] = x;
}

void links_headings(const char *text, size_t body_off, HeadingVec *out)
{
    size_t line = 1;
    for (const char *q = text; q < text + body_off; q++)
        line += *q == '\n';
    char fch = 0;
    size_t flen = 0;
    for (const char *p = text + body_off; *p; p = line_end_of(p), line++) {
        size_t run;
        char fc = fence_at(p, &run);
        if (fc && (!fch || (fc == fch && run >= flen))) {
            if (fch)
                fch = 0;
            else
                fch = fc, flen = run;
            continue;
        }
        if (fch)
            continue;
        const char *t;
        size_t tl;
        int lvl = heading_at(p, &t, &tl);
        if (lvl) {
            push_heading(out, (Heading){ lvl, xstrndup(t, tl), line });
            continue;
        }
        const char *e = p;                  /* a block id ends the line: " ^id" */
        while (*e && *e != '\n')
            e++;
        while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
            e--;
        const char *s = e;
        while (s > p && (isalnum((unsigned char)s[-1]) || s[-1] == '-'))
            s--;
        if (s < e && s > p && s[-1] == '^' &&
            (s - 1 == p || s[-2] == ' ' || s[-2] == '\t'))
            push_heading(out, (Heading){ 0, xstrndup(s, (size_t)(e - s)), line });
    }
}

void headings_free(HeadingVec *h)
{
    for (size_t k = 0; k < h->len; k++)
        free(h->items[k].text);
    free(h->items);
    memset(h, 0, sizeof *h);
}

void links_add_date_links(Vault *v, const char *folder, const char *format)
{
    if (!format || !*format)
        return;
    for (size_t i = 0; i < v->count; i++) {
        Note *n = &v->notes[i];
        for (size_t k = 0; k < n->props.len; k++) {
            const Property *p = &n->props.items[k];
            int declared = vault_prop_type(v, p->name);
            int kind = declared >= 0 ? declared : p->kind;
            if ((kind != PROP_DATE && kind != PROP_DATETIME) || p->values.len != 1)
                continue;
            const char *d = p->values.items[0];
            int y, mo, da;
            if (strlen(d) < 10 || sscanf(d, "%4d-%2d-%2d", &y, &mo, &da) != 3)
                continue;
            if (kind == PROP_DATETIME && declared < 0)
                continue;                       /* only date-typed values link */
            struct tm tm;
            memset(&tm, 0, sizeof tm);
            tm.tm_year = y - 1900;
            tm.tm_mon = mo - 1;
            tm.tm_mday = da;
            tm.tm_hour = 12;
            tm.tm_isdst = -1;
            mktime(&tm);                        /* fills in the weekday */
            char *name = datefmt_str(format, &tm);
            Buf rel = {0};
            if (folder && *folder) {
                buf_adds(&rel, folder);
                buf_adds(&rel, "/");
            }
            buf_adds(&rel, name);
            free(name);
            size_t li;
            for (li = 0; li < n->links.len; li++)
                if (str_ieq(n->links.items[li], rel.s))
                    break;
            if (li == n->links.len) {
                long t = vault_find_rel(v, rel.s);
                sv_push(&n->links, xstrdup(rel.s));
                iv_push(&n->link_md, 0);
                n->link_idx = xrealloc(n->link_idx, (n->links.len + 1) * sizeof *n->link_idx);
                n->link_idx[li] = t >= 0 ? t : LINK_MISSING;
            }
            size_t r;
            for (r = 0; r < n->nrefs; r++)
                if (n->refs[r].link == li && !n->refs[r].anchor)
                    break;
            if (r == n->nrefs) {
                n->refs = xrealloc(n->refs, (n->nrefs + 1) * sizeof *n->refs);
                n->refs[n->nrefs++] = (LinkRef){ li, NULL, 0, y * 10000 + mo * 100 + da };
            }
            buf_free(&rel);
        }
    }
}

void links_urls(const char *text, StrVec *out)
{
    size_t first = out->len;
    for (const char *p = text; p && *p; ) {
        const char *h = strstr(p, "http");
        if (!h)
            break;
        const char *rest = h + 4;
        if (*rest == 's')
            rest++;
        if (strncmp(rest, "://", 3) != 0 || !rest[3] || (h > text && isalnum((unsigned char)h[-1]))) {
            p = h + 4;
            continue;
        }
        const char *e = rest + 3;
        int parens = 0, brackets = 0;
        for (; *e; e++) {
            unsigned char c = (unsigned char)*e;
            if (c <= ' ' || c == '"' || c == '\'' || c == '<' || c == '>' || c == '`' || c == 0x7f)
                break;
            if (c == '(')
                parens++;
            else if (c == ')' && parens-- == 0)
                break;
            else if (c == '[')
                brackets++;
            else if (c == ']' && brackets-- == 0)
                break;
        }
        while (e > rest + 3 && strchr(".,;:!?", e[-1]))
            e--;
        if (e > rest + 3) {
            char *u = xstrndup(h, (size_t)(e - h));
            int seen = 0;
            for (size_t i = first; i < out->len && !seen; i++)
                seen = !strcmp(out->items[i], u);
            if (seen)
                free(u);
            else
                sv_push(out, u);
        }
        p = e > h ? e : h + 4;
    }
}

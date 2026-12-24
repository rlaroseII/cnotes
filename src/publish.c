/*
 * Markdown to HTML for cnotes publish: the Markdown Obsidian writes
 * (headings, paragraphs with their line breaks, lists and tasks, quotes
 * and callouts, fenced code, tables, rules; **bold**, *italic*, ~~strike~~,
 * ==highlight==, `code`, [[wikilinks]], [links](...), ![[embeds]], #tags,
 * bare https:// addresses). Escaped throughout: a note cannot put HTML or
 * script into the page.
 */
#include "publish.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pub_escape(Buf *out, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        switch (s[i]) {
        case '&': buf_adds(out, "&amp;"); break;
        case '<': buf_adds(out, "&lt;"); break;
        case '>': buf_adds(out, "&gt;"); break;
        case '"': buf_adds(out, "&quot;"); break;
        case '\'': buf_adds(out, "&#39;"); break;
        case '\r': break;
        default:
            if ((unsigned char)s[i] < 0x20 && s[i] != '\n' && s[i] != '\t')
                break;                      /* (no control bytes in the page) */
            buf_add(out, s + i, 1);
        }
    }
}

void pub_slug(const char *s, size_t n, char *out, size_t outn)
{
    size_t k = 0;
    int dash = 0;
    for (size_t i = 0; i < n && k + 2 < outn; i++) {
        unsigned char c = (unsigned char)s[i];
        if (isalnum(c) || c >= 0x80) {
            if (dash && k)
                out[k++] = '-';
            dash = 0;
            out[k++] = (char)tolower(c);
        } else {
            dash = 1;
        }
    }
    out[k] = '\0';
    if (!k && outn > 8)
        snprintf(out, outn, "section");
}

void pub_url(Buf *out, const char *path)
{
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
        if (isalnum(*p) || strchr("/-._~", *p)) {
            buf_add(out, (const char *)p, 1);
        } else {
            char e[3] = { '%', hex[*p >> 4], hex[*p & 15] };
            buf_add(out, e, 3);
        }
    }
}

/* The pages' stylesheet: publish's pages, and print's --browser page. */
const char publish_css[] =
    ":root{--bg:#fdfdfc;--fg:#1f2328;--mute:#6b7280;--line:#e5e7eb;--accent:#2563eb;"
    "--code:#f3f4f6;--mark:#fde68a}"
    "@media(prefers-color-scheme:dark){:root{--bg:#16181d;--fg:#e6e6e6;--mute:#9ca3af;"
    "--line:#2d3139;--accent:#7aa2f7;--code:#22262e;--mark:#7c6a1c}}"
    "*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);"
    "font:16px/1.6 system-ui,-apple-system,'Segoe UI',sans-serif}"
    "nav,main,footer{max-width:46rem;margin:0 auto;padding:0 1.2rem}"
    "nav{padding-top:1rem;font-size:.9rem}nav a{color:var(--mute);text-decoration:none}"
    "main{padding-bottom:2rem}h1,h2,h3,h4{line-height:1.25;margin:1.6em 0 .5em}"
    "h1.title{margin-top:.6em}a{color:var(--accent)}"
    ".unpublished{color:var(--mute);border-bottom:1px dotted var(--mute)}"
    "code{background:var(--code);padding:.1em .3em;border-radius:4px;font-size:.9em}"
    "pre{background:var(--code);padding:.8rem 1rem;border-radius:6px;overflow-x:auto}"
    "pre code{padding:0;background:none}blockquote{margin:1em 0;padding:.1em 1em;"
    "border-left:3px solid var(--line);color:var(--mute)}"
    ".callout{margin:1em 0;padding:.5em 1em;border-left:3px solid var(--accent);"
    "background:var(--code);border-radius:4px}.callout-title{font-weight:600;margin:.3em 0}"
    ".callout-warning,.callout-caution,.callout-danger{border-color:#d97706}"
    "table{border-collapse:collapse;margin:1em 0;display:block;overflow-x:auto}"
    "th,td{border:1px solid var(--line);padding:.35em .7em;text-align:left}"
    "mark{background:var(--mark);color:inherit}img{max-width:100%}"
    "li.task{list-style:none;margin-left:-1.3em}"
    ".tag{color:var(--accent);font-size:.9em}.props{font-size:.9em;color:var(--mute);"
    "margin:.5em 0 1.5em}.props td{border:none;padding:.1em .8em .1em 0}"
    ".backlinks{margin-top:3rem;padding-top:1rem;border-top:1px solid var(--line);"
    "font-size:.95em}.backlinks h2{font-size:1rem;color:var(--mute);margin-top:0}"
    "footer{color:var(--mute);font-size:.8rem;padding-bottom:2rem}"
    "#q{width:100%;padding:.5em .7em;font-size:1rem;border:1px solid var(--line);"
    "border-radius:6px;background:var(--bg);color:var(--fg);margin:.5em 0 1em}"
    "ul.pages{padding-left:1.2em}.folder{color:var(--mute);font-size:.85em}"
    /* on paper: the page alone, in black on white */
    "@media print{:root{--bg:#fff;--fg:#000;--mute:#444;--line:#999;--accent:#000;"
    "--code:#f2f2f2;--mark:#eee}body{font-size:11pt}nav,footer,#q,.backlinks{display:none}"
    "nav,main,footer{max-width:none;padding:0}a{color:inherit;text-decoration:underline}"
    "pre{white-space:pre-wrap;overflow:visible}table{display:table;overflow:visible}"
    "h1,h2,h3,h4{break-after:avoid}pre,blockquote,.callout,tr,img{break-inside:avoid}}";

/* ------------------------------------------------------------- inline */

typedef struct {
    PubLink link;
    void *ctx;
} Ctx;

static void inline_md(const Ctx *c, const char *s, size_t n, Buf *out);

/* An address the page may link to as it is. */
static int safe_url(const char *u, size_t n)
{
    return (n > 8 && !strncmp(u, "https://", 8)) || (n > 7 && !strncmp(u, "http://", 7)) ||
           (n > 7 && !strncmp(u, "mailto:", 7));
}

static void href_attr(Buf *out, const char *u, size_t n)
{
    buf_adds(out, "<a href=\"");
    pub_escape(out, u, n);
    buf_adds(out, "\"");
    if (strncmp(u, "mailto:", 7))
        buf_adds(out, " rel=\"noopener noreferrer\"");
    buf_adds(out, ">");
}

/* [[target#anchor|shown]] or ![[...]] */
static void wikilink(const Ctx *c, const char *in, size_t n, int embed, Buf *out)
{
    const char *bar = memchr(in, '|', n);
    size_t tl = bar ? (size_t)(bar - in) : n;
    if (bar && tl && in[tl - 1] == '\\')     /* [[note\|words]], as it is in a table */
        tl--;
    const char *hash = memchr(in, '#', tl);
    size_t nl = hash ? (size_t)(hash - in) : tl;
    char target[1024], href[2048];
    snprintf(target, sizeof target, "%.*s", (int)(nl < 1000 ? nl : 1000), in);
    const char *shown = bar ? bar + 1 : in;
    size_t sl = bar ? n - (size_t)(bar - in) - 1 : tl;
    if (!bar && hash && nl == 0) {          /* [[#Heading]]: the heading's words */
        shown = hash + 1;
        sl = tl - 1;
    }
    int r = c->link ? c->link(c->ctx, target, 0, embed, href, sizeof href) : 0;
    if (r == 2 && embed) {
        buf_adds(out, "<img src=\"");
        pub_escape(out, href, strlen(href));
        buf_adds(out, "\" alt=\"");
        pub_escape(out, shown, sl);
        buf_adds(out, "\">");
        return;
    }
    if (r) {
        buf_adds(out, "<a class=\"internal\" href=\"");
        pub_escape(out, href, strlen(href));
        if (hash) {
            char slug[512];
            const char *a = hash + 1;
            size_t al = (size_t)(in + tl - a);
            if (al && *a == '^') {          /* a block: no id for it, the page itself */
                al = 0;
            }
            if (al) {
                pub_slug(a, al, slug, sizeof slug);
                buf_adds(out, "#");
                buf_adds(out, slug);
            }
        }
        buf_adds(out, "\">");
        pub_escape(out, shown, sl);
        buf_adds(out, "</a>");
    } else {
        buf_adds(out, "<span class=\"unpublished\">");
        pub_escape(out, shown, sl);
        buf_adds(out, "</span>");
    }
}

/* the matching close of `open` (one char) at or after s, on this line */
static const char *find_close(const char *s, const char *e, const char *pat, size_t pl)
{
    for (const char *p = s; p + pl <= e; p++)
        if (!memcmp(p, pat, pl))
            return p;
    return NULL;
}

static void inline_md(const Ctx *c, const char *s, size_t n, Buf *out)
{
    const char *p = s, *e = s + n;
    while (p < e) {
        if (*p == '\\' && p + 1 < e && ispunct((unsigned char)p[1])) {
            pub_escape(out, p + 1, 1);
            p += 2;
            continue;
        }
        if (*p == '`') {
            size_t ticks = 0;
            while (p + ticks < e && p[ticks] == '`')
                ticks++;
            char pat[16];
            memset(pat, '`', ticks < sizeof pat ? ticks : sizeof pat - 1);
            const char *close = find_close(p + ticks, e, pat, ticks < 15 ? ticks : 15);
            if (close) {
                buf_adds(out, "<code>");
                pub_escape(out, p + ticks, (size_t)(close - p - ticks));
                buf_adds(out, "</code>");
                p = close + ticks;
                continue;
            }
            pub_escape(out, p, ticks);
            p += ticks;
            continue;
        }
        if ((*p == '[' && p + 1 < e && p[1] == '[') ||
            (*p == '!' && p + 2 < e && p[1] == '[' && p[2] == '[')) {
            int embed = *p == '!';
            const char *in = p + 2 + embed;
            const char *close = find_close(in, e, "]]", 2);
            if (close && close > in) {
                wikilink(c, in, (size_t)(close - in), embed, out);
                p = close + 2;
                continue;
            }
        }
        if (*p == '[' || (*p == '!' && p + 1 < e && p[1] == '[')) {
            int img = *p == '!';
            const char *t = p + 1 + img;
            const char *tc = find_close(t, e, "](", 2);
            const char *uc = NULL;          /* the ) that closes it: (balanced ones inside) */
            int depth = 0;
            for (const char *q = tc ? tc + 2 : e; q < e && !uc; q++) {
                if (*q == '(')
                    depth++;
                else if (*q == ')' && depth-- == 0)
                    uc = q;
            }
            if (tc && uc) {
                const char *u = tc + 2;
                size_t ul = (size_t)(uc - u);
                if (ul >= 2 && u[0] == '<' && u[ul - 1] == '>')
                    u++, ul -= 2;
                const char *sp = memchr(u, ' ', ul);   /* (a "title" after the address) */
                if (sp && u[0] != '<')
                    ul = (size_t)(sp - u);
                if (safe_url(u, ul)) {
                    if (img) {
                        buf_adds(out, "<img src=\"");
                        pub_escape(out, u, ul);
                        buf_adds(out, "\" alt=\"");
                        pub_escape(out, t, (size_t)(tc - t));
                        buf_adds(out, "\">");
                    } else {
                        href_attr(out, u, ul);
                        inline_md(c, t, (size_t)(tc - t), out);
                        buf_adds(out, "</a>");
                    }
                } else {
                    char target[1024], href[2048];
                    size_t hl = ul;
                    const char *h = memchr(u, '#', ul);
                    if (h)
                        hl = (size_t)(h - u);
                    Buf dec = {0};          /* %20 and the like, as Obsidian writes them */
                    for (size_t i = 0; i < hl; i++) {
                        if (u[i] == '%' && i + 2 < hl && isxdigit((unsigned char)u[i + 1]) &&
                            isxdigit((unsigned char)u[i + 2])) {
                            char x[3] = { u[i + 1], u[i + 2], 0 };
                            char ch = (char)strtol(x, NULL, 16);
                            buf_add(&dec, &ch, 1);
                            i += 2;
                        } else {
                            buf_add(&dec, u + i, 1);
                        }
                    }
                    snprintf(target, sizeof target, "%s", dec.s ? dec.s : "");
                    buf_free(&dec);
                    int r = hl && c->link ? c->link(c->ctx, target, 1, img, href, sizeof href) : 0;
                    if (r == 2 && img) {
                        buf_adds(out, "<img src=\"");
                        pub_escape(out, href, strlen(href));
                        buf_adds(out, "\" alt=\"");
                        pub_escape(out, t, (size_t)(tc - t));
                        buf_adds(out, "\">");
                    } else if (r) {
                        buf_adds(out, "<a class=\"internal\" href=\"");
                        pub_escape(out, href, strlen(href));
                        if (h && ul - hl > 1) {
                            char slug[512];
                            pub_slug(h + 1, ul - hl - 1, slug, sizeof slug);
                            buf_adds(out, "#");
                            buf_adds(out, slug);
                        }
                        buf_adds(out, "\">");
                        inline_md(c, t, (size_t)(tc - t), out);
                        buf_adds(out, "</a>");
                    } else {
                        buf_adds(out, "<span class=\"unpublished\">");
                        inline_md(c, t, (size_t)(tc - t), out);
                        buf_adds(out, "</span>");
                    }
                }
                p = uc + 1;
                continue;
            }
        }
        if ((p == s || isspace((unsigned char)p[-1]) || p[-1] == '(') &&
            (!strncmp(p, "https://", (size_t)(e - p) < 8 ? (size_t)(e - p) : 8) ||
             !strncmp(p, "http://", (size_t)(e - p) < 7 ? (size_t)(e - p) : 7)) &&
            e - p > 8) {
            const char *q = p;
            while (q < e && !isspace((unsigned char)*q) && *q != '<' && *q != '>')
                q++;
            while (q > p && strchr(".,;:!?)", q[-1]))
                q--;
            href_attr(out, p, (size_t)(q - p));
            pub_escape(out, p, (size_t)(q - p));
            buf_adds(out, "</a>");
            p = q;
            continue;
        }
        if (*p == '#' && (p == s || isspace((unsigned char)p[-1])) && p + 1 < e &&
            (isalpha((unsigned char)p[1]) || (unsigned char)p[1] >= 0x80 || p[1] == '_')) {
            const char *q = p + 1;
            while (q < e && (isalnum((unsigned char)*q) || (unsigned char)*q >= 0x80 ||
                             strchr("_-/", *q)))
                q++;
            buf_adds(out, "<span class=\"tag\">");
            pub_escape(out, p, (size_t)(q - p));
            buf_adds(out, "</span>");
            p = q;
            continue;
        }
        static const struct { const char *mark; const char *tag; } pairs[] = {
            { "**", "strong" }, { "__", "strong" }, { "~~", "del" }, { "==", "mark" },
            { "*", "em" }, { "_", "em" },
        };
        int done = 0;
        for (size_t k = 0; k < sizeof pairs / sizeof pairs[0] && !done; k++) {
            size_t ml = strlen(pairs[k].mark);
            if ((size_t)(e - p) <= ml * 2 || memcmp(p, pairs[k].mark, ml) ||
                isspace((unsigned char)p[ml]))
                continue;
            if (pairs[k].mark[0] == '_' && p > s && isalnum((unsigned char)p[-1]))
                continue;                   /* (snake_case is not emphasis) */
            const char *close = find_close(p + ml + 1, e, pairs[k].mark, ml);
            if (!close || isspace((unsigned char)close[-1]))
                continue;
            if (pairs[k].mark[0] == '_' && close + ml < e && isalnum((unsigned char)close[ml]))
                continue;
            buf_adds(out, "<");
            buf_adds(out, pairs[k].tag);
            buf_adds(out, ">");
            inline_md(c, p + ml, (size_t)(close - p - ml), out);
            buf_adds(out, "</");
            buf_adds(out, pairs[k].tag);
            buf_adds(out, ">");
            p = close + ml;
            done = 1;
        }
        if (done)
            continue;
        pub_escape(out, p, 1);
        p++;
    }
}

/* -------------------------------------------------------------- blocks */

typedef struct {
    const char *s;
    size_t n;
} Line;

static size_t indent_of(const char *s, size_t n)
{
    size_t i = 0, w = 0;
    for (; i < n && (s[i] == ' ' || s[i] == '\t'); i++)
        w += s[i] == '\t' ? 4 : 1;
    return w;
}

static const char *skip_ws(const char *s, const char *e)
{
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    return s;
}

static int blank(const Line *l)
{
    return skip_ws(l->s, l->s + l->n) == l->s + l->n;
}

/* a list item's marker: returns the text after it (and *ordered), or NULL */
static const char *list_marker(const Line *l, int *ordered)
{
    const char *p = skip_ws(l->s, l->s + l->n), *e = l->s + l->n;
    if (p < e && strchr("-*+", *p) && p + 1 < e && p[1] == ' ') {
        *ordered = 0;
        return p + 2;
    }
    if (p + 1 == e && strchr("-*+", *p)) {
        *ordered = 0;
        return e;
    }
    const char *q = p;
    while (q < e && isdigit((unsigned char)*q) && q - p < 9)
        q++;
    if (q > p && q + 1 < e && (*q == '.' || *q == ')') && q[1] == ' ') {
        *ordered = 1;
        return q + 2;
    }
    return NULL;
}

static int fence_at(const Line *l, char *ch, size_t *len)
{
    const char *p = skip_ws(l->s, l->s + l->n), *e = l->s + l->n;
    if (p - l->s > 3 || p >= e || (*p != '`' && *p != '~'))
        return 0;
    size_t k = 0;
    while (p + k < e && p[k] == *p)
        k++;
    if (k < 3)
        return 0;
    if (*p == '`' && memchr(p + k, '`', (size_t)(e - p - k)))
        return 0;                           /* (``` ... ``` on one line is inline code) */
    *ch = *p;
    *len = k;
    return 1;
}

static int hr_at(const Line *l)
{
    const char *p = skip_ws(l->s, l->s + l->n), *e = l->s + l->n;
    if (p >= e || !strchr("-*_", *p))
        return 0;
    char c = *p;
    int k = 0;
    for (; p < e; p++) {
        if (*p == c)
            k++;
        else if (*p != ' ' && *p != '\t')
            return 0;
    }
    return k >= 3;
}

static int table_sep(const Line *l)
{
    const char *p = l->s, *e = l->s + l->n;
    int dash = 0, bar = 0;
    for (; p < e; p++) {
        if (*p == '-')
            dash = 1;
        else if (*p == '|')
            bar = 1;
        else if (!strchr(": \t", *p))
            return 0;
    }
    return dash && bar;
}

/* the cells of a table row */
static void row_cells(const Line *l, Line *cells, size_t *nc, size_t max)
{
    const char *p = skip_ws(l->s, l->s + l->n), *e = l->s + l->n;
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
        e--;
    if (p < e && *p == '|')
        p++;
    if (e > p && e[-1] == '|' && (e - 1 == p || e[-2] != '\\'))
        e--;
    *nc = 0;
    const char *c0 = p;
    int code = 0;
    for (const char *q = p; q <= e && *nc < max; q++) {
        if (q < e && *q == '`')
            code = !code;
        if (q < e && *q == '\\' && q + 1 < e) {
            q++;
            continue;
        }
        if (q == e || (*q == '|' && !code)) {
            const char *a = skip_ws(c0, q), *b = q;
            while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
                b--;
            cells[*nc].s = a;
            cells[*nc].n = (size_t)(b - a);
            (*nc)++;
            c0 = q + 1;
        }
    }
}

static void blocks(const Ctx *c, const Line *L, size_t n, Buf *out, int depth);

static void paragraph(const Ctx *c, const Line *L, size_t n, Buf *out)
{
    buf_adds(out, "<p>");
    for (size_t i = 0; i < n; i++) {
        const char *a = skip_ws(L[i].s, L[i].s + L[i].n), *b = L[i].s + L[i].n;
        while (b > a && (b[-1] == ' ' || b[-1] == '\r'))
            b--;
        if (i)
            buf_adds(out, "<br>\n");
        inline_md(c, a, (size_t)(b - a), out);
    }
    buf_adds(out, "</p>\n");
}

/* A list from L[0] (a marker line) on; returns the lines it took. */
static size_t list_block(const Ctx *c, const Line *L, size_t n, Buf *out, int depth)
{
    int ordered = 0;
    list_marker(&L[0], &ordered);
    size_t base = indent_of(L[0].s, L[0].n);
    buf_adds(out, ordered ? "<ol>\n" : "<ul>\n");
    size_t i = 0;
    while (i < n) {
        int o2 = 0;
        const char *text = list_marker(&L[i], &o2);
        if (!text || indent_of(L[i].s, L[i].n) != base || o2 != ordered)
            break;
        const char *e = L[i].s + L[i].n;
        size_t j = i + 1;                   /* its own lines: more indented, or blank between */
        while (j < n) {
            if (blank(&L[j])) {
                if (j + 1 < n && !blank(&L[j + 1]) && indent_of(L[j + 1].s, L[j + 1].n) > base)
                    { j++; continue; }
                break;
            }
            if (indent_of(L[j].s, L[j].n) <= base)
                break;
            j++;
        }
        int task = 0, checked = 0;
        if (e - text >= 3 && text[0] == '[' && text[2] == ']' &&
            (text + 3 == e || text[3] == ' ')) {
            task = 1;
            checked = text[1] != ' ';
            text += text + 3 < e ? 4 : 3;
        }
        buf_adds(out, task ? "<li class=\"task\">" : "<li>");
        if (task)
            buf_adds(out, checked ? "<input type=\"checkbox\" disabled checked> "
                                  : "<input type=\"checkbox\" disabled> ");
        inline_md(c, text, (size_t)(e - text), out);
        if (j > i + 1) {
            buf_adds(out, "\n");
            blocks(c, L + i + 1, j - i - 1, out, depth + 1);
        }
        buf_adds(out, "</li>\n");
        i = j;
        while (i < n && blank(&L[i]) && i + 1 < n && list_marker(&L[i + 1], &o2) &&
               indent_of(L[i + 1].s, L[i + 1].n) == base)
            i++;                            /* (a blank line between items) */
    }
    buf_adds(out, ordered ? "</ol>\n" : "</ul>\n");
    return i ? i : 1;
}

static void blocks(const Ctx *c, const Line *L, size_t n, Buf *out, int depth)
{
    if (depth > 40) {                       /* (deeply nested: the rest as text) */
        for (size_t i = 0; i < n; i++) {
            pub_escape(out, L[i].s, L[i].n);
            buf_adds(out, "<br>\n");
        }
        return;
    }
    size_t i = 0;
    while (i < n) {
        const Line *l = &L[i];
        if (blank(l)) {
            i++;
            continue;
        }
        char fch;
        size_t flen;
        if (fence_at(l, &fch, &flen)) {
            const char *info = skip_ws(l->s, l->s + l->n) + flen, *ie = l->s + l->n;
            info = skip_ws(info, ie);
            const char *iw = info;
            while (iw < ie && !isspace((unsigned char)*iw))
                iw++;
            buf_adds(out, "<pre><code");
            if (iw > info) {
                buf_adds(out, " class=\"language-");
                pub_escape(out, info, (size_t)(iw - info));
                buf_adds(out, "\"");
            }
            buf_adds(out, ">");
            size_t j = i + 1;
            for (; j < n; j++) {
                char c2;
                size_t l2;
                if (fence_at(&L[j], &c2, &l2) && c2 == fch && l2 >= flen &&
                    skip_ws(skip_ws(L[j].s, L[j].s + L[j].n) + l2, L[j].s + L[j].n) ==
                        L[j].s + L[j].n)
                    break;
                pub_escape(out, L[j].s, L[j].n);
                buf_adds(out, "\n");
            }
            buf_adds(out, "</code></pre>\n");
            i = j < n ? j + 1 : j;
            continue;
        }
        const char *p = skip_ws(l->s, l->s + l->n), *e = l->s + l->n;
        if (e - p >= 4 && !strncmp(p, "<!--", 4)) {     /* a comment is not for the reader */
            size_t j = i;
            while (j < n && !find_close(L[j].s, L[j].s + L[j].n, "-->", 3))
                j++;
            if (j < n) {
                i = j + 1;
                continue;
            }
        }
        if (p < e && *p == '#') {
            size_t lv = 0;
            while (p + lv < e && p[lv] == '#')
                lv++;
            if (lv <= 6 && (p + lv == e || p[lv] == ' ')) {
                const char *t = skip_ws(p + lv, e), *te = e;
                while (te > t && (te[-1] == ' ' || te[-1] == '#' || te[-1] == '\r'))
                    te--;
                char slug[512], tag[8];
                pub_slug(t, (size_t)(te - t), slug, sizeof slug);
                snprintf(tag, sizeof tag, "h%zu", lv);
                buf_adds(out, "<");
                buf_adds(out, tag);
                buf_adds(out, " id=\"");
                buf_adds(out, slug);
                buf_adds(out, "\">");
                inline_md(c, t, (size_t)(te - t), out);
                buf_adds(out, "</");
                buf_adds(out, tag);
                buf_adds(out, ">\n");
                i++;
                continue;
            }
        }
        if (hr_at(l)) {
            buf_adds(out, "<hr>\n");
            i++;
            continue;
        }
        if (p < e && *p == '>') {
            size_t j = i;
            Line inner[256];
            size_t k = 0;
            while (j < n && k < 256) {
                const char *q = skip_ws(L[j].s, L[j].s + L[j].n), *qe = L[j].s + L[j].n;
                if (q >= qe || *q != '>')
                    break;
                q++;
                if (q < qe && *q == ' ')
                    q++;
                inner[k].s = q;
                inner[k].n = (size_t)(qe - q);
                k++;
                j++;
            }
            const char *f = k ? inner[0].s : NULL, *fe = k ? inner[0].s + inner[0].n : NULL;
            if (f && fe - f > 3 && !strncmp(f, "[!", 2) && memchr(f, ']', (size_t)(fe - f))) {
                const char *rb = memchr(f, ']', (size_t)(fe - f));
                char kind[40];
                pub_slug(f + 2, (size_t)(rb - f - 2), kind, sizeof kind);
                const char *title = skip_ws(rb + 1, fe);
                if (title < fe && (*title == '-' || *title == '+'))
                    title = skip_ws(title + 1, fe);
                buf_adds(out, "<div class=\"callout callout-");
                buf_adds(out, kind);
                buf_adds(out, "\"><p class=\"callout-title\">");
                if (title < fe)
                    inline_md(c, title, (size_t)(fe - title), out);
                else
                    pub_escape(out, f + 2, (size_t)(rb - f - 2));
                buf_adds(out, "</p>\n");
                blocks(c, inner + 1, k - 1, out, depth + 1);
                buf_adds(out, "</div>\n");
            } else {
                buf_adds(out, "<blockquote>\n");
                blocks(c, inner, k, out, depth + 1);
                buf_adds(out, "</blockquote>\n");
            }
            i = j > i ? j : i + 1;
            continue;
        }
        int ord;
        if (list_marker(l, &ord)) {
            i += list_block(c, L + i, n - i, out, depth);
            continue;
        }
        if (i + 1 < n && memchr(l->s, '|', l->n) && table_sep(&L[i + 1])) {
            Line cells[64];
            size_t nc, ncol;
            row_cells(l, cells, &ncol, 64);
            buf_adds(out, "<table>\n<thead><tr>");
            for (size_t k = 0; k < ncol; k++) {
                buf_adds(out, "<th>");
                inline_md(c, cells[k].s, cells[k].n, out);
                buf_adds(out, "</th>");
            }
            buf_adds(out, "</tr></thead>\n<tbody>\n");
            size_t j = i + 2;
            for (; j < n && !blank(&L[j]) && memchr(L[j].s, '|', L[j].n); j++) {
                row_cells(&L[j], cells, &nc, 64);
                buf_adds(out, "<tr>");
                for (size_t k = 0; k < ncol; k++) {
                    buf_adds(out, "<td>");
                    if (k < nc)
                        inline_md(c, cells[k].s, cells[k].n, out);
                    buf_adds(out, "</td>");
                }
                buf_adds(out, "</tr>\n");
            }
            buf_adds(out, "</tbody>\n</table>\n");
            i = j;
            continue;
        }
        size_t j = i + 1;                   /* a paragraph: until a blank line or a block */
        for (; j < n; j++) {
            char c2;
            size_t l2;
            int o2;
            const char *q = skip_ws(L[j].s, L[j].s + L[j].n), *qe = L[j].s + L[j].n;
            if (blank(&L[j]) || fence_at(&L[j], &c2, &l2) || hr_at(&L[j]) ||
                (q < qe && (*q == '#' || *q == '>')) || list_marker(&L[j], &o2))
                break;
        }
        paragraph(c, L + i, j - i, out);
        i = j;
    }
}

void pub_render(const char *text, size_t body_off, PubLink link, void *ctx, Buf *out)
{
    Ctx c = { link, ctx };
    const char *s = text + body_off;
    size_t n = 0, cap = 64;
    Line *L = xmalloc(cap * sizeof *L);
    while (*s) {
        const char *e = strchr(s, '\n');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (n == cap) {
            cap *= 2;
            L = xrealloc(L, cap * sizeof *L);
        }
        L[n].s = s;
        L[n].n = l && s[l - 1] == '\r' ? l - 1 : l;
        n++;
        if (!e)
            break;
        s = e + 1;
    }
    blocks(&c, L, n, out, 0);
    free(L);
}

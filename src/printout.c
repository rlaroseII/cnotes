/*
 * A note laid out for paper (printout.h). Plain text, so any printer and
 * any print system takes it: lp and lpr print text as it is, and Windows'
 * Out-Printer too.
 *
 * Every line of the note is read once, left to right; inline marks are
 * dropped without searching ahead for their closers, so a line of lone
 * '*' or '[' costs no more than any other line.
 */
#include "printout.h"
#include "mdtable.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_NEST 8          /* links inside links' words: deeper ones are copied as written */
#define MAX_COLS 64         /* a table's columns: more are joined into the last */

/* ------------------------------------------------------------ text */

/* `s` (n bytes) into `out`, with no control bytes: a tab is a space, the
 * rest (and DEL, and broken UTF-8's lone bytes are kept) are dropped. */
static void add_clean(Buf *out, const char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        size_t k = i;
        while (k < n && (unsigned char)s[k] >= 0x20 && s[k] != 0x7f)
            k++;
        if (k > i)
            buf_add(out, s + i, k - i);
        if (k < n) {
            if (s[k] == '\t')
                buf_add(out, " ", 1);
            k++;
        }
        i = k;
    }
}

static int is_web(const char *u, size_t n)
{
    return (n > 8 && !strncmp(u, "https://", 8)) || (n > 7 && !strncmp(u, "http://", 7)) ||
           (n > 7 && !strncmp(u, "mailto:", 7)) || (n > 6 && !strncmp(u, "ftp://", 6));
}

static int wordch(unsigned char c)
{
    return isalnum(c) || c >= 0x80;
}

/* For each `open` in s (n bytes), where its `close` is, or -1: one pass
 * with a stack, so a line full of brackets costs no more than any other.
 * A backslash escapes the byte after it. */
static long *match_pairs(const char *s, size_t n, char open, char close)
{
    long *m = malloc((n ? n : 1) * sizeof *m), *st = malloc((n ? n : 1) * sizeof *st);
    if (!m || !st)
        abort();
    size_t top = 0;
    for (size_t i = 0; i < n; i++) {
        m[i] = -1;
        if (s[i] == '\\' && i + 1 < n) {
            m[++i] = -1;
        } else if (s[i] == open) {
            st[top++] = (long)i;
        } else if (s[i] == close && top) {
            m[st[--top]] = (long)i;
        }
    }
    free(st);
    return m;
}

static const char *find3(const char *s, const char *e, const char *pat)
{
    for (; s + 3 <= e; s++)
        if (!memcmp(s, pat, 3))
            return s;
    return NULL;
}

static const char *find2(const char *s, const char *e, const char *pat)
{
    for (const char *p = s; p + 1 < e; p++)
        if (p[0] == pat[0] && p[1] == pat[1])
            return p;
    return NULL;
}

/* [[target#heading|words]]: the words, or the target ("Note > Heading"). */
static void wiki_words(Buf *out, const char *in, size_t n)
{
    const char *bar = memchr(in, '|', n);
    if (bar) {
        add_clean(out, bar + 1, n - (size_t)(bar - in) - 1);
        return;
    }
    const char *hash = memchr(in, '#', n);
    size_t nl = hash ? (size_t)(hash - in) : n;
    add_clean(out, in, nl);
    if (hash && hash + 1 < in + n && hash[1] != '^') {
        if (nl)
            buf_adds(out, " > ");
        add_clean(out, hash + 1, n - nl - 1);
    }
}

/*
 * One line's inline Markdown as words: emphasis, highlight and strike marks
 * dropped, code as its text, links as their words (a web link's address
 * after them, in parentheses), embeds and images in brackets. `depth`: how
 * deep inside links' words this is.
 */
static void inline_text(Buf *out, const char *s, size_t n, int depth)
{
    const char *e = s + n, *p = s;
    if (depth > MAX_NEST) {
        add_clean(out, s, n);
        return;
    }
    long *brk = NULL, *par = NULL;          /* matching [ ] and ( ), made when needed */
    const char *no_wiki = e + 1, *no_pct = e + 1;   /* "]]" or "%%" not found from here on */
    const char *no_tick[64];                /* a run of k backticks has no closer from here */
    for (int k = 0; k < 64; k++)
        no_tick[k] = e + 1;
    while (p < e) {
        const char *run = p;                /* plain text up to the next mark */
        while (p < e && !strchr("\\`[!*_~=%", *p))
            p++;
        add_clean(out, run, (size_t)(p - run));
        if (p >= e)
            break;
        char c = *p;
        if (c == '\\' && p + 1 < e && ispunct((unsigned char)p[1])) {
            add_clean(out, p + 1, 1);
            p += 2;
        } else if (c == '`') {
            size_t k = 0;
            while (p + k < e && p[k] == '`')
                k++;
            const char *q = p + k, *end = NULL;
            if (k < 64 && p < no_tick[k]) {
                while (q < e) {             /* the next run of exactly k closes it */
                    if (*q != '`') {
                        q++;
                        continue;
                    }
                    size_t r = 0;
                    while (q + r < e && q[r] == '`')
                        r++;
                    if (r == k) {
                        end = q;
                        break;
                    }
                    q += r;
                }
                if (!end)
                    no_tick[k] = p;
            }
            if (!end) {
                add_clean(out, p, k);
                p += k;
                continue;
            }
            add_clean(out, p + k, (size_t)(end - p - k));
            p = end + k;
        } else if (c == '!' && p + 2 < e && p[1] == '[' && p[2] == '[') {
            const char *q = p + 3 < no_wiki ? find2(p + 3, e, "]]") : NULL;
            if (!q && p + 3 < no_wiki)
                no_wiki = p + 3;
            if (!q) {
                add_clean(out, p, 1);
                p++;
                continue;
            }
            buf_adds(out, "[");
            wiki_words(out, p + 3, (size_t)(q - p - 3));
            buf_adds(out, "]");
            p = q + 2;
        } else if (c == '[' && p + 1 < e && p[1] == '[') {
            const char *q = p + 2 < no_wiki ? find2(p + 2, e, "]]") : NULL;
            if (!q && p + 2 < no_wiki)
                no_wiki = p + 2;
            if (!q) {
                add_clean(out, p, 2);
                p += 2;
                continue;
            }
            wiki_words(out, p + 2, (size_t)(q - p - 2));
            p = q + 2;
        } else if (c == '[' || (c == '!' && p + 1 < e && p[1] == '[')) {
            int img = c == '!';
            if (!brk) {
                brk = match_pairs(s, n, '[', ']');
                par = match_pairs(s, n, '(', ')');
            }
            const char *open = p + img;
            long cb = brk[open - s];
            const char *close = cb >= 0 ? s + cb : NULL;
            const char *url = close && close + 1 < e && close[1] == '(' ? close + 1 : NULL;
            long cp = url ? par[url - s] : -1;
            const char *uend = cp >= 0 ? s + cp : NULL;
            if (!uend) {
                add_clean(out, p, (size_t)(1 + img));
                p += 1 + img;
                continue;
            }
            const char *u = url + 1;
            size_t ul = (size_t)(uend - u);
            while (ul && *u == ' ')
                u++, ul--;
            size_t sp = 0;                  /* [w](url "title"): the address alone */
            while (sp < ul && u[sp] != ' ')
                sp++;
            ul = sp;
            if (ul >= 2 && u[0] == '<' && u[ul - 1] == '>')
                u++, ul -= 2;
            if (img) {
                buf_adds(out, "[");
                if (close > open + 1)
                    inline_text(out, open + 1, (size_t)(close - open - 1), depth + 1);
                else
                    add_clean(out, u, ul);
                buf_adds(out, "]");
            } else {
                size_t before = out->len;
                inline_text(out, open + 1, (size_t)(close - open - 1), depth + 1);
                size_t wl = out->len - before;
                if (is_web(u, ul) && !(wl == ul && !memcmp(out->s + before, u, ul))) {
                    buf_adds(out, wl ? " (" : "");
                    add_clean(out, u, ul);
                    buf_adds(out, wl ? ")" : "");
                }
            }
            p = uend + 1;
        } else if (c == '*' || c == '_' || c == '~' || c == '=') {
            size_t k = 0;
            while (p + k < e && p[k] == c)
                k++;
            unsigned char before = p > s ? (unsigned char)p[-1] : ' ';
            unsigned char after = p + k < e ? (unsigned char)p[k] : ' ';
            int left = !isspace(after), right = !isspace(before);
            int drop;
            if (c == '_')                   /* snake_case stays */
                drop = (left || right) && !(wordch(before) && wordch(after));
            else if (c == '*')
                drop = left || right;
            else                            /* ~~strike~~, ==highlight==: pairs only */
                drop = k >= 2 && (left || right);
            if (!drop)
                add_clean(out, p, k);
            p += k;
        } else if (c == '%' && p + 1 < e && p[1] == '%') {
            const char *q = p + 2 < no_pct ? find2(p + 2, e, "%%") : NULL;
            if (!q && p + 2 < no_pct)       /* %% a comment %% (to the end without one) */
                no_pct = p + 2;
            p = q ? q + 2 : e;
        } else {
            add_clean(out, p, 1);
            p++;
        }
    }
    free(brk);
    free(par);
}

/* ------------------------------------------------------------ wrapping */

/* `text` wrapped to `width` columns: the first line after `first`, the
 * rest after `rest` (both counted in the width). A word longer than a line
 * is broken. Every line ends in '\n'. */
static void wrap(Buf *out, const char *text, int width, const char *first, const char *rest)
{
    const char *lead = first;
    int lw = mdt_cells(first, strlen(first)), avail = width - lw;
    if (avail < 10)
        avail = 10;
    Buf line = {0};
    int col = 0;
    const char *p = text;
    for (;;) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        size_t wn = strcspn(p, " ");
        int ww = mdt_cells(p, wn);
        if (col && col + 1 + ww > avail) {  /* the next line */
            buf_adds(out, lead);
            buf_add(out, line.s, line.len);
            buf_adds(out, "\n");
            line.len = 0;
            col = 0;
            lead = rest;
            lw = mdt_cells(rest, strlen(rest));
            avail = width - lw < 10 ? 10 : width - lw;
        }
        if (col) {
            buf_adds(&line, " ");
            col++;
        }
        while (ww > avail - col) {          /* longer than a line: broken at the edge */
            size_t take = 0;
            int cells = 0;
            while (take < wn) {
                unsigned cp;
                size_t cl = utf8_decode(p + take, &cp);
                if (!cl)
                    cl = 1;
                int cw = mdt_cells(p + take, cl);
                if (cells + cw > avail - col && (col || take))
                    break;
                take += cl;
                cells += cw;
            }
            buf_add(&line, p, take);
            buf_adds(out, lead);
            buf_add(out, line.s, line.len);
            buf_adds(out, "\n");
            line.len = 0;
            col = 0;
            lead = rest;
            lw = mdt_cells(rest, strlen(rest));
            avail = width - lw < 10 ? 10 : width - lw;
            p += take;
            wn -= take;
            ww -= cells;
        }
        buf_add(&line, p, wn);
        col += ww;
        p += wn;
    }
    if (col || out->len == 0 || lead == first) {
        buf_adds(out, lead);
        buf_add(out, line.s ? line.s : "", line.len);
        buf_adds(out, "\n");
    }
    buf_free(&line);
}

/* "abc" with trailing spaces taken off (in place, by length). */
static size_t rtrim(const char *s, size_t n)
{
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        n--;
    return n;
}

static void rule(Buf *out, char c, int n)
{
    for (int i = 0; i < n; i++)
        buf_add(out, &c, 1);
    buf_adds(out, "\n");
}

/* ------------------------------------------------------------ tables */

typedef struct {
    char *cell[MAX_COLS];
    int n;
} Row;

static int is_delim_row(const char *s, size_t n, int *cols, char align[MAX_COLS])
{
    size_t i = 0;
    int c = 0, dashes = 0;
    while (i < n && s[i] == ' ')
        i++;
    if (i < n && s[i] == '|')
        i++;
    while (i < n) {
        while (i < n && s[i] == ' ')
            i++;
        if (i >= n)
            break;
        int l = 0, r = 0, d = 0;
        if (s[i] == ':')
            l = 1, i++;
        while (i < n && s[i] == '-')
            d++, i++;
        if (i < n && s[i] == ':')
            r = 1, i++;
        while (i < n && s[i] == ' ')
            i++;
        if (!d || (i < n && s[i] != '|'))
            return 0;
        if (c < MAX_COLS)
            align[c] = l && r ? 'c' : r ? 'r' : 'l';
        c++;
        dashes += d;
        if (i < n)
            i++;                            /* the '|' */
    }
    *cols = c;
    return c > 0 && dashes > 0;
}

/* A row's cells, laid out as words; `cols` of them (more join the last). */
static void split_row(const char *s, size_t n, int cols, Row *r)
{
    size_t i = 0;
    while (i < n && s[i] == ' ')
        i++;
    if (i < n && s[i] == '|')
        i++;
    n = rtrim(s, n);
    if (n > i && s[n - 1] == '|' && !(n >= 2 && s[n - 2] == '\\'))
        n--;
    r->n = 0;
    Buf cell = {0};
    for (;;) {
        size_t st = i;
        while (i < n && !(s[i] == '|' && !(i > st && s[i - 1] == '\\')))
            i++;
        Buf raw = {0};
        for (size_t k = st; k < i; k++)     /* \| is a | in the cell */
            if (!(s[k] == '\\' && k + 1 < i && s[k + 1] == '|'))
                buf_add(&raw, s + k, 1);
        cell.len = 0;
        if (raw.len)
            inline_text(&cell, raw.s, raw.len, 0);
        buf_free(&raw);
        size_t a = 0, b = cell.len;
        while (a < b && cell.s[a] == ' ')
            a++;
        while (b > a && cell.s[b - 1] == ' ')
            b--;
        char *text = xstrndup(cell.s ? cell.s + a : "", b - a);
        if (r->n < cols) {
            r->cell[r->n++] = text;
        } else {                            /* past the header's columns: in the last */
            char *last = r->cell[cols - 1];
            Buf j = {0};
            buf_adds(&j, last);
            buf_adds(&j, " | ");
            buf_adds(&j, text);
            free(last);
            free(text);
            r->cell[cols - 1] = buf_take(&j);
        }
        if (i >= n)
            break;
        i++;
    }
    buf_free(&cell);
    while (r->n < cols)
        r->cell[r->n++] = xstrdup("");
}

static int longest_word(const char *s)
{
    int best = 0;
    while (*s) {
        while (*s == ' ')
            s++;
        size_t n = strcspn(s, " ");
        int w = mdt_cells(s, n);
        if (w > best)
            best = w;
        s += n;
    }
    return best;
}

/* A cell's text in lines of `w` columns. */
static void cell_lines(const char *text, int w, StrVec *lines)
{
    Buf b = {0};
    wrap(&b, text, w, "", "");
    const char *p = b.s ? b.s : "";
    while (*p) {
        size_t n = strcspn(p, "\n");
        sv_push(lines, xstrndup(p, n));
        p += n + (p[n] == '\n');
    }
    if (!lines->len)
        sv_push(lines, xstrdup(""));
    buf_free(&b);
}

static void pad(Buf *out, int n)
{
    for (int i = 0; i < n; i++)
        buf_adds(out, " ");
}

static void table_out(Buf *out, Row *rows, int nrows, int cols, const char *align, int width)
{
    int nat[MAX_COLS], word[MAX_COLS], w[MAX_COLS];
    for (int c = 0; c < cols; c++) {
        nat[c] = word[c] = 1;
        for (int r = 0; r < nrows; r++) {
            int cw = mdt_cells(rows[r].cell[c], strlen(rows[r].cell[c]));
            int lw = longest_word(rows[r].cell[c]);
            nat[c] = cw > nat[c] ? cw : nat[c];
            word[c] = lw > word[c] ? lw : word[c];
        }
    }
    int room = width - 3 * (cols - 1), sum = 0, wsum = 0;
    for (int c = 0; c < cols; c++)
        sum += nat[c], wsum += word[c];
    if (sum <= room) {                      /* as written */
        memcpy(w, nat, sizeof w);
    } else if (wsum <= room) {              /* each its longest word, the rest shared */
        long extra = room - wsum, want = sum - wsum;
        for (int c = 0; c < cols; c++)
            w[c] = word[c] + (int)(want ? extra * (nat[c] - word[c]) / want : 0);
    } else {                                /* even shares, words broken */
        int share = room / cols < 4 ? 4 : room / cols;
        for (int c = 0; c < cols; c++)
            w[c] = nat[c] < share ? nat[c] : share;
    }
    for (int r = 0; r < nrows; r++) {
        StrVec cl[MAX_COLS];
        size_t height = 1;
        for (int c = 0; c < cols; c++) {
            memset(&cl[c], 0, sizeof cl[c]);
            cell_lines(rows[r].cell[c], w[c], &cl[c]);
            if (cl[c].len > height)
                height = cl[c].len;
        }
        for (size_t h = 0; h < height; h++) {
            Buf line = {0};
            for (int c = 0; c < cols; c++) {
                const char *t = h < cl[c].len ? cl[c].items[h] : "";
                int tw = mdt_cells(t, strlen(t)), gap = w[c] - tw;
                gap = gap < 0 ? 0 : gap;
                if (c)
                    buf_adds(&line, " | ");
                int lpad = align[c] == 'r' ? gap : align[c] == 'c' ? gap / 2 : 0;
                pad(&line, lpad);
                buf_adds(&line, t);
                if (c < cols - 1)
                    pad(&line, gap - lpad);
            }
            buf_add(out, line.s, rtrim(line.s, line.len));
            buf_adds(out, "\n");
            buf_free(&line);
        }
        if (r == 0) {                       /* under the header */
            for (int c = 0; c < cols; c++) {
                if (c)
                    buf_adds(out, "-+-");
                for (int k = 0; k < w[c]; k++)
                    buf_adds(out, "-");
            }
            buf_adds(out, "\n");
        }
        for (int c = 0; c < cols; c++)
            sv_free(&cl[c]);
    }
}

/* ------------------------------------------------------------ blocks */

typedef struct {
    Buf *out;
    int width;
    int blank;              /* the last line written was blank (or nothing yet) */
} Out;

static void blank_line(Out *o)
{
    if (!o->blank)
        buf_adds(o->out, "\n");
    o->blank = 1;
}

static size_t indent_of(const char *s, size_t n, size_t *bytes)
{
    size_t cols = 0, i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) {
        cols += s[i] == '\t' ? 4 - cols % 4 : 1;
        i++;
    }
    *bytes = i;
    return cols;
}

/* `- `, `* `, `+ `, `1. ` or `1) `: its length (with the space after), or 0. */
static size_t list_marker(const char *s, size_t n, int *ordered)
{
    if (n >= 2 && strchr("-*+", s[0]) && (s[1] == ' ' || s[1] == '\t')) {
        *ordered = 0;
        return 2;
    }
    size_t d = 0;
    while (d < n && d < 9 && isdigit((unsigned char)s[d]))
        d++;
    if (d && d + 1 < n && (s[d] == '.' || s[d] == ')') && (s[d + 1] == ' ' || s[d + 1] == '\t')) {
        *ordered = 1;
        return d + 2;
    }
    if (n == 1 && strchr("-*+", s[0])) {
        *ordered = 0;
        return 1;
    }
    return 0;
}

static int is_rule(const char *s, size_t n)
{
    char c = 0;
    int k = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == ' ')
            continue;
        if (!c && strchr("-*_", s[i]))
            c = s[i];
        if (s[i] != c)
            return 0;
        k++;
    }
    return k >= 3;
}

/* A line's ^block-id at its end, taken off (its length without it). */
static size_t drop_block_id(const char *s, size_t n)
{
    size_t i = n;
    while (i && (isalnum((unsigned char)s[i - 1]) || s[i - 1] == '-'))
        i--;
    if (i < n && i >= 2 && s[i - 1] == '^' && s[i - 2] == ' ')
        return rtrim(s, i - 2);
    return n;
}

/* One line of words (a paragraph's, a quote's, a list item's) wrapped. */
static void words_out(Out *o, const char *s, size_t n, const char *first, const char *rest)
{
    Buf w = {0};
    inline_text(&w, s, drop_block_id(s, n), 0);
    buf_add(&w, "", 0);
    wrap(o->out, w.s, o->width, first, rest);
    buf_free(&w);
    o->blank = 0;
}

typedef struct {
    const char *s;
    size_t n;
    size_t no;              /* its line in the file, 1-based */
} Line;

int printout_range(const char *s, size_t *from, size_t *to)
{
    char *end = NULL;
    if (!s || !isdigit((unsigned char)*s))
        return -1;
    unsigned long a = strtoul(s, &end, 10), b = a;
    if (*end == '-') {
        if (!end[1]) {
            b = 0;
            end++;
        } else {
            if (!isdigit((unsigned char)end[1]))
                return -1;
            b = strtoul(end + 1, &end, 10);
        }
    }
    if (*end || a == 0 || (b && b < a) || a > 100000000UL || b > 100000000UL)
        return -1;
    *from = a;
    *to = b;
    return 0;
}

void printout(const char *title, const char *text, size_t body_off, const PrintOpts *po,
              Buf *out)
{
    Out o = { out, po && po->width >= 20 ? po->width : 78, 1 };
    size_t from = po ? po->from : 0, to = po ? po->to : 0;
    if (title && *title) {
        Buf t = {0};
        add_clean(&t, title, strlen(title));
        if (from) {
            char r[64];
            if (to)
                snprintf(r, sizeof r, " (lines %zu-%zu)", from, to);
            else
                snprintf(r, sizeof r, " (from line %zu)", from);
            buf_adds(&t, r);
        }
        buf_add(&t, "", 0);
        wrap(out, t.s, o.width, "", "");
        int tw = mdt_cells(t.s, t.len);
        rule(out, '=', tw < o.width ? tw : o.width);
        buf_free(&t);
        o.blank = 0;
        blank_line(&o);
    }
    /* the lines of the body, numbered as the file's */
    size_t no = 1;
    for (size_t i = 0; i < body_off && text[i]; i++)
        no += text[i] == '\n';
    Line *L = NULL;
    size_t nl = 0, cap = 0;
    for (const char *p = text + body_off; *p; ) {
        size_t n = strcspn(p, "\n");
        if (nl == cap) {
            cap = cap ? cap * 2 : 256;
            L = realloc(L, cap * sizeof *L);
            if (!L)
                abort();
        }
        L[nl++] = (Line){ p, rtrim(p, n), no++ };
        p += n + (p[n] == '\n');
    }
    int fence = 0;                          /* in ``` or ~~~: its mark and length */
    char fch = 0;
    size_t flen = 0;
    int comment = 0;                        /* in a %% comment %% over lines */
#define IN_RANGE(k) (!from || (L[k].no >= from && (!to || L[k].no <= to)))
    for (size_t k = 0; k < nl; k++) {
        const char *s = L[k].s;
        size_t n = L[k].n, ib;
        size_t ind = indent_of(s, n, &ib);
        const char *t = s + ib;
        size_t tn = n - ib;
        int show = IN_RANGE(k);
        if (fence) {
            size_t m = 0;
            while (m < tn && t[m] == fch)
                m++;
            if (m >= flen && m == tn) {
                fence = 0;
                if (show)
                    blank_line(&o);
                continue;
            }
            if (show) {
                Buf c = {0};
                add_clean(&c, s, n);
                buf_add(&c, "", 0);
                wrap(out, c.len ? c.s : "", o.width, "    ", "      ");
                o.blank = 0;
                buf_free(&c);
            }
            continue;
        }
        if (tn >= 4 && !comment && !strncmp(t, "<!--", 4)) {    /* cnotes's own marks, too */
            size_t j = k;
            while (j < nl && !find3(L[j].s, L[j].s + L[j].n, "-->"))
                j++;
            if (j < nl) {
                k = j;
                continue;
            }
        }
        if (comment) {
            const char *q = find2(s, s + n, "%%");
            if (q)
                comment = 0;
            continue;
        }
        if (ind < 4 && tn >= 3 && (t[0] == '`' || t[0] == '~') && t[1] == t[0] && t[2] == t[0]) {
            fch = t[0];
            flen = 0;
            while (flen < tn && t[flen] == fch)
                flen++;
            fence = 1;
            if (show)
                blank_line(&o);
            continue;
        }
        if (tn >= 2 && t[0] == '%' && t[1] == '%' && !find2(t + 2, t + tn, "%%")) {
            comment = 1;                    /* a comment that goes on below */
            continue;
        }
        if (!tn) {
            if (show)
                blank_line(&o);
            continue;
        }
        /* a table: a row, then its delimiter row */
        int cols;
        char align[MAX_COLS];
        if (memchr(t, '|', tn) && k + 1 < nl && is_delim_row(L[k + 1].s, L[k + 1].n, &cols, align)) {
            if (cols > MAX_COLS)
                cols = MAX_COLS;
            size_t end = k + 2;
            while (end < nl && L[end].n && memchr(L[end].s, '|', L[end].n))
                end++;
            Row *rows = calloc(end - k, sizeof *rows);
            if (!rows)
                abort();
            int nr = 0;
            for (size_t r = k; r < end; r++) {
                if (r == k + 1 || (!IN_RANGE(r) && r != k))
                    continue;               /* (the header always, for the columns) */
                split_row(L[r].s, L[r].n, cols, &rows[nr++]);
            }
            int any = 0;
            for (size_t r = k; r < end; r++)
                any |= IN_RANGE(r);
            if (any) {
                blank_line(&o);
                table_out(out, rows, nr, cols, align, o.width);
                o.blank = 0;
                blank_line(&o);
            }
            for (int r = 0; r < nr; r++)
                for (int c = 0; c < rows[r].n; c++)
                    free(rows[r].cell[c]);
            free(rows);
            k = end - 1;
            continue;
        }
        if (!show)
            continue;
        if (ind < 4 && t[0] == '#') {       /* # Heading */
            size_t h = 0;
            while (h < tn && t[h] == '#')
                h++;
            if (h <= 6 && (h == tn || t[h] == ' ')) {
                size_t a = h, b = tn;
                while (a < b && t[a] == ' ')
                    a++;
                while (b > a && t[b - 1] == '#')
                    b--;
                b = rtrim(t, b);
                blank_line(&o);
                Buf w = {0};
                inline_text(&w, t + a, b > a ? b - a : 0, 0);
                buf_add(&w, "", 0);
                wrap(out, w.s, o.width, "", "");
                int hw = mdt_cells(w.s, w.len);
                rule(out, h == 1 ? '=' : '-', hw < o.width ? (hw ? hw : 1) : o.width);
                buf_free(&w);
                o.blank = 0;
                blank_line(&o);
                continue;
            }
        }
        if (ind < 4 && is_rule(t, tn)) {
            blank_line(&o);
            rule(out, '-', o.width);
            o.blank = 0;
            blank_line(&o);
            continue;
        }
        if (ind < 4 && t[0] == '>') {       /* quotes and callouts: behind a bar */
            int depth = 0;
            size_t i = 0;
            while (i < tn && t[i] == '>') {
                depth++;
                i++;
                if (i < tn && t[i] == ' ')
                    i++;
                while (i < tn && t[i] == ' ' && i + 1 < tn && t[i + 1] == '>')
                    i++;
            }
            char bar[64] = "";
            for (int d = 0; d < depth && d < 8; d++)
                strcat(bar, "| ");
            const char *q = t + i;
            size_t qn = tn - i;
            if (qn >= 3 && q[0] == '[' && q[1] == '!') {    /* > [!warning]- Title */
                const char *cl = memchr(q, ']', qn);
                if (cl) {
                    Buf h = {0};
                    for (const char *x = q + 2; x < cl; x++)
                        if ((unsigned char)*x >= 0x20)
                            buf_add(&h, &(char){ (char)toupper((unsigned char)*x) }, 1);
                    const char *rest = cl + 1;
                    while (rest < q + qn && (*rest == '-' || *rest == '+'))
                        rest++;
                    while (rest < q + qn && *rest == ' ')
                        rest++;
                    Buf line = {0};
                    add_clean(&line, h.s ? h.s : "NOTE", h.len ? h.len : 4);
                    if (rest < q + qn) {
                        buf_adds(&line, ": ");
                        buf_add(&line, rest, (size_t)(q + qn - rest));
                    }
                    words_out(&o, line.s, line.len, bar, bar);
                    buf_free(&h);
                    buf_free(&line);
                    continue;
                }
            }
            if (!qn) {
                Buf b = {0};
                buf_add(&b, bar, rtrim(bar, strlen(bar)));
                buf_adds(&b, "\n");
                buf_add(out, b.s, b.len);
                buf_free(&b);
                o.blank = 0;
                continue;
            }
            words_out(&o, q, qn, bar, bar);
            continue;
        }
        int ordered = 0;
        size_t m = list_marker(t, tn, &ordered);
        if (m) {                            /* - item, 1. item, - [ ] task */
            size_t level = ind / 2 > 12 ? 12 : ind / 2;
            char lead[128], rest[128];
            size_t sp = 2 + 2 * level;
            const char *body = t + m;
            size_t bn = tn > m ? tn - m : 0;
            while (bn && *body == ' ')
                body++, bn--;
            char mark[24];
            if (bn >= 3 && body[0] == '[' && body[2] == ']' && (bn == 3 || body[3] == ' ')) {
                snprintf(mark, sizeof mark, "[%c] ", body[1] == ' ' ? ' ' : 'x');
                body += bn > 3 ? 4 : 3;
                bn -= bn > 3 ? 4 : 3;
            } else if (ordered) {
                snprintf(mark, sizeof mark, "%.*s ", (int)(m - 1 < 11 ? m - 1 : 11), t);
            } else {
                snprintf(mark, sizeof mark, "- ");
            }
            snprintf(lead, sizeof lead, "%*s%s", (int)sp, "", mark);
            snprintf(rest, sizeof rest, "%*s", (int)(sp + strlen(mark)), "");
            words_out(&o, body, bn, lead, rest);
            continue;
        }
        if (ind >= 2 && k > 0) {            /* a list item's next lines, under it */
            char rest[64];
            size_t sp = ind > 40 ? 40 : ind;
            snprintf(rest, sizeof rest, "%*s", (int)(sp + 2), "");
            words_out(&o, t, tn, rest, rest);
            continue;
        }
        words_out(&o, t, tn, "", "");       /* a line of a paragraph */
    }
#undef IN_RANGE
    free(L);
    while (out->len >= 2 && out->s[out->len - 1] == '\n' && out->s[out->len - 2] == '\n')
        out->len--;                         /* no blank lines at the end */
    if (out->s)
        out->s[out->len] = '\0';
}

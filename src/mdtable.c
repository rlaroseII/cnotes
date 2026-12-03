/*
 * Markdown tables (GitHub's kind, which Obsidian reads too), laid out for
 * the preview as boxes:
 *
 *   ┌──────┬────────────┐
 *   │ Key  │ Does       │      the header row, bold when drawn
 *   ╞══════╪════════════╡
 *   │ j k  │ move       │
 *   └──────┴────────────┘
 *
 * Columns get the width their widest cell needs; when the table is wider
 * than the preview, the wide columns give way and their cells wrap at
 * spaces (then each row is ruled off from the next, so a row's lines stay
 * together). A table too narrow to draw stays as written.
 */
#define _XOPEN_SOURCE 700                   /* wcwidth */
#include "mdtable.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_COLS 64
#define MIN_COL 4           /* a column narrower than this is not worth drawing */

int mdt_cells(const char *s, size_t n)
{
    int w = 0;
    for (size_t i = 0; i < n; ) {
        unsigned char b = (unsigned char)s[i];
        if (b < 0x80) {
            w++;
            i++;
            continue;
        }
        unsigned cp;
        size_t k = utf8_decode(s + i, &cp);
        if (!k || i + k > n) {
            w++;
            i++;
            continue;
        }
        if (cp >= UTF8_INVALID || cp < 0xA0) {
            w++;
        } else {
            int c = wcwidth((wchar_t)cp);
            w += c < 0 ? 1 : c > 2 ? 2 : c;
        }
        i += k;
    }
    return w;
}

typedef struct {
    size_t lo, hi;          /* the line in disp, without its \n */
    int own;                /* a line of the note itself (not embedded) */
    size_t src;             /* its note offset, if own */
} Line;

typedef struct {
    char *text;             /* trimmed, \| made | */
    size_t src;             /* note offset of its first character */
} Cell;

typedef struct {
    Cell *c;
    int n;
} Row;

static int is_space(char c)
{
    return c == ' ' || c == '\t';
}

/* Does the line have a | that is not escaped? */
static int has_pipe(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\\') {
            i++;
            continue;
        }
        if (s[i] == '|')
            return 1;
    }
    return 0;
}

static int indent_of(const char *s, size_t n)
{
    int in = 0;
    for (size_t i = 0; i < n && is_space(s[i]); i++)
        in += s[i] == '\t' ? 4 : 1;
    return in;
}

static int fence_line(const char *s, size_t n)
{
    size_t i = 0;
    while (i < n && is_space(s[i]))
        i++;
    return n - i >= 3 && (!strncmp(s + i, "```", 3) || !strncmp(s + i, "~~~", 3));
}

/* The cells of a row: split at unescaped |, the outer ones optional. */
static void split_row(const char *s, size_t n, size_t src, Row *r)
{
    size_t lo = 0, hi = n;
    while (lo < hi && is_space(s[lo]))
        lo++;
    while (hi > lo && is_space(s[hi - 1]))
        hi--;
    if (lo < hi && s[lo] == '|')
        lo++;
    if (hi > lo && s[hi - 1] == '|' && !(hi - 1 > lo && s[hi - 2] == '\\'))
        hi--;
    r->c = NULL;
    r->n = 0;
    size_t cap = 0;
    for (size_t at = lo; ; ) {
        size_t e = at;
        while (e < hi && s[e] != '|') {
            if (s[e] == '\\' && e + 1 < hi)
                e++;
            e++;
        }
        if (e > hi)
            e = hi;
        size_t a = at, b = e;
        while (a < b && is_space(s[a]))
            a++;
        while (b > a && is_space(s[b - 1]))
            b--;
        Buf t = {0};
        buf_add(&t, "", 0);
        for (size_t i = a; i < b; i++) {
            if (s[i] == '\\' && i + 1 < b && s[i + 1] == '|')
                continue;                   /* \| is a | in the cell */
            buf_add(&t, s + i, 1);
        }
        if ((size_t)r->n == cap) {
            cap = cap ? cap * 2 : 8;
            r->c = xrealloc(r->c, cap * sizeof *r->c);
        }
        r->c[r->n].text = buf_take(&t);
        r->c[r->n].src = src + a;
        r->n++;
        if (e >= hi)
            break;
        at = e + 1;
    }
}

static void row_free(Row *r)
{
    for (int i = 0; i < r->n; i++)
        free(r->c[i].text);
    free(r->c);
    r->c = NULL;
    r->n = 0;
}

/* A delimiter row: each cell :?-+:?, as many as the header has. Fills
 * align: 0 left, 1 centre, 2 right. */
static int delim_row(const Row *r, int want, int *align)
{
    if (r->n != want)
        return 0;
    for (int i = 0; i < r->n; i++) {
        const char *t = r->c[i].text;
        size_t n = strlen(t);
        int left = n && t[0] == ':', right = n && t[n - 1] == ':';
        size_t a = (size_t)left, b = n - (size_t)right;
        if (b <= a || (left && right && n < 3))
            return 0;
        for (size_t k = a; k < b; k++)
            if (t[k] != '-')
                return 0;
        align[i] = left && right ? 1 : right ? 2 : 0;
    }
    return 1;
}

/* A cell's text in lines of at most w columns: at spaces, and a word too
 * long for the column where it reaches the edge. */
static void wrap_cell(const char *t, int w, StrVec *out)
{
    Buf line = {0};
    int lc = 0;
    for (const char *p = t; *p; ) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        const char *e = p;
        while (*e && *e != ' ')
            e++;
        int wc = mdt_cells(p, (size_t)(e - p));
        if (lc && lc + 1 + wc <= w) {
            buf_add(&line, " ", 1);
            buf_add(&line, p, (size_t)(e - p));
            lc += 1 + wc;
        } else {
            if (lc)
                sv_push(out, buf_take(&line));
            while (wc > w) {                /* a word wider than the column */
                const char *q = p;
                int qc = 0;
                while (q < e) {
                    unsigned cp;
                    size_t k = utf8_decode(q, &cp);
                    if (!k)
                        k = 1;
                    int c = mdt_cells(q, k);
                    if (qc + c > w && qc > 0)
                        break;
                    qc += c;
                    q += k;
                }
                Buf piece = {0};
                buf_add(&piece, p, (size_t)(q - p));
                sv_push(out, buf_take(&piece));
                p = q;
                wc = mdt_cells(p, (size_t)(e - p));
            }
            buf_add(&line, p, (size_t)(e - p));
            lc = wc;
        }
        p = e;
    }
    if (lc || line.len)
        sv_push(out, buf_take(&line));
    buf_free(&line);
}

/* Column widths that fit `avail` (the cells' columns, without the borders
 * and padding), or -1 if they cannot. `nat`: what each column's widest
 * cell needs; `word`: its longest word. As a browser does it: every column
 * at least its longest word if they all fit so, and what is left shared
 * out in proportion to how much more each would like; else the narrow
 * columns keep their width and the wide ones share the rest, breaking
 * words. */
static int fit_columns(const int *nat, const int *word, int n, int avail, int *w)
{
    int sum = 0, least = 0, words = 0;
    for (int i = 0; i < n; i++) {
        sum += nat[i];
        least += nat[i] < MIN_COL ? nat[i] : MIN_COL;
        words += word[i];
        w[i] = nat[i];
    }
    if (sum <= avail)
        return 0;
    if (words <= avail) {
        long want = 0;
        for (int i = 0; i < n; i++)
            want += nat[i] - word[i];
        int left = avail - words;
        for (int i = 0; i < n; i++) {
            w[i] = word[i] + (want ? (int)((long)left * (nat[i] - word[i]) / want) : 0);
            left -= w[i] - word[i];
        }
        for (int i = 0; left > 0 && i < n; i++)    /* (what rounding left over) */
            if (w[i] < nat[i]) {
                w[i]++;
                left--;
                i--;
            }
        return 0;
    }
    if (least > avail)
        return -1;
    int open[MAX_COLS], nopen = n, budget = avail;
    for (int i = 0; i < n; i++)
        open[i] = 1;
    for (int changed = 1; changed && nopen; ) {   /* the narrow ones keep their width */
        changed = 0;
        int fair = budget / nopen;
        for (int i = 0; i < n; i++)
            if (open[i] && nat[i] <= fair) {
                open[i] = 0;
                nopen--;
                budget -= nat[i];
                changed = 1;
            }
    }
    if (!nopen)
        return 0;
    int share = budget / nopen, extra = budget % nopen;
    for (int i = 0; i < n; i++)
        if (open[i]) {
            w[i] = share + (extra > 0);
            extra -= extra > 0;
            if (w[i] < 1)
                return -1;
        }
    return 0;
}

static void rule(Buf *out, const int *w, int n, const char *l, const char *m, const char *r,
                 const char *fill)
{
    buf_add(out, (char[]){ MDT_ROW }, 1);
    buf_adds(out, l);
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < w[i] + 2; k++)
            buf_adds(out, fill);
        buf_adds(out, i + 1 < n ? m : r);
    }
    buf_adds(out, "\n");
}

#define BAR "\xE2\x94\x82"                  /* │ */

/* One row: its lines, each cell in its column. Map pairs: the row's line
 * (at its first line) and each cell. */
static void put_row(Buf *out, IdxVec *map, const Row *r, size_t src, int head, const int *w,
                    const int *align, int n, int *lines_out)
{
    StrVec seg[MAX_COLS];
    int lines = 1;
    for (int i = 0; i < n; i++) {
        memset(&seg[i], 0, sizeof seg[i]);
        if (i < r->n)
            wrap_cell(r->c[i].text, w[i], &seg[i]);
        if ((int)seg[i].len > lines)
            lines = (int)seg[i].len;
    }
    for (int l = 0; l < lines; l++) {
        if (l == 0) {
            iv_push(map, src);
            iv_push(map, out->len);
        }
        buf_add(out, (char[]){ head ? MDT_HEAD : MDT_ROW }, 1);
        buf_adds(out, BAR);
        for (int i = 0; i < n; i++) {
            const char *t = (size_t)l < seg[i].len ? seg[i].items[l] : "";
            int pad = w[i] - mdt_cells(t, strlen(t));
            int before = align[i] == 2 ? pad : align[i] == 1 ? pad / 2 : 0;
            buf_adds(out, " ");
            for (int k = 0; k < before; k++)
                buf_adds(out, " ");
            if (l == 0 && *t && i < r->n && r->c[i].src > src) {
                iv_push(map, r->c[i].src);
                iv_push(map, out->len);
            }
            buf_adds(out, t);
            for (int k = 0; k < pad - before; k++)
                buf_adds(out, " ");
            buf_adds(out, " " BAR);
        }
        buf_adds(out, "\n");
    }
    for (int i = 0; i < n; i++)
        sv_free(&seg[i]);
    *lines_out = lines;
}

/* Lines [first, last] of disp as a table, into out (with map pairs): 1;
 * 0 if it is a table that does not fit, -1 if it is not a table. */
static int lay_table(const char *d, const Line *L, size_t first, size_t last, int width,
                     Buf *out, IdxVec *map)
{
    size_t nrows = last - first + 1;        /* (with the delimiter row) */
    Row *rows = xmalloc(nrows * sizeof *rows);
    memset(rows, 0, nrows * sizeof *rows);
    for (size_t k = 0; k < nrows; k++)
        split_row(d + L[first + k].lo, L[first + k].hi - L[first + k].lo, L[first + k].src,
                  &rows[k]);
    int n = rows[0].n, align[MAX_COLS], nat[MAX_COLS], word[MAX_COLS], w[MAX_COLS], rc = -1;
    if (n < 1 || n > MAX_COLS || !delim_row(&rows[1], n, align))
        goto done;
    rc = 0;
    for (int i = 0; i < n; i++)
        nat[i] = word[i] = 1;
    for (size_t k = 0; k < nrows; k++) {
        if (k == 1)
            continue;
        for (int i = 0; i < n && i < rows[k].n; i++) {
            const char *t = rows[k].c[i].text;
            int c = mdt_cells(t, strlen(t));
            if (c > nat[i])
                nat[i] = c;
            for (const char *p = t; *p; ) {
                size_t l = strcspn(p, " ");
                int wc = mdt_cells(p, l);
                if (wc > word[i])
                    word[i] = wc;
                p += l + (p[l] == ' ');
            }
        }
    }
    if (width < 3 * n + 1 + n || fit_columns(nat, word, n, width - (3 * n + 1), w) != 0)
        goto done;

    /* do any rows wrap? then rule each off from the next */
    int wraps = 0;
    for (size_t k = 2; k < nrows && !wraps; k++)
        for (int i = 0; i < n && i < rows[k].n; i++)
            if (mdt_cells(rows[k].c[i].text, strlen(rows[k].c[i].text)) > w[i])
                wraps = 1;
    int lines;
    rule(out, w, n, "\xE2\x94\x8C", "\xE2\x94\xAC", "\xE2\x94\x90", "\xE2\x94\x80");
    put_row(out, map, &rows[0], L[first].src, 1, w, align, n, &lines);
    iv_push(map, L[first + 1].src);         /* the delimiter row: the line under the header */
    iv_push(map, out->len);
    rule(out, w, n, "\xE2\x95\x9E", "\xE2\x95\xAA", "\xE2\x95\xA1", "\xE2\x95\x90");
    for (size_t k = 2; k < nrows; k++) {
        if (wraps && k > 2)
            rule(out, w, n, "\xE2\x94\x9C", "\xE2\x94\xBC", "\xE2\x94\xA4", "\xE2\x94\x80");
        put_row(out, map, &rows[k], L[first + k].src, 0, w, align, n, &lines);
    }
    rule(out, w, n, "\xE2\x94\x94", "\xE2\x94\xB4", "\xE2\x94\x98", "\xE2\x94\x80");
    rc = 1;
done:
    for (size_t k = 0; k < nrows; k++)
        row_free(&rows[k]);
    free(rows);
    return rc;
}

int mdtable_layout(Buf *disp, IdxVec *map, int width)
{
    const char *d = disp->s ? disp->s : "";
    size_t dlen = disp->s ? disp->len : 0;
    if (!dlen || !memchr(d, '|', dlen))
        return 0;                           /* (no | at all: no tables) */
    Line *L = NULL;
    size_t nl = 0, cap = 0, m = 0;
    for (size_t lo = 0; ; ) {
        const char *e = memchr(d + lo, '\n', dlen - lo);
        size_t hi = e ? (size_t)(e - d) : dlen;
        if (nl == cap) {
            cap = cap ? cap * 2 : 64;
            L = xrealloc(L, cap * sizeof *L);
        }
        L[nl].lo = lo;
        L[nl].hi = hi;
        L[nl].own = 0;
        L[nl].src = 0;
        while (m + 1 < map->len && map->items[m + 1] < lo)
            m += 2;
        if (m + 1 < map->len && map->items[m + 1] == lo) {
            L[nl].own = 1;
            L[nl].src = map->items[m];
        }
        nl++;
        if (!e)
            break;
        lo = hi + 1;
    }

    Buf out = {0};
    IdxVec nmap = {0};
    int tables = 0, done = 0, fence = 0;
    for (size_t i = 0; i < nl; ) {
        const Line *l = &L[i];
        const char *s = d + l->lo;
        size_t n = l->hi - l->lo;
        if (l->own && fence_line(s, n))
            fence = !fence;
        size_t last = 0;
        if (l->own && !fence && !fence_line(s, n) && indent_of(s, n) < 4 && has_pipe(s, n) &&
            i + 1 < nl && L[i + 1].own && has_pipe(d + L[i + 1].lo, L[i + 1].hi - L[i + 1].lo) &&
            !fence_line(d + L[i + 1].lo, L[i + 1].hi - L[i + 1].lo)) {
            last = i + 1;
            while (last + 1 < nl && L[last + 1].own) {
                const Line *b = &L[last + 1];
                const char *bs = d + b->lo;
                size_t bn = b->hi - b->lo, k = 0;
                while (k < bn && is_space(bs[k]))
                    k++;
                if (k == bn || !has_pipe(bs, bn) || fence_line(bs, bn))
                    break;
                last++;
            }
            size_t mark = out.len, mmark = nmap.len;
            int laid = lay_table(d, L, i, last, width, &out, &nmap);
            tables += laid >= 0;
            if (laid > 0) {
                done++;
                if (L[last].hi >= dlen && out.len > mark)
                    out.len--;              /* (the last line had no \n) */
                i = last + 1;
                continue;
            }
            out.len = mark;
            nmap.len = mmark;
        }
        if (l->own) {
            iv_push(&nmap, l->src);
            iv_push(&nmap, out.len);
        }
        buf_add(&out, s, n);
        if (l->hi < dlen)
            buf_add(&out, "\n", 1);
        i++;
    }
    free(L);
    if (!done) {
        buf_free(&out);
        iv_free(&nmap);
        return tables;
    }
    if (out.s)
        out.s[out.len] = '\0';
    else
        buf_add(&out, "", 0);
    buf_free(disp);
    *disp = out;
    iv_free(map);
    *map = nmap;
    return tables;
}

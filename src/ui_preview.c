/*
 * The preview as text to read and copy: wrapping and positions, scrolling,
 * the cursor line, :line picking, selections and kept chunks, and copying
 * what is selected as written in the file.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* Columns for line numbers: the widest number and a space; none in full
 * screen (z), whose point is copying clean text with the mouse. */
int gutter_width(const App *a)
{
    if (!a->numbers || zoomed(a))
        return 0;
    size_t most = 0;
    if (a->trashview) {
        most = line_count(a->trashtext.s ? a->trashtext.s : "");
    } else {
        for (size_t k = 0; k < a->lnum.len; k++)
            if (a->lnum.items[k] > most)
                most = a->lnum.items[k];
    }
    int d = 1;
    for (; most >= 10; most /= 10)
        d++;
    return d + 1;
}

void preview_size(const App *a, int *w, int *h)
{
    int rows, cols;
    screen_size(&rows, &cols);
    if (zoomed(a)) {
        *w = cols;
        *h = rows - 2;              /* a title row and the status bar */
        return;
    }
    Layout L;
    layout(rows, cols, &L);
    *w = L.pv_w - gutter_width(a);
    *h = L.pv_h;
}

/* The file line of preview line k (0: none), and the preview line showing
 * file line `want` (the first at or after it; `last`: at or before it). */
size_t file_line(const App *a, size_t k)
{
    if (a->trashview)
        return k + 1;
    return k < a->lnum.len ? a->lnum.items[k] : 0;
}

/* What the preview shows: the note as drawn, or a note in the trash. */
const char *preview_text(const App *a)
{
    if (a->trashview)
        return a->trashtext.s ? a->trashtext.s : "";
    return a->disp.s ? a->disp.s : "";
}

/*
 * Wrapped row of `stop` in text starting at `s` (preview width `w`), or with
 * stop NULL the total number of rows. Wraps by wrap_break(), as drawing
 * does, so scroll limits and jump-to-match agree with what is drawn.
 */
size_t wrap_row(const char *s, int w, const char *stop)
{
    size_t row = 0;
    int col = 0;
    for (const char *p = s; *p; ) {
        int c;
        size_t n = char_cells(p, &c);
        if (*p == '\r') {
            p += n;
            continue;
        }
        if (*p == '\n') {
            if (p == stop)
                return row;
            row++;
            col = 0;
            p += n;
            continue;
        }
        if (*p == LINKS_EMBED_MARK)         /* drawn as a 2-cell bar */
            c = 2;
        if (*p == PROP_ROW || *p == PROP_NAME_END) {
            if (p == stop)                  /* a property row starts here */
                return row;
            p += n;
            continue;
        }
        int hidden;
        if (wrap_break(s, p, c, col, w, &hidden)) {
            row++;
            col = 0;
        }
        if (p == stop)
            return row;
        col += hidden ? 0 : c;
        p += n;
    }
    return stop ? row : row + 1;
}

/* Where `stop` is drawn: its row (from the top of the text) and column. */
void wrap_pos(const char *s, int w, const char *stop, size_t *row_out, int *col_out)
{
    size_t row = 0;
    int col = 0;
    for (const char *p = s; *p && p < stop; ) {
        int c;
        size_t n = char_cells(p, &c);
        if (*p == '\n') {
            row++;
            col = 0;
        } else if (*p != '\r' && *p != PROP_ROW && *p != PROP_NAME_END) {
            if (*p == LINKS_EMBED_MARK)
                c = 2;
            int hidden;
            if (wrap_break(s, p, c, col, w, &hidden)) {
                row++;
                col = 0;
            }
            col += hidden ? 0 : c;
        }
        p += n;
    }
    if (*stop && *stop != '\n' && *stop != '\r' && *stop != PROP_ROW &&
        *stop != PROP_NAME_END) {
        int c, hidden;                      /* stop itself may start the next row */
        char_cells(stop, &c);
        if (*stop == LINKS_EMBED_MARK)
            c = 2;
        if (wrap_break(s, stop, c, col, w, &hidden)) {
            row++;
            col = 0;
        }
    }
    *row_out = row;
    *col_out = col;
}

/* The text drawn at row `trow` (from the top of the text), column `tcol`:
 * the character there, or the end of that row if the click is past it. */
size_t text_at(const char *s, int w, size_t trow, int tcol)
{
    size_t row = 0, prev = 0;
    int col = 0;
    const char *p = s;
    while (*p) {
        int c;
        size_t n = char_cells(p, &c);
        if (*p == '\n') {
            if (row == trow)
                return (size_t)(p - s);
            row++;
            col = 0;
            p += n;
            continue;
        }
        if (*p == '\r' || *p == PROP_ROW || *p == PROP_NAME_END) {
            p += n;
            continue;
        }
        if (*p == LINKS_EMBED_MARK)
            c = 2;
        int hidden;
        if (wrap_break(s, p, c, col, w, &hidden)) {
            if (row == trow)                /* past the end of a wrapped row */
                return prev;
            row++;
            col = 0;
        }
        if (hidden)
            c = 0;                          /* (a space hidden at the row's end) */
        if (row > trow || (row == trow && c > 0 && col + c > tcol))
            return (size_t)(p - s);
        col += c;
        prev = (size_t)(p - s);
        p += n;
    }
    return (size_t)(p - s);
}

/* Scrolls the preview by `lines` rows (negative: up), staying in range. */
void scroll_rows(App *a, long lines)
{
    int w, h;
    preview_size(a, &w, &h);
    if (w < 1 || h < 1)
        return;
    size_t total = wrap_row(preview_text(a), w, NULL);
    size_t max = total > (size_t)h ? total - (size_t)h : 0;
    long to = (long)a->pscroll + lines;
    a->pscroll = to < 0 ? 0 : (size_t)to > max ? max : (size_t)to;
}

static long page_rows(const App *a)
{
    int w, h;
    preview_size(a, &w, &h);
    return h > 2 ? h - 1 : 1;
}

void scroll_preview(App *a, int dir)
{
    if (current(a) || a->trashview)
        scroll_rows(a, dir * page_rows(a));
}

/* Logical lines of the preview text: where line k starts, and how many. */
static const char *line_at(const char *s, size_t k)
{
    for (; k > 0 && *s; s++)
        if (*s == '\n')
            k--;
    return s;
}

size_t line_count(const char *s)
{
    size_t n = 1;
    for (; *s; s++)
        n += *s == '\n' && s[1];
    return n;
}

/* The screen rows (counted from the top of the text) that line k takes. */
void line_rows(const App *a, size_t k, size_t *first, size_t *last)
{
    int w, h;
    preview_size(a, &w, &h);
    const char *t = preview_text(a), *ls = line_at(t, k), *le = strchr(ls, '\n');
    *first = wrap_row(t, w > 0 ? w : 1, ls);
    *last = le ? wrap_row(t, w > 0 ? w : 1, le) : wrap_row(t, w > 0 ? w : 1, NULL);
    if (*last < *first)
        *last = *first;
}

/* Keeps the cursor line on screen. */
static void show_cursor_line(App *a)
{
    int w, h;
    preview_size(a, &w, &h);
    if (w < 1 || h < 1)
        return;
    size_t top, bottom;
    line_rows(a, a->cur, &top, &bottom);
    if (top < a->pscroll)
        a->pscroll = top;
    else if (bottom >= a->pscroll + (size_t)h)
        a->pscroll = bottom - (size_t)h + 1;
}

/* The cursor on the first line on screen: where it starts on entering. */
void cursor_to_top(App *a)
{
    int w, h;
    preview_size(a, &w, &h);
    const char *t = preview_text(a);
    size_t n = line_count(t), k = 0;
    while (k + 1 < n && wrap_row(t, w > 0 ? w : 1, line_at(t, k + 1)) <= a->pscroll)
        k++;
    a->cur = k;
}

static void move_cursor(App *a, long by)
{
    size_t n = line_count(preview_text(a));
    long c = (long)a->cur + by;
    a->cur = c < 0 ? 0 : (size_t)c >= n ? n - 1 : (size_t)c;
    show_cursor_line(a);
}

/* The text between offsets [lo, hi) of the preview, without the marks the
 * preview uses for embeds and properties. */
static char *clean_text(const char *lo, const char *hi)
{
    Buf b = {0};
    for (const char *p = lo; p < hi; p++)
        if (*p != LINKS_EMBED_MARK && *p != PROP_ROW && *p != PROP_NAME_END)
            buf_add(&b, p, 1);
    if (!b.s)
        buf_add(&b, "", 0);
    return buf_take(&b);
}

/* The preview lines that show file lines from..to (*first..*last). Returns
 * 0, or -1 if the note has no such line (*most: how many it has). */
static int map_lines(const App *a, long from, long to, size_t *first, size_t *last,
                     size_t *most)
{
    size_t n = line_count(preview_text(a));
    *first = *last = (size_t)-1;
    *most = 0;
    for (size_t k = 0; k < n; k++) {
        size_t l = file_line(a, k);
        if (l > *most)
            *most = l;
        if (l && l >= (size_t)from && *first == (size_t)-1)
            *first = k;
        if (l && l <= (size_t)to)
            *last = k;
    }
    if (*first == (size_t)-1 || (size_t)from > *most)
        return -1;
    if (*last == (size_t)-1 || *last < *first)
        *last = *first;
    return 0;
}

/* Keeps the chunk lo..hi for y, or drops it if it is already kept. */
static int toggle_kept(App *a, size_t lo, size_t hi)
{
    for (size_t i = 0; i + 1 < a->kept.len; i += 2)
        if (a->kept.items[i] == lo && a->kept.items[i + 1] == hi) {
            memmove(a->kept.items + i, a->kept.items + i + 2,
                    (a->kept.len - i - 2) * sizeof *a->kept.items);
            a->kept.len -= 2;
            return 0;
        }
    iv_push(&a->kept, lo);
    iv_push(&a->kept, hi);
    return 1;
}

/* +: keeps the selection (or the cursor line) as a chunk for y, so several
 * pieces of the note can be copied at once. */
static void keep_chunk(App *a)
{
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    a->selecting = 0;
    int added = toggle_kept(a, lo, hi);
    size_t n = a->kept.len / 2;
    if (added)
        snprintf(a->msg, sizeof a->msg, "%zu chunk%s kept: v selects another, + keeps it, "
                 "y copies them all", n, n == 1 ? "" : "s");
    else
        snprintf(a->msg, sizeof a->msg, "chunk dropped: %zu kept", n);
}

/* :20 jumps to line 20; :5-15 (or :5,15) selects lines 5 to 15; several,
 * like :5-15 20-25 40, are kept as chunks for y. Numbers are the file's. */
void goto_lines(App *a, const char *spec)
{
    long from[32], to[32];
    int n = 0;
    const char *p = spec;
    for (;;) {
        while (*p == ' ' || *p == ':')
            p++;
        if (!*p)
            break;
        char *end;
        if (n == 32 || !isdigit((unsigned char)*p))
            goto bad;
        from[n] = to[n] = strtol(p, &end, 10);
        const char *q = end;
        while (*q == ' ')
            q++;
        if (*q == '-' || *q == ',') {
            q++;
            while (*q == ' ')
                q++;
            if (!isdigit((unsigned char)*q))
                goto bad;
            to[n] = strtol(q, &end, 10);
        }
        if (from[n] < 1 || to[n] < from[n] || (*end && *end != ' '))
            goto bad;
        p = end;
        n++;
    }
    if (n == 0)
        goto bad;
    size_t first[32], last[32], most;
    for (int i = 0; i < n; i++)
        if (map_lines(a, from[i], to[i], &first[i], &last[i], &most) < 0) {
            snprintf(a->msg, sizeof a->msg, "the note has %zu line%s", most, most == 1 ? "" : "s");
            return;
        }
    a->focus = FOCUS_PREVIEW;
    a->selecting = 0;
    if (n > 1) {                            /* several: keep them all */
        a->kept.len = 0;
        Buf m = {0};
        for (int i = 0; i < n; i++) {
            toggle_kept(a, first[i], last[i]);
            char r[48];
            snprintf(r, sizeof r, to[i] > from[i] ? "%s%ld-%ld" : "%s%ld", i ? ", " : "",
                     from[i], to[i]);
            buf_adds(&m, r);
        }
        a->cur = first[0];
        show_cursor_line(a);
        snprintf(a->msg, sizeof a->msg, "kept lines %s: y copies them", m.s);
        buf_free(&m);
        return;
    }
    if (to[0] == from[0]) {
        a->cur = first[0];
        show_cursor_line(a);
        return;
    }
    a->selecting = 1;
    a->sel_anchor = first[0];
    a->cur = last[0];
    show_cursor_line(a);
    size_t top, bottom;                     /* and the start in view too, if it fits */
    line_rows(a, first[0], &top, &bottom);
    int w, h;
    preview_size(a, &w, &h);
    size_t lt, lb;
    line_rows(a, last[0], &lt, &lb);
    if (lb - top < (size_t)h)
        a->pscroll = top < a->pscroll ? top : a->pscroll;
    snprintf(a->msg, sizeof a->msg, "lines %ld-%ld selected: y copies them", from[0], to[0]);
    return;
bad:
    snprintf(a->msg, sizeof a->msg, "type a line, like 20, lines, like 5-15, or several, like 5-15 40");
}

/* The text of preview lines lo..hi, taken from the file: the frontmatter
 * as written, not the properties table. Only embedded text is taken as
 * shown. Describes it in `what`. */
static char *chunk_text(const App *a, const char *file, size_t lo, size_t hi,
                        char *what, size_t wn)
{
    size_t fl = 0, fh = 0;
    for (size_t k = lo; k <= hi; k++) {
        size_t l = file_line(a, k);
        if (l && (!fl || l < fl))
            fl = l;
        if (l > fh)
            fh = l;
    }
    if (fl) {
        const char *s = line_at(file, fl - 1), *e = line_at(file, fh);
        if (fl == fh)
            snprintf(what, wn, "line %zu", fl);
        else
            snprintf(what, wn, "lines %zu-%zu", fl, fh);
        return xstrndup(s, (size_t)(e - s));
    }
    const char *t = preview_text(a);        /* only embedded text */
    snprintf(what, wn, "%zu embedded line%s", hi - lo + 1, hi > lo ? "s" : "");
    return clean_text(line_at(t, lo), line_at(t, hi + 1));
}

static int cmp_pair(const void *x, const void *y)
{
    const size_t *p = x, *q = y;
    return p[0] < q[0] ? -1 : p[0] > q[0] ? 1 : p[1] < q[1] ? -1 : p[1] > q[1];
}

/* y: copies the kept chunks (and the selection), top to bottom with a blank
 * line between them; or the selected lines; or the whole note as it is in
 * its file. */
void copy_preview(App *a)
{
    const char *file = a->trashview ? preview_text(a) : current(a) ? current(a)->text : NULL;
    if (!file)
        return;
    char *text;
    char what[160];
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    if (a->kept.len) {
        IdxVec c = {0};
        for (size_t i = 0; i < a->kept.len; i++)
            iv_push(&c, a->kept.items[i]);
        if (a->selecting) {
            iv_push(&c, lo);
            iv_push(&c, hi);
        }
        qsort(c.items, c.len / 2, 2 * sizeof *c.items, cmp_pair);
        size_t m = 0;                       /* overlapping chunks become one */
        for (size_t i = 0; i < c.len; i += 2) {
            if (m && c.items[i] <= c.items[m - 1]) {
                if (c.items[i + 1] > c.items[m - 1])
                    c.items[m - 1] = c.items[i + 1];
                continue;
            }
            c.items[m++] = c.items[i];
            c.items[m++] = c.items[i + 1];
        }
        Buf b = {0}, d = {0};
        for (size_t i = 0; i < m; i += 2) {
            char w[64];
            char *t = chunk_text(a, file, c.items[i], c.items[i + 1], w, sizeof w);
            if (i)
                buf_adds(&b, "\n");         /* a blank line between chunks */
            buf_adds(&b, t);
            if (!b.len || b.s[b.len - 1] != '\n')
                buf_adds(&b, "\n");
            free(t);
            buf_adds(&d, i ? ", " : "");
            buf_adds(&d, w);
        }
        snprintf(what, sizeof what, "%zu chunk%s (%s)", m / 2, m > 2 ? "s" : "", d.s);
        text = buf_take(&b);
        buf_free(&d);
        iv_free(&c);
        a->kept.len = 0;
        a->selecting = 0;
    } else if (a->selecting) {
        text = chunk_text(a, file, lo, hi, what, sizeof what);
        a->selecting = 0;
    } else {
        text = xstrdup(file);
        size_t n = line_count(text);
        snprintf(what, sizeof what, "the note (%zu line%s)", n, n == 1 ? "" : "s");
    }
    const char *via = "";
    int rc = copy_text(a, text, &via);
    if (rc < 0)
        snprintf(a->msg, sizeof a->msg, "copy failed: '%s' did not work", a->set->clipboard);
    else if (rc > 0)
        snprintf(a->msg, sizeof a->msg, "copied %s via %s; if pasting gives nothing, %s",
                 what, via, clip_hint());
    else
        snprintf(a->msg, sizeof a->msg, "copied %s (%s)", what, via);
    free(text);
}

/* Keys while the preview has the focus (or fills the window). Returns 1 if
 * the key was handled here. The arrow keys move the cursor line, and the
 * text scrolls to keep it in view. */
int key_preview(App *a, int ch)
{
    size_t n = line_count(preview_text(a));
    switch (ch) {
    case 'j': case KEY_DOWN:    move_cursor(a, 1); return 1;
    case 'k': case KEY_UP:      move_cursor(a, -1); return 1;
    case ' ': case KEY_NPAGE:
        scroll_rows(a, page_rows(a));
        move_cursor(a, page_rows(a));
        return 1;
    case KEY_PPAGE:
        scroll_rows(a, -page_rows(a));
        move_cursor(a, -page_rows(a));
        return 1;
    case CTRL('d'):             move_cursor(a, page_rows(a) / 2 + 1); return 1;
    case CTRL('u'):             move_cursor(a, -(page_rows(a) / 2 + 1)); return 1;
    case 'g': case KEY_HOME:
        a->cur = 0;
        a->pscroll = 0;
        return 1;
    case 'G': case KEY_END:
        a->cur = n - 1;
        scroll_rows(a, 1L << 30);
        return 1;
    case 'v':
        if (a->selecting) {
            a->selecting = 0;
        } else {
            a->selecting = 1;
            a->sel_anchor = a->cur;
        }
        return 1;
    case ':':
        a->mode = MODE_GOTO;
        a->input[0] = '\0';
        a->tabhint[0] = '\0';
        return 1;
    case 'y':
        copy_preview(a);
        return 1;
    case '+':
        keep_chunk(a);
        return 1;
    case '!':
        ask_run(a);
        return 1;
    case 'z':
        a->zoom = !a->zoom;
        show_cursor_line(a);
        return 1;
    case 27: case KEY_LEFT: case 'h':
        if (a->selecting)
            a->selecting = 0;               /* Esc first drops the selection */
        else if (a->kept.len) {
            a->kept.len = 0;                /* then the kept chunks */
            snprintf(a->msg, sizeof a->msg, "kept chunks cleared");
        }
        else if (a->zoom)
            a->zoom = 0;
        else
            a->focus = FOCUS_LIST;
        return 1;
    default:
        return 0;
    }
}

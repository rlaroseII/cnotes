/*
 * ?: Help. The topics down the left, the selected one's card on the right:
 * examples of what to write in a note, what to type at / and :, and the
 * keys (help.h; written in docs/HELP.md). It looks the same wherever ? is
 * pressed, and opens on the topic shown last.
 *
 *   j/k, arrows   move: through the topics, or the card's examples
 *   Tab, -> <-    between the topics and the card (Enter on a topic too)
 *   /             filter the topics and examples as you type
 *   Enter         use the example: note text asks which note (a new
 *                 one, or one that exists), a search is searched for,
 *                 anything else is copied; on the card's last line, open
 *                 its chapter of the guide
 *   A             note text into the note you were on
 *   y             copy the example
 *   ?, q, Esc     close (Esc clears a filter first)
 * The mouse: a click selects, a double-click on a topic opens its card;
 * in the card a drag copies what it covers and a double-click copies a
 * word, as in a note's text; the wheel scrolls.
 */
#define _XOPEN_SOURCE 700
#include "ui_app.h"
#include "help.h"

#include <stdlib.h>
#include <string.h>

enum { ST_BLANK, ST_INTRO, ST_GROUP, ST_WHAT, ST_CODE, ST_MORE, ST_NONE };

typedef struct {
    size_t off, len;        /* in g_text */
    int ex;                 /* the example it shows (the card's n: More), or -1 */
    int style;
} CRow;

typedef struct {
    size_t off, len;
    int attr;               /* 1: code, 2: dim */
} Span;

/* The card as laid out at the last draw (the keys and the mouse use it). */
static Buf g_text;
static CRow *g_rows;
static int g_nrows, g_rcap;
static Span *g_spans;
static int g_nspans, g_scap;
static int g_card = -1, g_width;
static char g_q[sizeof ((App *)0)->hw_q];
static int g_vis[256], g_nvis;          /* the topics shown (the filter's) */

/* Where things are on the screen. */
typedef struct {
    int rows, cols;
    int tw;                 /* topics' width */
    int cx, cw;             /* the card's x and width */
    int top, h;             /* the panes' first row and height */
} HLayout;

static void hw_layout(int rows, int cols, HLayout *L)
{
    L->rows = rows;
    L->cols = cols;
    int longest = 0;                        /* the longest title, and " (99)" */
    for (int i = 0; i < HELP_NCARDS; i++)
        if (ulen(HELP_CARDS[i].title) > longest)
            longest = ulen(HELP_CARDS[i].title);
    L->tw = longest + 7;
    if (L->tw > cols / 3)
        L->tw = cols / 3 < 12 ? 12 : cols / 3;
    L->cx = L->tw + 2;
    L->cw = cols - L->cx - 1;
    if (L->cw < 10)
        L->cw = 10;
    L->top = 1;
    L->h = rows - 2;
}

static const HelpCard *card(const App *a)
{
    return a->hw_card >= 0 && a->hw_card < HELP_NCARDS ? &HELP_CARDS[a->hw_card] : NULL;
}

/* The topics the filter leaves, in order. */
static void visible_topics(const App *a)
{
    g_nvis = 0;
    for (int i = 0; i < HELP_NCARDS && g_nvis < (int)(sizeof g_vis / sizeof g_vis[0]); i++)
        if (!a->hw_q[0] || help_count(&HELP_CARDS[i], a->hw_q) > 0)
            g_vis[g_nvis++] = i;
}

static int vis_pos(int c)
{
    for (int i = 0; i < g_nvis; i++)
        if (g_vis[i] == c)
            return i;
    return -1;
}

/* An example of the card that can be selected: one the filter leaves, or
 * its More line (index n). */
static int selectable(const App *a, const HelpCard *c, int i)
{
    return c && (i == c->n || (i >= 0 && i < c->n && help_matches(c, i, a->hw_q)));
}

/* The topic and example in range after the filter or a move. */
static void hw_fix(App *a)
{
    visible_topics(a);
    if (!g_nvis) {
        a->hw_ex = -1;
        return;
    }
    if (vis_pos(a->hw_card) < 0) {
        a->hw_card = g_vis[0];
        a->hw_ex = -1;
    }
    const HelpCard *c = card(a);
    if (c && !selectable(a, c, a->hw_ex)) {
        a->hw_ex = c->n;
        for (int i = 0; i < c->n; i++)
            if (selectable(a, c, i)) {
                a->hw_ex = i;
                break;
            }
    }
}

void help_open(App *a, const char *topic)
{
    a->mode = MODE_HELPWIN;
    a->hw_from = MODE_NORMAL;
    a->hw_typing = 0;
    a->hw_q[0] = '\0';                     /* (a filter is for one look) */
    a->hw_msel = a->hw_mdrag = 0;
    a->msg[0] = '\0';
    if (!a->hw_seen) {                      /* the first time: the keys */
        a->hw_seen = 1;
        a->hw_card = help_find("keys");
        a->hw_ex = -1;
        a->hw_focus = 0;
    }
    if (topic && *topic) {
        int c = help_find(topic);
        if (c < 0) {
            snprintf(a->msg, sizeof a->msg, "no help topic called '%.60s': here are all of them",
                     topic);
        } else {
            a->hw_card = c;
            a->hw_ex = -1;
            a->hw_q[0] = '\0';
            a->hw_focus = 1;
            a->hw_top = 0;
        }
    }
    a->hw_follow = 1;
    hw_fix(a);
}

/* ---------------------------------------------------------- laying out */

static void row_add(int ex, int style, size_t off)
{
    if (g_nrows == g_rcap) {
        g_rcap = g_rcap ? g_rcap * 2 : 256;
        g_rows = realloc(g_rows, (size_t)g_rcap * sizeof *g_rows);
        if (!g_rows)
            abort();
    }
    g_rows[g_nrows++] = (CRow){ off, g_text.len - off, ex, style };
    buf_adds(&g_text, "\n");
}

static void span_add(size_t off, size_t len, int attr)
{
    if (!len)
        return;
    if (g_nspans && g_spans[g_nspans - 1].attr == attr &&
        g_spans[g_nspans - 1].off + g_spans[g_nspans - 1].len == off) {
        g_spans[g_nspans - 1].len += len;
        return;
    }
    if (g_nspans == g_scap) {
        g_scap = g_scap ? g_scap * 2 : 128;
        g_spans = realloc(g_spans, (size_t)g_scap * sizeof *g_spans);
        if (!g_spans)
            abort();
    }
    g_spans[g_nspans++] = (Span){ off, len, attr };
}

/* Adds `s` (with `code` spans in backticks, and a dim `tail`), wrapped to
 * `w` columns after `indent` spaces, as rows of `style` for example ex. */
static void add_text(const char *s, const char *tail, int indent, int w, int ex, int style,
                     int code_all)
{
    Buf plain = {0};
    IdxVec code = {0};                      /* per byte of plain: 1 in code, 2 the tail */
    int in = code_all;
    for (const char *p = s; *p; p++) {
        if (*p == '`' && !code_all) {
            in = !in;
            continue;
        }
        buf_add(&plain, p, 1);
        iv_push(&code, (size_t)in);
    }
    if (tail && *tail) {
        for (const char *p = tail; *p; p++) {
            buf_add(&plain, p, 1);
            iv_push(&code, 2);
        }
    }
    buf_add(&plain, "", 0);
    int room = w - indent < 4 ? 4 : w - indent;
    size_t i = 0;
    do {
        size_t start = i, brk = 0;
        int col = 0;
        while (i < plain.len) {             /* as far as fits, breaking at a space */
            int c;
            size_t n = char_cells(plain.s + i, &c);
            if (!n)
                n = 1;
            if (col + c > room) {
                if (brk > start)
                    i = brk;
                break;
            }
            if (plain.s[i] == ' ')
                brk = i;
            col += c;
            i += n;
        }
        size_t off = g_text.len;
        for (int k = 0; k < indent; k++)
            buf_adds(&g_text, " ");
        size_t from = g_text.len;
        buf_add(&g_text, plain.s + start, i - start);
        for (size_t k = start; k < i; k++)
            if (code.items && code.items[k])
                span_add(from + (k - start), 1, (int)code.items[k]);
        row_add(ex, style, off);
        while (i < plain.len && plain.s[i] == ' ')
            i++;
    } while (i < plain.len);
    buf_free(&plain);
    free(code.items);
}

static void blank_row(void)
{
    row_add(-1, ST_BLANK, g_text.len);
}

/* Lays the card out `w` wide (for drawing, the keys and the mouse). */
static void hw_build(App *a, int w)
{
    g_text.len = 0;
    buf_add(&g_text, "", 0);
    g_nrows = g_nspans = 0;
    g_card = a->hw_card;
    g_width = w;
    snprintf(g_q, sizeof g_q, "%s", a->hw_q);
    const HelpCard *c = card(a);
    if (!c || !g_nvis)
        return;
    add_text(c->intro, NULL, 1, w, -1, ST_INTRO, 0);
    int group = -1;                         /* a heading waits for an example under it */
    for (int i = 0; i < c->n; i++) {
        const HelpEx *e = &c->ex[i];
        if (e->kind == HX_GROUP) {
            group = i;
            continue;
        }
        if (!help_matches(c, i, a->hw_q))
            continue;
        if (group >= 0) {
            blank_row();
            add_text(c->ex[group].what, NULL, 1, w, -1, ST_GROUP, 0);
            group = -1;
        }
        blank_row();
        const char *k = help_kind_word(e->kind);
        char tail[40] = "";
        if (*k)
            snprintf(tail, sizeof tail, "  (%s)", k);
        add_text(e->what, tail, 2, w, i, ST_WHAT, 0);
        char *x = help_expand(e->text, cn_now());
        for (const char *p = x; ; ) {
            size_t n = strcspn(p, "\n");
            char *line = xstrndup(p, n);
            add_text(line, NULL, 6, w, i, ST_CODE, 1);
            free(line);
            if (!p[n])
                break;
            p += n + 1;
        }
        free(x);
    }
    blank_row();
    char more[300];
    snprintf(more, sizeof more, "More: the guide, chapter %s", c->guide + strlen("Guide/"));
    add_text(more, NULL, 1, w, c->n, ST_MORE, 0);
}

/* The first and last rows of example ex, or -1. */
static int ex_rows(int ex, int *last)
{
    int first = -1;
    for (int r = 0; r < g_nrows; r++)
        if (g_rows[r].ex == ex) {
            if (first < 0)
                first = r;
            *last = r;
        }
    return first;
}

/* ---------------------------------------------------------------- drawing */

static int code_attr(void)
{
    return g_color ? COLOR_PAIR(CP_CODE) : A_BOLD;
}

static int span_at(size_t off)
{
    for (int i = 0; i < g_nspans; i++)
        if (off >= g_spans[i].off && off < g_spans[i].off + g_spans[i].len)
            return g_spans[i].attr;
    return 0;
}

/* Draws the row's text from x, `w` wide, with its spans, the mouse's
 * selection reversed, and `base` under it all. */
static void draw_row(const App *a, const CRow *r, int y, int x, int w, int base)
{
    int col = 0;
    for (size_t i = 0; i < r->len && col < w; ) {
        const char *p = g_text.s + r->off + i;
        int c;
        size_t n = char_cells(p, &c);
        if (!n)
            n = 1;
        if (col + c > w)
            break;
        size_t off = r->off + i;
        int sp = span_at(off), at = base;
        if (sp == 1 && !(base & A_REVERSE))
            at |= code_attr();
        else if (sp == 2)
            at |= A_DIM;
        if (a->hw_msel && off >= a->hw_lo && off <= a->hw_hi)
            at |= A_REVERSE;
        attron(at);
        char ch[8];
        memcpy(ch, p, n < 7 ? n : 7);
        ch[n < 7 ? n : 7] = '\0';
        mvaddstr(y, x + col, ch[0] == '\t' ? " " : ch);
        attroff(at);
        col += c;
        i += n;
    }
}

void draw_helpwin(App *a, int rows, int cols, int *cy, int *cx)
{
    hw_fix(a);
    HLayout L;
    hw_layout(rows, cols, &L);
    hw_build(a, L.cw);
    const HelpCard *c = card(a);

    /* the title */
    char head[400];
    if (a->hw_q[0])
        snprintf(head, sizeof head, " Help  /%.60s: %d topic%s", a->hw_q, g_nvis,
                 g_nvis == 1 ? "" : "s");
    else
        snprintf(head, sizeof head, " Help \xC2\xB7 %s", c ? c->title : "");
    attron(A_REVERSE | A_BOLD);
    mvprintw(0, 0, "%*s", cols, "");
    put(0, 0, cols, head);
    attroff(A_BOLD);
    const char *keys = "/ filter  Enter use  y copy  ? close ";
    int kl = ulen(keys);
    if (ulen(head) + kl + 2 < cols)
        put(0, cols - kl, kl, keys);
    attroff(A_REVERSE);

    /* the topics */
    int tp = vis_pos(a->hw_card);
    if (tp < a->hw_ttop)
        a->hw_ttop = tp;
    if (tp >= a->hw_ttop + L.h)
        a->hw_ttop = tp - L.h + 1;
    if (a->hw_ttop < 0)
        a->hw_ttop = 0;
    for (int i = a->hw_ttop; i < g_nvis && i - a->hw_ttop < L.h; i++) {
        const HelpCard *t = &HELP_CARDS[g_vis[i]];
        char label[120];
        if (a->hw_q[0])
            snprintf(label, sizeof label, " %s (%d)", t->title, help_count(t, a->hw_q));
        else
            snprintf(label, sizeof label, " %s", t->title);
        int sel = g_vis[i] == a->hw_card;
        int at = sel ? (a->hw_focus == 0 ? A_REVERSE : A_BOLD) : 0;
        attron(at);
        if (sel && a->hw_focus == 0)
            mvprintw(L.top + i - a->hw_ttop, 0, "%*s", L.tw, "");
        put(L.top + i - a->hw_ttop, 0, L.tw, label);
        attroff(at);
    }
    mvvline(L.top, L.tw, ACS_VLINE, L.h);

    /* the card */
    if (!g_nvis) {
        attron(A_DIM);
        put(L.top + 1, L.cx, L.cw, "Nothing matches that: Backspace changes it, Esc clears it");
        attroff(A_DIM);
    }
    int last = -1, first = ex_rows(a->hw_ex, &last);
    if (a->hw_follow && first >= 0) {       /* the selected example in view */
        int lo = first, any_before = 0;
        while (lo > 0 && (g_rows[lo - 1].style == ST_GROUP || g_rows[lo - 1].style == ST_BLANK))
            lo--;                           /* (with its heading, if it has one) */
        for (int i = 0; i < a->hw_ex && c; i++)
            any_before |= selectable(a, c, i);
        if (!any_before)
            lo = 0;                         /* the first: the introduction too */
        if (last - a->hw_top >= L.h)
            a->hw_top = last - L.h + 1;
        if (lo < a->hw_top)
            a->hw_top = lo;
    }
    if (a->hw_top > g_nrows - L.h)
        a->hw_top = g_nrows - L.h;
    if (a->hw_top < 0)
        a->hw_top = 0;
    a->hw_rows = g_nrows;
    a->hw_page = L.h;
    for (int y = 0; y < L.h && a->hw_top + y < g_nrows; y++) {
        const CRow *r = &g_rows[a->hw_top + y];
        int sel = r->ex >= 0 && r->ex == a->hw_ex && a->hw_focus == 1;
        int base = r->style == ST_INTRO ? (int)A_DIM : r->style == ST_GROUP ? (int)A_BOLD :
                   r->style == ST_CODE && !sel ? code_attr() :
                   r->style == ST_MORE && !sel ? (int)A_DIM : 0;
        if (sel && (r->style == ST_CODE || r->style == ST_MORE))
            base = A_REVERSE;
        if (sel && r->style == ST_WHAT)
            base = A_BOLD;
        if (sel && r->style == ST_CODE && (a->hw_top + y == 0 ||
                                           g_rows[a->hw_top + y - 1].style != ST_CODE))
            put(L.top + y, L.cx + 3, 2, "\xE2\x96\xB8");     /* the example's mark */
        if (sel && r->style == ST_MORE)
            put(L.top + y, L.cx - 1, 1, "\xE2\x96\xB8");
        draw_row(a, r, L.top + y, L.cx, L.cw, base);
    }
    if (g_nrows > L.h) {                    /* how far down */
        char where[40];
        snprintf(where, sizeof where, " %d%% ",
                 (a->hw_top + L.h) * 100 / (g_nrows ? g_nrows : 1));
        attron(A_DIM);
        put(L.top + L.h - 1, cols - ulen(where), ulen(where), where);
        attroff(A_DIM);
    }

    /* the bottom line: the filter being typed, a message, or what Enter does */
    char bar[1700];
    const HelpEx *e = c && a->hw_ex >= 0 && a->hw_ex < c->n ? &c->ex[a->hw_ex] : NULL;
    const Note *n = current(a);
    const char *into = !a->trashview && !a->sessview && n ? note_label(n) : "today's daily note";
    if (a->hw_typing)
        snprintf(bar, sizeof bar, " /%s", a->hw_q);
    else if (a->msg[0])
        snprintf(bar, sizeof bar, " %s", a->msg);
    else if (a->hw_focus == 0)
        snprintf(bar, sizeof bar, " j/k a topic  Enter or Tab its examples  / filter  ? closes");
    else if (c && a->hw_ex == c->n)
        snprintf(bar, sizeof bar, " Enter opens the guide at this chapter (q there comes back)");
    else if (e && e->kind == HX_NOTE)
        snprintf(bar, sizeof bar, " Enter: into which note?  A: into %.200s  y copies it", into);
    else if (e && e->kind == HX_SEARCH)
        snprintf(bar, sizeof bar, " Enter searches for it  y copies it");
    else if (e && e->kind == HX_KEY)
        snprintf(bar, sizeof bar, " a key: press it on the notes screen  Enter or y copies it");
    else if (e && e->kind == HX_VIM)
        snprintf(bar, sizeof bar, " in Vim, as you edit a note (e)  Enter or y copies it");
    else if (e && e->kind == HX_CONF)
        snprintf(bar, sizeof bar, " a line for ~/.config/cnotes/config  Enter or y copies it");
    else if (e && e->text[0] == ':')
        snprintf(bar, sizeof bar, " type it after : in cnotes  Enter or y copies it");
    else if (e)
        snprintf(bar, sizeof bar, " a command for a shell  Enter or y copies it");
    else
        bar[0] = '\0';
    attron(A_REVERSE);
    mvprintw(rows - 1, 0, "%*s", cols, "");
    put(rows - 1, 0, cols, bar);
    attroff(A_REVERSE);
    if (a->hw_typing) {
        int x = 2 + ulen(a->hw_q);
        *cy = rows - 1;
        *cx = x < cols - 1 ? x : cols - 1;
    }
}

/* ------------------------------------------------------------- using one */

/* Help closes: back to the notes, or to the task list it was opened from. */
static void hw_close(App *a)
{
    a->hw_msel = 0;
    a->mode = a->hw_from == MODE_AGENDA ? MODE_AGENDA : MODE_NORMAL;
}

/* Help closes and the screen goes to the notes (the task list, if it was
 * open, with it). */
static void hw_leave(App *a)
{
    a->hw_msel = 0;
    if (a->hw_from == MODE_AGENDA)
        tasks_free(&a->agenda);
    a->hw_from = MODE_NORMAL;
    a->mode = MODE_NORMAL;
}

static void copy_said(App *a, const char *s, const char *what)
{
    const char *via = "";
    int rc = copy_text(a, s, &via);
    if (rc < 0)
        snprintf(a->msg, sizeof a->msg, "copy failed: '%s' did not work", a->set->clipboard);
    else if (rc > 0)
        snprintf(a->msg, sizeof a->msg, "copied %s via %s; if pasting gives nothing, %s",
                 what, via, clip_hint());
    else
        snprintf(a->msg, sizeof a->msg, "copied %s (%s)", what, via);
}

static void copy_example(App *a)
{
    const HelpCard *c = card(a);
    if (!c || a->hw_ex < 0 || a->hw_ex >= c->n) {
        snprintf(a->msg, sizeof a->msg, a->hw_focus == 0 ? "y copies an example: Tab, then "
                 "j/k to one" : "y copies an example (this line opens the guide)");
        return;
    }
    char *x = help_expand(c->ex[a->hw_ex].text, cn_now());
    char what[120];
    size_t lines = 1;
    for (const char *p = x; *p; p++)
        lines += *p == '\n';
    if (lines > 1)
        snprintf(what, sizeof what, "the example (%zu lines)", lines);
    else
        snprintf(what, sizeof what, "'%.60s%s'", x, strlen(x) > 60 ? "..." : "");
    copy_said(a, x, what);
    free(x);
}

/* Puts note text into the note the screen was on (or today's daily note),
 * then shows it there, the new lines selected. */
static void put_in_note(App *a, const HelpEx *e)
{
    const Note *n = put_target(a);
    if (!n)
        return;
    char rel[600];
    snprintf(rel, sizeof rel, "%s", n->rel);
    char *x = help_expand(e->text, cn_now());
    size_t first = 0, last = 0;
    char why[300] = "";
    int rc = put_into(a, n, x, why, sizeof why, &first, &last);
    free(x);
    if (rc != 0)
        return;                             /* (Help stays open: a->msg says why) */
    hw_leave(a);
    char lines[64];
    snprintf(lines, sizeof lines, last > first ? "%zu-%zu" : "%zu", first, last);
    snprintf(a->msg, sizeof a->msg, "added to %.200s, line%s %s%s%s  (e edits the note)", rel,
             last > first ? "s" : "", lines, why[0] ? "; " : "", why);
}

/* Enter on note text: asks which note it goes into (MODE_NEW, with
 * a->hw_put the text); help_put_named finishes. */
static void ask_note(App *a, const HelpEx *e)
{
    free(a->hw_put);
    a->hw_put = help_expand(e->text, cn_now());
    a->mode = MODE_NEW;
    a->newsess = 0;
    a->tabbing = 0;
    a->tabhint[0] = '\0';
    a->input[0] = '\0';
    a->iback = 0;
    a->tpl[0] = '\0';
}

void help_put_named(App *a, int r)
{
    char *x = a->hw_put;
    a->hw_put = NULL;
    if (r != 1 || !a->input[0] || !x) {     /* Esc (or nothing typed): back to Help */
        free(x);
        a->mode = MODE_HELPWIN;
        return;
    }
    hw_leave(a);
    size_t before = a->vault.count;
    if (!open_or_create(a, a->input) || !current(a)) {
        free(x);
        return;
    }
    int made = a->vault.count > before;
    const Note *n = current(a);
    char rel[600];
    snprintf(rel, sizeof rel, "%s", n->rel);
    size_t first = 0, last = 0;
    char why[300] = "";
    int rc = put_into(a, n, x, why, sizeof why, &first, &last);
    free(x);
    if (rc != 0)
        return;
    char lines[64];
    snprintf(lines, sizeof lines, last > first ? "%zu-%zu" : "%zu", first, last);
    snprintf(a->msg, sizeof a->msg, "%s %.200s, line%s %s%s%s  (e edits the note)",
             made ? "made" : "added to", rel, last > first ? "s" : "", lines,
             why[0] ? "; " : "", why);
}

static void use_example(App *a)
{
    const HelpCard *c = card(a);
    if (!c || a->hw_ex < 0)
        return;
    if (a->hw_ex == c->n) {                 /* More: the guide, at the chapter */
        char line[300];
        snprintf(line, sizeof line, "guide \"%s\"", c->guide);
        hw_leave(a);                        /* (the notes are read again after) */
        run_colon(a, line);
        return;
    }
    const HelpEx *e = &c->ex[a->hw_ex];
    if (e->kind == HX_NOTE) {
        ask_note(a, e);
    } else if (e->kind == HX_SEARCH) {
        hw_leave(a);
        if (a->sessview)
            status_stop(a);
        a->trashview = a->sessview = a->tagview = a->propview = 0;
        snprintf(a->query, sizeof a->query, "%s", e->text);
        a->sel = 0;
        a->focus = FOCUS_LIST;
        refilter(a);
        recompute(a);
        snprintf(a->msg, sizeof a->msg, "searching for %.100s: %zu note%s (Esc clears it)",
                 e->text, a->view.len, a->view.len == 1 ? "" : "s");
    } else {
        copy_example(a);
    }
}

/* ------------------------------------------------------------------ keys */

static void move_topic(App *a, int by)
{
    int p = vis_pos(a->hw_card) + by;
    if (!g_nvis)
        return;
    p = p < 0 ? 0 : p >= g_nvis ? g_nvis - 1 : p;
    if (g_vis[p] != a->hw_card) {
        a->hw_card = g_vis[p];
        a->hw_ex = -1;
        a->hw_top = 0;
        a->hw_msel = 0;
        hw_fix(a);
    }
}

static void move_example(App *a, int dir, int steps)
{
    const HelpCard *c = card(a);
    if (!c)
        return;
    for (int s = 0; s < steps; s++) {
        int i = a->hw_ex + dir;
        while (i >= 0 && i <= c->n && !selectable(a, c, i))
            i += dir;
        if (i < 0 || i > c->n)
            break;
        a->hw_ex = i;
    }
    a->hw_follow = 1;
}

/* The example about `by` rows of the card on from the selected one (PgDn,
 * PgUp), as the card was laid out at the last draw. */
static void page_example(App *a, int by)
{
    const HelpCard *c = card(a);
    if (!c)
        return;
    if (g_card != a->hw_card || !g_nrows) {
        move_example(a, by > 0 ? 1 : -1, 5);
        return;
    }
    int last = 0, first = ex_rows(a->hw_ex, &last), want = (first < 0 ? 0 : first) + by;
    int best = -1;
    for (int r = 0; r < g_nrows; r++) {
        if (g_rows[r].ex < 0 || g_rows[r].style != ST_WHAT ||
            (r > 0 && g_rows[r - 1].ex == g_rows[r].ex))
            continue;                       /* (each example's first row) */
        if (by > 0 && (best < 0 || r <= want))
            best = g_rows[r].ex;
        if (by < 0 && r <= want)
            best = g_rows[r].ex;
        if (by < 0 && best < 0)
            best = g_rows[r].ex;
    }
    if (by > 0 && want >= g_nrows - 1)
        best = c->n;                        /* (the end: its More line) */
    if (best >= 0)
        a->hw_ex = best;
    a->hw_follow = 1;
}

/* the filter being typed */
static void key_filter(App *a, int ch)
{
    size_t n = strlen(a->hw_q);
    if (ch == 27) {                         /* Esc: no filter */
        a->hw_q[0] = '\0';
        a->hw_typing = 0;
    } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
        a->hw_typing = 0;
        a->hw_focus = 1;
        if (!a->hw_q[0])
            return;
    } else if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
        while (n > 0 && ((unsigned char)a->hw_q[n - 1] & 0xC0) == 0x80)
            n--;                            /* (a whole character) */
        if (n > 0)
            n--;
        a->hw_q[n] = '\0';
    } else if (ch == CTRL('u')) {
        a->hw_q[0] = '\0';
    } else if (ch == KEY_DOWN || ch == CTRL('n')) {
        if (a->hw_focus) move_example(a, 1, 1); else move_topic(a, 1);
        return;
    } else if (ch == KEY_UP || ch == CTRL('p')) {
        if (a->hw_focus) move_example(a, -1, 1); else move_topic(a, -1);
        return;
    } else if (ch >= 32 && ch < 256 && ch != 127 && n + 1 < sizeof a->hw_q) {
        a->hw_q[n] = (char)ch;
        a->hw_q[n + 1] = '\0';
    } else {
        return;
    }
    if (strcmp(a->hw_q, g_q) != 0 && a->hw_q[0]) {  /* changed: the first topic with it */
        visible_topics(a);
        if (g_nvis)
            a->hw_card = g_vis[0];
        a->hw_ex = -1;
        a->hw_top = 0;
        a->hw_msel = 0;
        a->hw_follow = 1;
    }
    a->hw_follow = 1;
    hw_fix(a);
}

static void hw_mouse(App *a);

void key_helpwin(App *a, int ch)
{
    if (ch == KEY_MOUSE) {
        hw_mouse(a);
        return;
    }
    if (ch == KEY_RESIZE)
        return;
    a->msg[0] = '\0';
    if (a->hw_typing) {
        key_filter(a, ch);
        return;
    }
    switch (ch) {
    case 'q': case '?':
        hw_close(a);
        return;
    case 27:
        if (a->hw_q[0])
            key_filter(a, 27);
        else
            hw_close(a);
        return;
    case '/':
        a->hw_typing = 1;
        return;
    case '\t': case KEY_RIGHT: case 'l':
        a->hw_focus = 1;
        a->hw_follow = 1;
        return;
    case KEY_BTAB: case KEY_LEFT: case 'h':
        a->hw_focus = 0;
        return;
    case 'j': case KEY_DOWN: case CTRL('n'):
        if (a->hw_focus) move_example(a, 1, 1); else move_topic(a, 1);
        return;
    case 'k': case KEY_UP: case CTRL('p'):
        if (a->hw_focus) move_example(a, -1, 1); else move_topic(a, -1);
        return;
    case 'g': case KEY_HOME:
        if (a->hw_focus) move_example(a, -1, 1000); else move_topic(a, -1000);
        a->hw_top = 0;
        return;
    case 'G': case KEY_END:
        if (a->hw_focus) move_example(a, 1, 1000); else move_topic(a, 1000);
        return;
    case KEY_NPAGE: case ' ': case CTRL('f'): case CTRL('d'):
        if (a->hw_focus) page_example(a, a->hw_page > 2 ? a->hw_page - 2 : 1);
        else move_topic(a, a->hw_page > 2 ? a->hw_page - 2 : 1);
        return;
    case KEY_PPAGE: case CTRL('b'): case CTRL('u'):
        if (a->hw_focus) page_example(a, a->hw_page > 2 ? -(a->hw_page - 2) : -1);
        else move_topic(a, a->hw_page > 2 ? -(a->hw_page - 2) : -1);
        return;
    case 'A': {
        const HelpCard *c = card(a);
        if (a->hw_focus && c && a->hw_ex >= 0 && a->hw_ex < c->n && c->ex[a->hw_ex].kind == HX_NOTE)
            put_in_note(a, &c->ex[a->hw_ex]);
        else
            snprintf(a->msg, sizeof a->msg, "A puts text for a note into the note you were on: "
                     "Tab, then j/k to one");
        return;
    }
    case 'y':
        if (a->hw_msel) {                   /* what the mouse selected, again */
            char *s = xstrndup(g_text.s + a->hw_lo, a->hw_hi - a->hw_lo + 1);
            copy_said(a, s, "the selection");
            free(s);
        } else {
            copy_example(a);
        }
        return;
    case '\n': case '\r': case KEY_ENTER:
        if (a->hw_focus == 0) {
            a->hw_focus = 1;
            a->hw_follow = 1;
        } else {
            use_example(a);
        }
        return;
    }
}

/* ----------------------------------------------------------------- mouse */

/* The byte of the card's text at screen (y, x), or (size_t)-1; *row gets
 * the card row (-1 if none). */
static size_t text_at_xy(const App *a, int y, int x, int *row)
{
    int rows, cols;
    screen_size(&rows, &cols);
    HLayout L;
    hw_layout(rows, cols, &L);
    *row = -1;
    if (y < L.top || y >= L.top + L.h || x < L.cx - 1)
        return (size_t)-1;
    int r = a->hw_top + (y - L.top);
    if (r < 0 || r >= g_nrows)
        return (size_t)-1;
    *row = r;
    const CRow *cr = &g_rows[r];
    int col = 0, want = x - L.cx;
    size_t i = 0;
    while (i < cr->len) {
        int c;
        size_t n = char_cells(g_text.s + cr->off + i, &c);
        if (!n)
            n = 1;
        if (col + c > want)
            break;
        col += c;
        i += n;
    }
    if (i >= cr->len)
        i = cr->len ? cr->len - 1 : 0;
    return cr->off + i;
}

static void word_around(size_t off, size_t *lo, size_t *hi)
{
    static const char *const stop = " \t\n\r\"'()[]{}<>,;|`";
    const char *t = g_text.s;
    *lo = *hi = off;
    if (!t[off] || strchr(stop, t[off]))
        return;
    while (*lo > 0 && !strchr(stop, t[*lo - 1]))
        (*lo)--;
    size_t e = off;
    while (t[e + 1] && !strchr(stop, t[e + 1]))
        e++;
    while (e > *lo && ((unsigned char)t[e] & 0xc0) == 0x80)
        e--;
    *hi = e;
    size_t n = 1;                           /* (to the end of the last character) */
    while (((unsigned char)t[*hi + n] & 0xc0) == 0x80)
        n++;
    *hi += n - 1;
}

static void copy_selection(App *a)
{
    if (!a->hw_msel || a->hw_hi < a->hw_lo || a->hw_hi >= g_text.len)
        return;
    size_t hi = a->hw_hi;
    while (((unsigned char)g_text.s[hi + 1] & 0xc0) == 0x80)
        hi++;                               /* (the whole last character) */
    char *s = xstrndup(g_text.s + a->hw_lo, hi - a->hw_lo + 1);
    char what[100];
    snprintf(what, sizeof what, strchr(s, '\n') ? "the selected lines" : "'%.60s'", s);
    copy_said(a, s, what);
    free(s);
}

static void hw_mouse(App *a)
{
    MEVENT ev;
    if (mouse_take(&ev) != OK)
        return;
    int rows, cols;
    screen_size(&rows, &cols);
    HLayout L;
    hw_layout(rows, cols, &L);
    mmask_t b = ev.bstate;
    int in_topics = ev.x < L.tw && ev.y >= L.top && ev.y < L.top + L.h;
    if (b & (BUTTON4_PRESSED | BUTTON5_PRESSED)) {
        int dir = b & BUTTON4_PRESSED ? -1 : 1;
        if (in_topics) {
            move_topic(a, dir);
        } else {
            a->hw_top += 3 * dir;
            a->hw_follow = 0;
        }
        return;
    }
    if (b & (BUTTON3_PRESSED | BUTTON3_CLICKED)) {
        copy_selection(a);
        return;
    }
    int row;
    size_t off = text_at_xy(a, ev.y, ev.x, &row);
    if (b & REPORT_MOUSE_POSITION) {        /* dragging */
        if (a->hw_mdrag && off != (size_t)-1) {
            a->hw_lo = off < a->hw_anchor ? off : a->hw_anchor;
            a->hw_hi = off < a->hw_anchor ? a->hw_anchor : off;
            a->hw_msel = a->hw_msel || off != a->hw_anchor;
        }
        return;
    }
    if (b & BUTTON1_PRESSED) {
        a->hw_msel = 0;
        a->msg[0] = '\0';
        if (off != (size_t)-1) {
            a->hw_mdrag = 1;
            a->hw_anchor = a->hw_lo = a->hw_hi = off;
        }
        return;
    }
    if (!(b & (BUTTON1_RELEASED | BUTTON1_CLICKED)))
        return;
    long long tnow = now_ms();
    size_t key = off != (size_t)-1 ? off : ((size_t)1 << 40) + ((size_t)ev.y << 16) + (size_t)ev.x;
    int dbl = tnow - a->mlast_ms < 400 && a->mlast_off == key;
    a->mlast_ms = dbl ? 0 : tnow;
    a->mlast_off = key;
    if (a->hw_mdrag) {
        a->hw_mdrag = 0;
        if (off != (size_t)-1 && (a->hw_msel || off != a->hw_anchor)) {   /* a drag */
            a->hw_msel = 1;
            a->hw_lo = off < a->hw_anchor ? off : a->hw_anchor;
            a->hw_hi = off < a->hw_anchor ? a->hw_anchor : off;
            a->mlast_ms = 0;
            copy_selection(a);
            return;
        }
        if (dbl && off != (size_t)-1) {     /* a double-click: the word */
            word_around(off, &a->hw_lo, &a->hw_hi);
            if (g_text.s[a->hw_lo] && !strchr(" \t\n", g_text.s[a->hw_lo])) {
                a->hw_msel = 1;
                copy_selection(a);
            }
            return;
        }
        if (row >= 0 && g_rows[row].ex >= 0) {      /* a click: that example */
            a->hw_focus = 1;
            a->hw_ex = g_rows[row].ex;
            a->hw_follow = 0;
        }
        return;
    }
    if (in_topics) {                        /* a topic: selects; double-click: its card */
        int i = a->hw_ttop + (ev.y - L.top);
        if (i >= 0 && i < g_nvis) {
            if (g_vis[i] != a->hw_card) {
                a->hw_card = g_vis[i];
                a->hw_ex = -1;
                a->hw_top = 0;
                hw_fix(a);
            }
            a->hw_focus = dbl ? 1 : 0;
            a->hw_follow = 1;
        }
    }
}

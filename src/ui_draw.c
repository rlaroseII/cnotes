/*
 * Drawing the terminal UI: text cells, the preview's Markdown styling, the
 * panes, boxes, prompts, the help screen and the status line. Everything
 * on screen comes from App; nothing here changes it except scroll positions.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"
#include "inventory.h"
#include "hosts.h"

#include <ctype.h>
#include <string.h>

typedef struct {
    int y0, x0, w, h;
    size_t scroll, row;
    int col;
} PV;

typedef const char *(*LabelFn)(const App *a, size_t i, int *style);

static const char *const HELP[] = {
    "Move",
    "  ?                these keys (\xE2\x86\x91\xE2\x86\x93 PgUp PgDn g G or the wheel scroll them)",
    "  j/k, arrows      move in the focused pane; g/G (Home/End) its top and end",
    "  Backspace, [     back to the note you jumped from (a link, a backlink,",
    "                   o, the task list); ] forward again",
    "  Tab, Shift-Tab   switch pane: notes, backlinks, links",
    "  L                backlinks: link the selected unlinked mention",
    "  \xE2\x86\x92 \xE2\x86\x90             into the note's text and back: \xE2\x86\x91\xE2\x86\x93 move, v select,",
    "                   y copy, + keep chunks to copy together, z full screen",
    "  # :              line numbers on/off; :20 goes to line 20, :5-15 selects,",
    "                   :5-15 20-25 40 keeps those chunks for y",
    "  :word            a cnotes command: :tutorial, :guide, :setup, :tasks, :check,",
    "                   :config, :links ... (Tab lists them; their output scrolls here)",
    "  T                the trash: Enter puts a note back, D deletes it for good",
    "  u                undo a delete; again for the one before (this session)",
    "  p                all properties, with counts and types (Enter: notes with it,",
    "                   R: rename it in every note)",
    "  PgUp, PgDn       scroll the preview",
    "  z                the note full screen (again: back)",
    "  mouse            click: select; double-click: open; wheel: scroll; in the",
    "                   text, drag copies exactly what it covers, double-click a word",
    "                   (Shift+drag: your terminal's own selection); right-click",
    "                   a note in the list: Connect, Read, Files, Edit, Rename, Delete",
    "  Ctrl-C           copy what is selected (right-click too); nothing: quit",
    "  o, Ctrl-P        quick switcher: type to fuzzy-find a note",
    "  Enter            notes: edit   backlinks: jump   links: follow; on an",
    "                   attachment or web link (\xE2\x86\x97), open it in its own program",
    "  Y                copy a link to the note ([[Title]]); Y again: its file's path",
    "Find",
    "  /                search text, or #tag; matches are highlighted",
    "  t                tag pane; Enter filters by the tag",
    "  Esc              clear the search, close the tag pane",
    "Change",
    "  e                edit in your editor",
    "  n, N             new note, new note from a template",
    "  d                today's daily note",
    "  a                tasks: overdue, today, upcoming; x ticks one off, n adds one,",
    "                   e edits, d due date, Del deletes",
    "                   (a repeating task then comes back with its next date)",
    "  R                rename and update links to it",
    "  D                delete (moves it to the vault's .trash folder)",
    "  r                reload from disk",
    "  q                quit",
    "SSH",
    "  S                sessions: every saved host, last used first; Enter",
    "                   connects, e edits its settings, n saves a new one, / filters",
    "  C                connect to the host note under the bar (from any list);",
    "                   a note's protocol: ssh, telnet, serial (in tmux), rdp, vnc,",
    "                   or a database's client (postgres, mysql, sqlite ...)",
    "  F                sftp: under the session beside cnotes, or to the host",
    "                   under the bar",
    "  $                a shell beside cnotes, in the vault's folder",
    "  (outside tmux, C and $ move cnotes into a tmux session called cnotes;",
    "   Ctrl-b 0 is home, q there closes it all)",
    "  c                capture the session's screen into the host's note",
    "  !                in the note's text: run the command block under the bar",
    "                   (or the selected lines) in the session, after asking",
    "Commands (: in cnotes, or cnotes NAME in a shell)",
    "  :handoff         the shift on one page (--save: into today's note)",
    "  :change ID HOSTS a change's note, configurations kept; --close: the diff",
    "  :secret HOST     its password from your password manager, to the clipboard",
    "  :sql HOST -- Q   a query on a database's note",
    "  :publish FOLDER  a folder as a website (--to DIR)",
    "  :spell           words this note's spelling checker does not know",
    "  :playground      the practice vault, every lab ready, no lessons",
    "  :tutorial        the lessons; : then Tab lists every command",
    NULL
};

int g_hit_attr = A_REVERSE;      /* how search matches are shown */
int g_theme = THEME_DEFAULT;     /* as in effect (NO_COLOR, the terminal) */
int g_color;                     /* colours are on */

int g_gutter;                    /* the line-number gutter's width, 0 for none */
const IdxVec *g_lnum;            /* file line of each preview line; NULL: k+1 */

static void show_char(int y, int x, const char *p, size_t len);

/* Draws one character at (y, x). A tab becomes a space; control characters
 * and invalid bytes become '?', so nothing raw reaches the terminal. */
static void show_char(int y, int x, const char *p, size_t len)
{
    unsigned cp;
    utf8_decode(p, &cp);
    if (cp == '\t')
        mvaddch(y, x, ' ');
    else if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0) || cp >= UTF8_INVALID)
        mvaddch(y, x, '?');
    else
        mvaddnstr(y, x, p, (int)len);
}

/* Prints `s` in at most `w` columns, never splitting or half-showing a
 * character: a wide character that does not fit is left out. */
void put(int y, int x, int w, const char *s)
{
    int col = 0;
    while (*s) {
        int c;
        size_t n = char_cells(s, &c);
        if (c == 0) {                   /* combining mark: joins the last one */
            if (col > 0)
                addnstr(s, (int)n);
            s += n;
            continue;
        }
        if (col + c > w)
            break;
        show_char(y, x + col, s, n);
        col += c;
        s += n;
    }
}

/* Width of `s` on screen, in columns. */
/* the columns the first n bytes of s take */
static int cells_n(const char *s, size_t n)
{
    int w = 0;
    for (size_t i = 0; i < n && s[i];) {
        int c;
        size_t k = char_cells(s + i, &c);
        if (k == 0)
            break;
        w += c;
        i += k;
    }
    return w;
}

/* where the prompt's cursor is: a byte offset in a->input */
static size_t input_cursor(const App *a)
{
    size_t len = strlen(a->input);
    return a->iback > len ? 0 : len - a->iback;
}

int ulen(const char *s)
{
    int w = 0;
    while (*s) {
        int c;
        s += char_cells(s, &c);
        w += c;
    }
    return w;
}

/* True if `tok` occurs later on the same line as `p`. */
static int line_has(const char *p, const char *tok)
{
    size_t tl = strlen(tok);
    for (; *p && *p != '\n'; p++)
        if (strncmp(p, tok, tl) == 0)
            return 1;
    return 0;
}

/* True if a closing single '*' follows on the line: one that is not preceded
 * by a space and is not part of "**". `p` points just past the opening '*'. */
static int ital_closer(const char *p)
{
    for (const char *q = p + 1; *q && *q != '\n'; q++)
        if (*q == '*' && q[-1] != ' ' && q[-1] != '*' && q[1] != '*')
            return 1;
    return 0;
}

/* Places one character of `cells` columns (the caller has wrapped the row
 * with wrap_break; this only makes sure nothing is drawn past the edge). */
static void pv_put(PV *pv, const char *p, size_t len, int cells, int attr)
{
    int visible = pv->row >= pv->scroll && pv->row < pv->scroll + (size_t)pv->h;
    if (cells == 0) {               /* combining mark: joins the last character */
        if (visible && pv->col > 0) {
            attrset(attr);
            addnstr(p, (int)len);
        }
        return;
    }
    if (pv->col > 0 && pv->col + cells > pv->w) {
        pv->row++;
        pv->col = 0;
        visible = pv->row >= pv->scroll && pv->row < pv->scroll + (size_t)pv->h;
    }
    if (visible) {
        attrset(attr);
        show_char(pv->y0 + (int)(pv->row - pv->scroll), pv->x0 + pv->col, p, len);
    }
    pv->col += cells;
}

/* The preview's Markdown state. Block styles (heading, quote, fence) hold
 * for a line or a fenced block; inline ones end with the line at the latest. */
typedef struct {
    int heading, quote, fence, fence_line;
    int bold, ital, code, link, prop;
    int table, thead;               /* a line of a laid-out table; its header */
    const char *mark_lo, *mark_hi;  /* a list bullet or number */
    const char *line_p;             /* where the line starts */
    const char *md_end;             /* a Markdown link ends there */
} MdState;

/* The file's line number in the gutter, dim whatever the text's style. */
static void draw_line_number(const PV *pv, size_t lineno)
{
    size_t num = g_lnum ? (lineno < g_lnum->len ? g_lnum->items[lineno] : 0) : lineno + 1;
    if (g_lnum && lineno && lineno - 1 < g_lnum->len && g_lnum->items[lineno - 1] == num)
        num = 0;                            /* (a table row's other lines) */
    attr_t was;
    short pair;
    attr_get(&was, &pair, NULL);
    attrset(A_DIM);
    if (num)
        mvprintw(pv->y0 + (int)(pv->row - pv->scroll), pv->x0 - g_gutter, "%*zu",
                 g_gutter - 1, num);
    attr_set(was, pair, NULL);
}

/* At a line's start: a fence, heading, quote, or list marker? */
static void line_kind(MdState *st, const char *p)
{
    const char *q = p;
    while (*q == ' ' || *q == '\t')
        q++;
    if (strncmp(q, "```", 3) == 0 || strncmp(q, "~~~", 3) == 0) {
        st->fence = !st->fence;
        st->fence_line = 1;
        return;
    }
    if (st->fence)
        return;
    const char *r = q;
    while (*r == '#')
        r++;
    if (r > q && r - q <= 6 && *r == ' ') {
        st->heading = 1;
    } else if (*q == '>') {
        st->quote = 1;
    } else if ((*q == '-' || *q == '*' || *q == '+') && q[1] == ' ') {
        st->mark_lo = q;
        st->mark_hi = q + 1;
    } else {
        while (isdigit((unsigned char)*r))
            r++;
        if (r > q && (*r == '.' || *r == ')') && r[1] == ' ') {
            st->mark_lo = q;
            st->mark_hi = r + 1;
        }
    }
}

/* An inline token at p: opens a style, or reports in *closes that it ends
 * one once drawn. Returns how many bytes to style as one unit. */
static size_t inline_token(MdState *st, const char *p, int *closes)
{
    *closes = 0;
    if (st->code) {
        *closes = *p == '`';
    } else if (*p == '`') {
        if (line_has(p + 1, "`"))
            st->code = 1;
    } else if (p[0] == '[' && p[1] == '[' && !st->link) {
        st->link = 1;
    } else if (p[0] == '[' && !st->link) {
        LinkSpan ms;
        if (links_md_at(p, st->line_p, &ms)) {
            st->link = 1;
            st->md_end = ms.close_end;
        }
    } else if (p[0] == '*' && p[1] == '*') {
        if (st->bold) {
            *closes = 1;
        } else if (line_has(p + 2, "**")) {
            st->bold = 1;
        } else {
            return 1;
        }
        return 2;
    } else if (*p == '*') {
        if (st->ital)
            *closes = 1;
        else if (p[1] != ' ' && p[1] != '\0' && ital_closer(p + 1))
            st->ital = 1;
    }
    return 1;
}

static int md_attr(const MdState *st, int in_marker)
{
    if (st->fence || st->fence_line)
        return COLOR_PAIR(CP_CODE);
    int attr = A_NORMAL;
    if (st->heading)
        attr |= A_BOLD | COLOR_PAIR(CP_HEAD);
    if (st->quote || st->prop)
        attr |= A_DIM;
    if (st->thead)
        attr |= A_BOLD;
    if (st->bold)
        attr |= A_BOLD;
    if (st->ital)
        attr |= A_UNDERLINE;
    if (st->code)
        attr |= COLOR_PAIR(CP_CODE);
    if (st->link)
        attr |= COLOR_PAIR(CP_LINK);
    if (in_marker)
        attr |= A_BOLD | COLOR_PAIR(CP_LIST);
    return attr;
}

/* Markdown preview. Markers (#, **, *, `, list bullets) stay visible and are
 * only styled, so wrapped row counts never depend on the styling. Search
 * matches (`hits`: start, end offset pairs into n->text) are highlighted. */
static void draw_preview(const char *start, const IdxVec *hits,
                         int y0, int x0, int w, int h, size_t scroll)
{
    PV pv = { y0, x0, w, h, scroll, 0, 0 };
    MdState st = {0};
    st.line_p = start;
    int line_start = 1;
    size_t hi = 0, lineno = 0;

    for (const char *p = start; ; ) {
        if (line_start && g_gutter && pv.row >= scroll && pv.row < scroll + (size_t)h)
            draw_line_number(&pv, lineno);
        if (!*p)
            break;
        if (pv.row >= scroll + (size_t)h)
            break;
        if (*p == '\r') {
            p++;
            continue;
        }
        if (*p == '\n') {
            pv.row++;
            pv.col = 0;
            lineno++;
            if (!p[1])
                break;                      /* no number for the empty end */
            line_start = 1;
            int fence = st.fence;           /* only a fenced block outlasts a line */
            memset(&st, 0, sizeof st);
            st.fence = fence;
            p++;
            st.line_p = p;
            continue;
        }

        if (*p == MDT_ROW || *p == MDT_HEAD) {  /* a table's line: no block styles */
            st.table = 1;
            st.thead = *p == MDT_HEAD;
            line_start = 0;
            p++;
            continue;
        }
        if (*p == PROP_ROW) {               /* a property: name, then its value */
            st.prop = 1;
            line_start = 0;
            p++;
            continue;
        }
        if (*p == PROP_NAME_END) {
            st.prop = 0;
            p++;
            continue;
        }
        if (*p == LINKS_EMBED_MARK) {       /* embedded text: a bar per level */
            int hidden;
            if (wrap_break(start, p, 2, pv.col, pv.w, &hidden)) {   /* as wrap_row() does */
                pv.row++;
                pv.col = 0;
            }
            pv_put(&pv, "\xE2\x94\x82", 3, 1, COLOR_PAIR(CP_LINK));
            pv_put(&pv, " ", 1, 1, A_NORMAL);
            p++;
            continue;
        }
        if (line_start) {
            line_start = 0;
            line_kind(&st, p);
        }

        size_t toklen = 1;
        int closes = 0, in_marker = st.mark_lo && p >= st.mark_lo && p < st.mark_hi;
        int border = st.table && (unsigned char)p[0] == 0xE2 &&
                     ((unsigned char)p[1] == 0x94 || (unsigned char)p[1] == 0x95);
        if (border) {                       /* a table's lines: dim, and a cell's */
            st.bold = st.ital = st.code = st.link = 0;  /* styles end at its edge */
            st.md_end = NULL;
        } else if (!st.fence && !st.fence_line && !in_marker) {
            toklen = inline_token(&st, p, &closes);
        }
        int attr = border ? (int)A_DIM : md_attr(&st, in_marker);

        for (size_t k = 0; k < toklen; k++) {
            int cells;
            size_t l = char_cells(p, &cells), off = (size_t)(p - start);
            int ca = attr;
            while (hi + 1 < hits->len && hits->items[hi + 1] <= off)
                hi += 2;
            if (hi + 1 < hits->len && hits->items[hi] <= off)
                ca = g_hit_attr;
            int hidden;
            if (wrap_break(start, p, cells, pv.col, pv.w, &hidden)) {
                pv.row++;                   /* (word wrap: wrap_row() does the same) */
                pv.col = 0;
            }
            if (!hidden)
                pv_put(&pv, p, l, cells, ca);
            p += l;
        }

        if (closes) {
            if (st.code) st.code = 0;
            else if (toklen == 2) st.bold = 0;
            else st.ital = 0;
        }
        if (st.link && st.md_end && p >= st.md_end) {
            st.link = 0;
            st.md_end = NULL;
        } else if (st.link && !st.md_end && p[-1] == ']' && p - 2 >= start && p[-2] == ']') {
            st.link = 0;
        }
    }
    attrset(A_NORMAL);
}

const char *note_label(const Note *n)
{
    return n->dup_title ? n->rel : n->title;    /* folder tells twins apart */
}

/* The tutorial's step is about this pane: its title is lit, with a ▶. */
static int lit(int pane)
{
    return tut_spot_pane() == pane;
}

static int g_pane_lit;              /* draw_pane: the pane being drawn is the step's */

/* A list item the tutorial's step points at, in the pane it is about:
 * "▶ " before it, lit. */
static const char *spot_mark(const char *name, const char *text, int *style)
{
    static char buf[1600];
    if (!g_pane_lit || !name || !tut_spot_is(name))
        return text;
    snprintf(buf, sizeof buf, "\xE2\x96\xB6 %s", text);
    *style = STYLE_SPOT;
    return buf;
}

static const char *label_list(const App *a, size_t i, int *style)
{
    static char buf[600];
    (void)style;
    const Note *n = &a->vault.notes[a->view.items[i]];
    const char *t = note_label(n);
    if (a->viewhits.len == a->view.len && a->viewhits.items[i]) {
        snprintf(buf, sizeof buf, "%s (%zu)", t, a->viewhits.items[i]);
        t = buf;
    }
    if (tut_spot_is(n->rel))
        return spot_mark(n->rel, t, style);
    return spot_mark(n->title, t, style);
}

static const char *label_back(const App *a, size_t i, int *style)
{
    if (i < a->back.len) {
        const Note *bn = &a->vault.notes[a->back.items[i]];
        return spot_mark(bn->title, note_label(bn), style);
    }
    static char buf[700];
    const Mention *m = &a->ment.items[i - a->back.len];
    const Note *n = &a->vault.notes[m->note];
    const char *s = n->text + m->off, *ls = s;
    while (ls > n->text && ls[-1] != '\n')
        ls--;
    while (*ls == ' ' || *ls == '\t')
        ls++;
    const char *from = ls, *dots = "";
    if (s - ls > 16) {                      /* start a few words before it */
        from = s - 12;
        while (from > ls && ((unsigned char)*from & 0xC0) == 0x80)
            from--;
        while (from < s && from[-1] != ' ')
            from++;
        dots = "\xE2\x80\xA6";               /* … */
    }
    const char *e = from;
    while (*e && *e != '\n' && *e != '\r' && e - from < 300)
        e++;
    snprintf(buf, sizeof buf, "%s: %s%.*s", note_label(n), dots, (int)(e - from), from);
    *style = STYLE_MENTION;
    return buf;
}

static const char *label_link(const App *a, size_t i, int *style)
{
    static char buf[1100];
    const Note *n = current(a);
    if (i >= n->nrefs) {                    /* a web link: Enter opens it */
        *style = STYLE_ATTACH;
        snprintf(buf, sizeof buf, "\xE2\x86\x97 %s", a->urls.items[i - n->nrefs]);
        return buf;
    }
    const LinkRef *r = &n->refs[i];
    long t = r->link == LINKREF_SELF ? 0 : n->link_idx[r->link];
    *style = t == LINK_MISSING ? STYLE_MISSING
           : t == LINK_ATTACHMENT ? STYLE_ATTACH : STYLE_PLAIN;
    snprintf(buf, sizeof buf, "%s%s%s%s", r->link == LINKREF_SELF ? "" : n->links.items[r->link],
             r->anchor ? "#" : "", r->anchor ? r->anchor : "",
             t == LINK_MISSING && g_theme != THEME_DEFAULT ? "  (missing)" : "");
    if (r->link != LINKREF_SELF)
        return spot_mark(n->links.items[r->link], buf, style);
    return buf;
}

static const char *label_tag(const App *a, size_t i, int *style)
{
    static char buf[320];
    (void)style;
    snprintf(buf, sizeof buf, "#%s (%zu)", a->tagnames.items[i], a->tagcounts.items[i]);
    return buf;
}

static const char *label_trash(const App *a, size_t i, int *style)
{
    static char buf[700];
    char age[32];
    age_of(a->trash.items[i].deleted, age, sizeof age);
    snprintf(buf, sizeof buf, "%s  %s", a->trash.items[i].restore_as, age);
    return spot_mark(a->trash.items[i].restore_as, buf, style);
}

static const char *label_prop(const App *a, size_t i, int *style)
{
    static char buf[400];
    (void)style;
    snprintf(buf, sizeof buf, "%s (%zu) %s", a->propnames.items[i], a->propcounts.items[i],
             props_kind_name((int)a->propkinds.items[i]));
    return buf;
}

static const char *label_sess(const App *a, size_t i, int *style)
{
    static char buf[1400];
    const Session *s = &a->sess[i];
    char age[32] = "";
    if (s->last)
        age_of(s->last, age, sizeof age);
    const char *proto = s->proto != PROTO_SSH ? hosts_proto_name(s->proto) : "";
    char state[64] = "";                    /* the last status check */
    if (s->state == PROBE_UP || s->state == PROBE_CLOSED)
        snprintf(state, sizeof state, "  \xE2\x96\xB2 up");   /* ▲ */
    else if (s->state == PROBE_NONAME)
        snprintf(state, sizeof state, "  ? no such name");
    else if (s->state == PROBE_DOWN && s->seen) {
        char was[32];
        age_of(s->seen, was, sizeof was);
        snprintf(state, sizeof state, "  \xE2\x96\xBC DOWN (answered %s)", was);   /* ▼ */
    } else if (s->state == PROBE_DOWN)
        snprintf(state, sizeof state, "  \xE2\x96\xBC DOWN");
    snprintf(buf, sizeof buf, "%s%s%s%s%s%s%s%s%s%s%s", s->live ? "\xE2\x97\x8F " : "  ",
             s->folder, s->folder[0] ? "/" : "", s->name, proto[0] ? "  " : "", proto, state,
             s->info[0] ? "  " : "", s->info, age[0] ? "  " : "", age);
    if (s->state == PROBE_DOWN || s->state == PROBE_NONAME)
        *style = STYLE_MISSING;             /* (red: not answering) */
    if (s->note < 0)
        *style = STYLE_ATTACH;              /* (dim: no note yet) */
    return spot_mark(s->name, buf, style);
}

static void draw_pane(const App *a, int y, int x, int w, int h, const char *title,
                      size_t count, size_t sel, int focused, LabelFn label, int spot)
{
    char head[160];
    const char *arrow = spot ? "\xE2\x96\xB6 " : "";
    if (strchr(title, '('))                 /* caller wrote the count itself */
        snprintf(head, sizeof head, " %s%s", arrow, title);
    else
        snprintf(head, sizeof head, " %s%s (%zu)", arrow, title, count);
    int hattr = A_BOLD | (focused || spot ? A_REVERSE : 0) |
                (spot && g_color ? (int)COLOR_PAIR(CP_HEAD) : 0);
    attron(hattr);
    mvprintw(y, x, "%*s", w, "");
    put(y, x, w, head);
    attroff(hattr);

    int rows = h - 1;
    if (rows <= 0)
        return;
    g_pane_lit = spot;
    size_t first = sel >= (size_t)rows ? sel - (size_t)rows + 1 : 0;
    for (int r = 0; r < rows && first + (size_t)r < count; r++) {
        size_t i = first + (size_t)r;
        int style = STYLE_PLAIN;
        const char *text = label(a, i, &style);
        int attr = 0;
        if (i == sel)
            attr |= focused ? A_REVERSE : A_UNDERLINE;
        if (style == STYLE_SPOT)
            attr |= A_BOLD | (g_color ? COLOR_PAIR(CP_HEAD) : 0);
        else if (style == STYLE_MISSING)
            attr |= COLOR_PAIR(CP_MISSING) | A_DIM;
        else if (style == STYLE_ATTACH || style == STYLE_MENTION)
            attr |= A_DIM;
        attron(attr);
        mvprintw(y + 1 + r, x, "%*s", w, "");
        put(y + 1 + r, x + 1, w - 1, text);
        attroff(attr);
    }
    g_pane_lit = 0;
}

/* Clears a rectangle and draws a frame with a title on the top edge. */
void draw_box(int y, int x, int h, int w, const char *title)
{
    for (int r = 0; r < h; r++)
        mvprintw(y + r, x, "%*s", w, "");
    mvhline(y, x + 1, ACS_HLINE, w - 2);
    mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2);
    mvvline(y + 1, x, ACS_VLINE, h - 2);
    mvvline(y + 1, x + w - 1, ACS_VLINE, h - 2);
    mvaddch(y, x, ACS_ULCORNER);
    mvaddch(y, x + w - 1, ACS_URCORNER);
    mvaddch(y + h - 1, x, ACS_LLCORNER);
    mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
    attron(A_BOLD);
    put(y, x + 2, w - 4, title);
    attroff(A_BOLD);
}

static void draw_pick(const App *a, int rows, int cols)
{
    int w = cols - 4 < 44 ? cols - 4 : 44;
    int shown = (int)a->picks.len;
    if (shown > rows - 8)
        shown = rows - 8;
    if (shown < 1)
        return;
    int h = shown + 2, y = (rows - h) / 2, x = (cols - w) / 2;
    draw_box(y, x, h, w, " Template ");
    size_t first = a->psel >= (size_t)shown ? a->psel - (size_t)shown + 1 : 0;
    for (int r = 0; r < shown && first + (size_t)r < a->picks.len; r++) {
        size_t i = first + (size_t)r;
        int attr = i == a->psel ? A_REVERSE : A_NORMAL;
        attron(attr);
        mvprintw(y + 1 + r, x + 1, "%*s", w - 2, "");
        put(y + 1 + r, x + 2, w - 4, a->picks.items[i]);
        attroff(attr);
    }
}

/* Quick switcher: prompt line, then ranked notes. Sets the cursor spot. */
static void draw_switch(const App *a, int rows, int cols, int *cy, int *cx)
{
    int w = cols - 4 < 72 ? cols - 4 : 72;
    int h = rows - 4 < 18 ? rows - 4 : 18;
    int y = 1, x = (cols - w) / 2;
    draw_box(y, x, h, w, " Open note ");

    char line[300];
    snprintf(line, sizeof line, "> %s", a->input);
    put(y + 1, x + 2, w - 4, line);
    int c = 2 + cells_n(a->input, input_cursor(a));
    *cy = y + 1;
    *cx = x + 2 + (c < w - 5 ? c : w - 5);
    App *wa = (App *)a;
    wa->fld_y = y + 1;
    wa->fld_x = x + 4;
    wa->fld_from = 0;
    mvhline(y + 2, x + 1, ACS_HLINE, w - 2);

    int shown = h - 4;
    if (a->sw.len == 0) {
        attron(A_DIM);
        put(y + 3, x + 2, w - 4, a->input[0] ? "no match: Enter creates it" : "empty vault");
        attroff(A_DIM);
        return;
    }
    size_t first = a->swsel >= (size_t)shown ? a->swsel - (size_t)shown + 1 : 0;
    for (int r = 0; r < shown && first + (size_t)r < a->sw.len; r++) {
        size_t i = first + (size_t)r;
        const Note *n = &a->vault.notes[a->sw.items[i]];
        int ry = y + 3 + r, sel = i == a->swsel;
        if (sel)
            attron(A_REVERSE);
        mvprintw(ry, x + 1, "%*s", w - 2, "");
        put(ry, x + 2, w - 4, n->title);
        int tw = ulen(n->title);
        if (strcmp(n->rel, n->title) != 0 && tw + 4 < w - 4) {
            attron(A_DIM);
            put(ry, x + 4 + tw, w - 6 - tw, n->rel);
            attroff(A_DIM);
        }
        if (sel)
            attroff(A_REVERSE);
    }
}

static void draw_agenda(const App *a, int rows, int cols)
{
    int w = cols - 4 < 96 ? cols - 4 : 96;
    int h = rows - 4;
    int y = 1, x = (cols - w) / 2;
    char title[80];
    snprintf(title, sizeof title, " Tasks (%zu open) ", a->agenda.len);
    draw_box(y, x, h, w, title);
    int asking = a->mode == MODE_TASKIN || a->mode == MODE_TASKDEL;
    int shown = h - (asking ? 6 : 3);
    if (!asking) {
        attron(A_DIM);
        put(y + h - 2, x + 2, w - 4, a->agenda.len
            ? "j/k move  x done  n new  e edit  d due date  Del delete  Enter open the note  Esc close"
            : "n new task  Esc close");
        attroff(A_DIM);
    }
    if (a->agenda.len == 0) {
        put(y + 2, x + 3, w - 6, "No open tasks. n adds one (to today's daily note, under ## Tasks).");
        put(y + 4, x + 3, w - 6, "Or write one in any note: a task is a line like");
        attron(COLOR_PAIR(CP_CODE));
        put(y + 6, x + 5, w - 8, "- [ ] Call the plumber [due:: 2026-12-01]");
        attroff(COLOR_PAIR(CP_CODE));
        return;
    }
    int today = tasks_today(cn_now());
    size_t first = a->agsel >= (size_t)shown ? a->agsel - (size_t)shown + 1 : 0;
    for (int r = 0; r < shown && first + (size_t)r < a->agenda.len; r++) {
        size_t i = first + (size_t)r;
        const Task *t = &a->agenda.items[i];
        int ry = y + 1 + r, sel = i == a->agsel;
        char when[32] = "", hm[8] = "";
        int wattr = A_DIM;
        if (t->remind >= 0 && (t->due || t->kind == TASK_ROUTINE))
            tasks_fmt_time(t->remind, hm);
        if (t->kind == TASK_ROUTINE) {
            snprintf(when, sizeof when, "%s%s%s", hm, *hm ? " " : "", t->repeat);
            wattr = COLOR_PAIR(CP_LINK);
        } else if (t->due && t->due < today) {
            snprintf(when, sizeof when, "overdue");
            wattr = COLOR_PAIR(CP_MISSING) | A_BOLD;
        } else if (t->due == today) {
            snprintf(when, sizeof when, "today%s%s", *hm ? " " : "", hm);
            wattr = COLOR_PAIR(CP_HEAD) | A_BOLD;
        } else if (t->due) {
            char date[16];
            tasks_fmt_date(t->due, date);
            snprintf(when, sizeof when, "%s%s%s", date, *hm ? " " : "", hm);
        }
        if (sel)
            attron(A_REVERSE);
        mvprintw(ry, x + 1, "%*s", w - 2, "");
        if (!sel)
            attron(wattr);
        put(ry, x + 2, 16, when);
        if (!sel)
            attroff(wattr);
        const char *name = a->vault.notes[t->note].title;
        int nw = ulen(name) + 2;
        if (nw > (w - 22) / 3)
            nw = (w - 22) / 3;
        if (t->kind == TASK_REPEATING) {
            Buf tb = {0};
            buf_adds(&tb, t->text);
            buf_adds(&tb, "  \xE2\x86\xBB ");      /* ↻ */
            buf_adds(&tb, t->repeat);
            put(ry, x + 20, w - 22 - nw, tb.s);
            buf_free(&tb);
        } else if (t->text[0]) {
            put(ry, x + 20, w - 22 - nw, t->text);
        } else {
            if (!sel)
                attron(A_DIM);
            put(ry, x + 20, w - 22 - nw, "(empty task)");
            if (!sel)
                attroff(A_DIM);
        }
        if (!sel)
            attron(A_DIM);
        put(ry, x + w - 2 - nw, nw, name);
        if (!sel)
            attroff(A_DIM);
        if (sel)
            attroff(A_REVERSE);
    }
}

static void draw_delete(const App *a, int rows, int cols)
{
    char links[96] = "";
    if (a->delback)
        snprintf(links, sizeof links, "%zu note%s link%s to it.", a->delback,
                 a->delback == 1 ? "" : "s", a->delback == 1 ? "s" : "");
    const char *what = a->purging ? "It leaves the trash for good; this cannot be undone."
        : a->set->delete_permanent ? "It will be deleted for good."
        : "It moves to the trash: T shows it, u puts it back.";
    const char *keys = "y  delete        any other key  cancel";

    int w = ulen(a->delname) + 6;
    if (ulen(what) + 6 > w) w = ulen(what) + 6;
    if (ulen(links) + 6 > w) w = ulen(links) + 6;
    if (ulen(keys) + 6 > w) w = ulen(keys) + 6;
    if (w > cols - 4)
        w = cols - 4;
    int h = a->delback ? 8 : 7;
    int y = (rows - h) / 2, x = (cols - w) / 2;

    attron(COLOR_PAIR(CP_MISSING));
    draw_box(y, x, h, w, a->set->delete_permanent || a->purging ? " Delete for good? "
                                                                : " Delete note? ");
    attroff(COLOR_PAIR(CP_MISSING));
    int r = y + 1;
    attron(A_BOLD);
    put(r++, x + 3, w - 6, a->delname);
    attroff(A_BOLD);
    r++;
    if (a->delback) {
        attron(COLOR_PAIR(CP_MISSING));
        put(r++, x + 3, w - 6, links);
        attroff(COLOR_PAIR(CP_MISSING));
    }
    put(r++, x + 3, w - 6, what);
    attron(A_DIM);
    put(y + h - 2, x + 3, w - 6, keys);
    attroff(A_DIM);
}

/* Draws the preview text in [x0, x0 + w) with line numbers if on, then
 * lights up the cursor line, or the selected lines, across the pane. */
static void draw_text_pane(App *a, const IdxVec *hits, int y0, int x0, int w, int h)
{
    int g = gutter_width(a);
    g_gutter = g;
    g_lnum = a->trashview ? NULL : &a->lnum;
    draw_preview(preview_text(a), hits, y0, x0 + g, w - g, h, a->pscroll);
    g_gutter = 0;
    if (a->msel) {                          /* text selected with the mouse */
        const char *t = preview_text(a);
        int tw = w - g > 0 ? w - g : 1;
        size_t r0, r1;
        int c0, c1, cells = 1;
        wrap_pos(t, tw, t + a->mlo, &r0, &c0);
        wrap_pos(t, tw, t + a->mhi, &r1, &c1);
        if (t[a->mhi] && t[a->mhi] != '\n')
            char_cells(t + a->mhi, &cells);
        c1 += t[a->mhi] == LINKS_EMBED_MARK ? 2 : cells > 0 ? cells : 1;
        for (size_t r = r0; r <= r1; r++) {
            if (r < a->pscroll || r >= a->pscroll + (size_t)h)
                continue;
            int xs = r == r0 ? c0 : 0, xe = r == r1 ? c1 : tw;
            if (xe > tw)
                xe = tw;
            if (xe > xs)
                mvchgat(y0 + (int)(r - a->pscroll), x0 + g + xs, xe - xs, A_REVERSE, 0, NULL);
        }
        return;
    }
    if (a->focus != FOCUS_PREVIEW && !a->zoom)
        return;
    size_t first, last, f2, l2;
    for (size_t i = 0; i + 1 < a->kept.len; i += 2) {      /* kept chunks */
        line_rows(a, a->kept.items[i], &first, &l2);
        line_rows(a, a->kept.items[i + 1], &f2, &last);
        for (size_t r = first; r <= last; r++)
            if (r >= a->pscroll && r < a->pscroll + (size_t)h)
                mvchgat(y0 + (int)(r - a->pscroll), x0, w,
                        g_color ? A_NORMAL : A_UNDERLINE, g_color ? CP_KEPT : 0, NULL);
    }
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    line_rows(a, lo, &first, &l2);
    line_rows(a, hi, &f2, &last);
    for (size_t r = first; r <= last; r++)
        if (r >= a->pscroll && r < a->pscroll + (size_t)h)
            mvchgat(y0 + (int)(r - a->pscroll), x0, w, a->selecting ? A_REVERSE : A_REVERSE | A_DIM,
                    0, NULL);
}

/* The task list's question, at the foot of its box: a field (new task, its
 * words, its due date) or the delete question. */
static void draw_task_ask(App *a, int rows, int cols, int *cy, int *cx)
{
    int w = cols - 4 < 96 ? cols - 4 : 96;
    int h = rows - 4;
    int y = 1, x = (cols - w) / 2, fy = y + h - 4;
    mvhline(fy - 1, x + 1, ACS_HLINE, w - 2);
    for (int r = fy; r < y + h - 1; r++)
        mvprintw(r, x + 1, "%*s", w - 2, "");
    if (a->mode == MODE_TASKDEL) {
        const Task *t = a->agsel < a->agenda.len ? &a->agenda.items[a->agsel] : NULL;
        Buf q = {0};
        buf_adds(&q, "Delete the task \"");
        buf_adds(&q, t ? t->text : "");
        buf_adds(&q, "\" from its note?");
        attron(COLOR_PAIR(CP_MISSING) | A_BOLD);
        put(fy, x + 3, w - 6, q.s);
        attroff(COLOR_PAIR(CP_MISSING) | A_BOLD);
        buf_free(&q);
        attron(A_DIM);
        put(y + h - 2, x + 3, w - 6, "y  delete        any other key  keep it");
        attroff(A_DIM);
        return;
    }
    static const char *label[] = { "", "New task: ", "Due: ", "Task: ", "Due: " };
    const char *lab = label[a->taskq >= 1 && a->taskq <= 4 ? a->taskq : 0];
    int lw = ulen(lab);
    put(fy, x + 3, lw, lab);
    int fw = w - 6 - lw;
    if (fw < 2)
        return;
    const char *s = a->input;
    size_t pos = input_cursor(a);
    int cells = cells_n(s, pos);
    while (cells > fw - 1 && *s) {
        int c;
        s += char_cells(s, &c);
        cells -= c;
    }
    attron(A_REVERSE);
    mvprintw(fy, x + 3 + lw, "%*s", fw, "");
    put(fy, x + 3 + lw, fw, s);
    attroff(A_REVERSE);
    a->fld_y = fy;
    a->fld_x = x + 3 + lw;
    a->fld_from = (size_t)(s - a->input);
    const char *info = a->taskq == TQ_NEW_TEXT ? "What to do. It goes into today's daily note, under ## Tasks."
                     : a->taskq == TQ_EDIT_TEXT ? "Its words; the due date, reminder and repeat stay."
                     : "today, tomorrow, +3 (days), fri, 12-24 or 2026-12-24; empty for none";
    if (a->taskq == TQ_NEW_DUE) {
        static char buf[400];
        snprintf(buf, sizeof buf, "For \"%s\": %s", a->tasknew, info);
        info = buf;
    }
    attron(COLOR_PAIR(CP_LINK));
    put(fy + 1, x + 3, w - 6, info);
    attroff(COLOR_PAIR(CP_LINK));
    attron(A_DIM);
    put(y + h - 2, x + 3, w - 6, a->taskq == TQ_NEW_TEXT ? "Enter  next: the due date        Esc  cancel"
                                                        : "Enter  save        Esc  cancel");
    attroff(A_DIM);
    *cy = fy;
    *cx = x + 3 + lw + cells;
}

/* Centred box with a one-line text field, for new note and rename. Puts the
 * cursor at the end of the text; long text scrolls to keep the end shown. */
static void draw_input(const App *a, int rows, int cols, int *cy, int *cx)
{
    char title[600], info[600] = "";
    const char *keys = a->mode == MODE_RENAME ? "Enter  rename        Esc  cancel"
                                              : "Enter  create        Esc  cancel";
    if (a->mode == MODE_RENAME && a->restoring) {
        snprintf(title, sizeof title, " Put back '%s' ", a->input[0] ? a->input : a->delname);
        snprintf(info, sizeof info, "Where it goes; change it to put it elsewhere (Tab: folders).");
        keys = "Enter  put back        Esc  cancel";
    } else if (a->mode == MODE_RENAME && a->renaming_prop) {
        snprintf(title, sizeof title, " Rename property '%s' ", a->delname);
        snprintf(info, sizeof info, "In %zu note%s; links and values stay as they are.",
                 a->delback, a->delback == 1 ? "" : "s");
    } else if (a->mode == MODE_RENAME) {
        snprintf(title, sizeof title, " Rename '%s' ", a->delname);
        if (a->delback)
            snprintf(info, sizeof info, "%zu note%s link%s here; %s updated.", a->delback,
                     a->delback == 1 ? "" : "s", a->delback == 1 ? "s" : "",
                     a->delback == 1 ? "its link will be" : "their links will be");
    } else if (a->newsess) {
        snprintf(title, sizeof title, " New session ");
    } else if (a->tpl[0]) {
        snprintf(title, sizeof title, " New note from %s ", a->tpl);
    } else {
        snprintf(title, sizeof title, " New note ");
    }
    if (a->mode == MODE_NEW && a->newsess)
        snprintf(info, sizeof info, "user@host, with :port or a folder/ if you like (work/admin@web01:2222)");
    else if (a->mode == MODE_NEW)
        snprintf(info, sizeof info, "Title, or folder/title (Tab: folders). An existing note opens.");
    if (a->tabhint[0])
        snprintf(info, sizeof info, "Tab: %s", a->tabhint);

    int w = 56;
    if (ulen(title) + 6 > w) w = ulen(title) + 6;
    if (ulen(info) + 6 > w) w = ulen(info) + 6;
    if (w > cols - 4)
        w = cols - 4;
    int h = 7;
    int y = (rows - h) / 2, x = (cols - w) / 2;

    draw_box(y, x, h, w, title);
    int fw = w - 6;                         /* the field, in cells */
    if (fw < 2)
        return;
    const char *s = a->input;
    size_t pos = input_cursor(a);
    int cells = cells_n(s, pos);            /* (up to the cursor) */
    while (cells > fw - 1 && *s) {          /* drop from the left until the cursor fits */
        int c;
        s += char_cells(s, &c);
        cells -= c;
    }
    attron(A_REVERSE);
    mvprintw(y + 2, x + 3, "%*s", fw, "");
    put(y + 2, x + 3, fw, s);
    attroff(A_REVERSE);
    App *wa = (App *)a;                     /* (a click finds the text here) */
    wa->fld_y = y + 2;
    wa->fld_x = x + 3;
    wa->fld_from = (size_t)(s - a->input);
    if (info[0]) {
        if (a->mode == MODE_RENAME)
            attron(COLOR_PAIR(CP_LINK));
        put(y + 3, x + 3, fw, info);
        if (a->mode == MODE_RENAME)
            attroff(COLOR_PAIR(CP_LINK));
    }
    attron(A_DIM);
    put(y + h - 2, x + 3, fw, keys);
    attroff(A_DIM);
    *cy = y + 2;
    *cx = x + 3 + cells;
}

/* The key list; when the window is too short for it, Space shows the rest. */
typedef struct {
    const char *s;          /* where the row's text starts, in its HELP line */
    int n;                  /* its bytes */
    int indent;             /* columns before it (a continuation) */
    int bold;               /* a section's name */
} HelpRow;

/* HELP wrapped to `width` columns: a line too long goes on under its
 * description (or under its text), broken at a space if it can be. */
static int help_wrap(const char *const *text, int width, HelpRow *rows, int max)
{
    int r = 0;
    for (int i = 0; text[i] && r < max; i++) {
        const char *s = text[i];
        int indent = 0;
        while (r < max) {
            int avail = width - indent, chars = 0;
            if (avail < 1)
                avail = 1;
            const char *p = s, *cut = NULL;
            while (*p && chars < avail) {
                if (*p == ' ' && p > s)
                    cut = p;
                p++;
                while ((*p & 0xC0) == 0x80)  /* (one character, however many bytes) */
                    p++;
                chars++;
            }
            int bold = text == HELP && indent == 0 && text[i][0] != ' ';
            if (!*p) {
                rows[r++] = (HelpRow){ s, (int)strlen(s), indent, bold };
                break;
            }
            const char *end = cut ? cut : p;
            rows[r++] = (HelpRow){ s, (int)(end - s), indent, bold };
            s = end;
            while (*s == ' ')
                s++;
            if (!*s)
                break;
            indent = text == HELP && text[i][0] == ' ' ? 19 : 2;
            if (indent > width / 2)
                indent = 2;
        }
    }
    return r;
}

/* ?: the keys, in a box that scrolls (key_help) when they do not fit. */
static void draw_help(App *a, int rows, int cols)
{
    const char *const *text = a->out.len ? (const char *const *)a->out.items : HELP;
    int w = 24;
    for (int i = 0; text[i]; i++)           /* widest line, plus the frame */
        if (ulen(text[i]) + 4 > w)
            w = ulen(text[i]) + 4;
    if (w > cols - 2)
        w = cols - 2;
    static HelpRow hr[20000];
    int n = help_wrap(text, w - 4, hr, 20000);
    int h = n + 2 < rows - 2 ? n + 2 : rows - 2;
    if (h < 3)
        h = 3;
    int page = h - 2, last = n > page ? n - page : 0;
    if (a->help_top > last)
        a->help_top = last;
    if (a->help_top < 0)
        a->help_top = 0;
    a->help_rows = n;
    a->help_page = page;
    int top = a->help_top;
    char title[160];
    const char *what = a->out.len ? a->outtitle : "Keys";
    if (n > page)
        snprintf(title, sizeof title, " %.60s %d\xE2\x80\x93%d of %d  \xE2\x86\x91\xE2\x86\x93 PgDn scroll, q closes ",
                 what, top + 1, top + page < n ? top + page : n, n);
    else
        snprintf(title, sizeof title, " %.60s  (q closes) ", what);
    int y = (rows - h) / 2, x = (cols - w) / 2;
    draw_box(y, x, h, w, title);
    char line[700];
    for (int i = top; i < n && i - top < page; i++) {
        int k = snprintf(line, sizeof line, "%*s", hr[i].indent, "");
        snprintf(line + k, sizeof line - (size_t)k, "%.*s", hr[i].n, hr[i].s);
        if (hr[i].bold)
            attron(A_BOLD);
        put(y + 1 + i - top, x + 2, w - 4, line);
        if (hr[i].bold)
            attroff(A_BOLD);
    }
}

/* z: just the note (or the deleted one), edge to edge. */
static void draw_zoomed(App *a, const Note *n, int rows, int cols)
{
    const TrashItem *t = trash_cur(a);
    attron(A_BOLD | A_REVERSE);
    mvprintw(0, 0, "%*s", cols, "");
    put(0, 1, cols - 2, a->trashview ? (t ? t->restore_as : "") : note_label(n));
    attroff(A_BOLD | A_REVERSE);
    IdxVec none = {0};
    draw_text_pane(a, a->trashview ? &none : &a->hits, 1, 0, cols, rows - 2);
}

/* The left pane: notes, or the tag, property or trash list. */
static void draw_left(const App *a, int rows, const Layout *L)
{
    int f = a->focus == FOCUS_LIST, h = rows - 1;
    if (a->trashview)
        draw_pane(a, 0, 0, L->lw, h, "Trash", a->trash.len, a->trsel, f, label_trash,
                  lit(FOCUS_LIST));
    else if (a->sessview)
    {
        char head[160];
        snprintf(head, sizeof head, a->sessq[0] ? "Sessions /%.120s" : "Sessions", a->sessq);
        draw_pane(a, 0, 0, L->lw, h, head, a->nsess, a->sesssel, f, label_sess,
                  lit(FOCUS_LIST));
    }
    else if (a->propview)
        draw_pane(a, 0, 0, L->lw, h, "Properties", a->propnames.len, a->prsel, f, label_prop,
                  lit(FOCUS_LIST));
    else if (a->tagview)
        draw_pane(a, 0, 0, L->lw, h, "Tags", a->tagnames.len, a->tsel, f, label_tag,
                  lit(FOCUS_LIST));
    else
        draw_pane(a, 0, 0, L->lw, h, "Notes", a->view.len, a->sel, f, label_list,
                  lit(FOCUS_LIST));
    mvvline(0, L->lw, ACS_VLINE, rows - 1);
}

/* The right side in the trash: the deleted note, and what to do with it. */
static void draw_trash_side(App *a, const Layout *L)
{
    const TrashItem *t = trash_cur(a);
    int ta = A_BOLD | (a->focus == FOCUS_PREVIEW ? A_REVERSE : 0);
    attron(ta);
    put(0, L->rx + 1, L->rw - 2, t ? t->restore_as : "The trash is empty");
    attroff(ta);
    if (t) {
        char age[32], info[700];
        age_of(t->deleted, age, sizeof age);
        snprintf(info, sizeof info, "deleted %s, in .trash/%s.md", age, t->rel);
        int tx = L->rx + 1 + ulen(t->restore_as) + 2;
        attron(A_DIM);
        if (tx < L->rx + L->rw - 4)
            put(0, tx, L->rx + L->rw - 1 - tx, info);
        attroff(A_DIM);
        IdxVec none = {0};
        draw_text_pane(a, &none, 1, L->rx + 1, L->pv_w, L->pv_h);
    } else {
        put(2, L->rx + 1, L->pv_w, a->set->delete_permanent
            ? "Deleted notes are removed for good (delete_mode = permanent)."
            : "Notes you delete with D land here, and can be put back.");
    }
    mvhline(1 + L->pv_h, L->rx, ACS_HLINE, L->rw);
    int by = 2 + L->pv_h;
    attron(A_DIM);
    put(by + 1, L->rx + 1, L->rw - 2, "Enter  put it back (you can change where)");
    put(by + 2, L->rx + 1, L->rw - 2, "D      delete it for good");
    put(by + 3, L->rx + 1, L->rw - 2, "Esc    back to your notes");
    attroff(A_DIM);
}

/* After a search, scroll so the first match is at least 2 rows down. */
static void scroll_to_first_hit(App *a)
{
    a->scroll_to_hit = 0;
    if (!a->hits.len)
        return;
    const char *body = a->disp.s;
    int pw, ph;
    preview_size(a, &pw, &ph);
    size_t total = wrap_row(body, pw, NULL);
    size_t max = total > (size_t)ph ? total - (size_t)ph : 0;
    size_t row = wrap_row(body, pw, body + a->hits.items[0]);
    size_t want = row > 2 ? row - 2 : 0;
    a->pscroll = want < max ? want : max;
}

/* The right side for a note: its title and tags, the preview, and the
 * backlinks and links panes below. */
static void draw_note_side(App *a, const Note *n, const Layout *L)
{
    const char *ttl = n ? note_label(n) : "(no notes)";
    char lt[700];
    int spot = lit(FOCUS_PREVIEW);
    if (spot) {                             /* (the tutorial: go here) */
        snprintf(lt, sizeof lt, "\xE2\x96\xB6 %s", ttl);
        ttl = lt;
    }
    int ta = A_BOLD | (a->focus == FOCUS_PREVIEW || spot ? A_REVERSE : 0) |    /* the focus */
             (spot && g_color ? (int)COLOR_PAIR(CP_HEAD) : 0);
    attron(ta);
    put(0, L->rx + 1, L->rw - 2, ttl);
    attroff(ta);
    if (n && n->tags.len) {
        Buf tg = {0};
        for (size_t k = 0; k < n->tags.len; k++) {
            buf_adds(&tg, " #");
            buf_adds(&tg, n->tags.items[k]);
        }
        int tx = L->rx + 1 + ulen(ttl) + 1;
        if (tx < L->rx + L->rw - 4) {
            attron(A_DIM | COLOR_PAIR(CP_LINK));
            put(0, tx, L->rx + L->rw - 1 - tx, tg.s);
            attroff(A_DIM | COLOR_PAIR(CP_LINK));
        }
        buf_free(&tg);
    }

    if (n) {
        if (a->scroll_to_hit)
            scroll_to_first_hit(a);
        draw_text_pane(a, &a->hits, 1, L->rx + 1, L->pv_w, L->pv_h);
    } else {
        put(2, L->rx + 1, L->pv_w, "No notes here. Press n to create one.");
    }
    mvhline(1 + L->pv_h, L->rx, ACS_HLINE, L->rw);

    int by = 2 + L->pv_h, half = L->rw / 2;
    char bhead[96];
    if (a->ment.len)
        snprintf(bhead, sizeof bhead, "Backlinks (%zu) + %zu unlinked", a->back.len, a->ment.len);
    else
        snprintf(bhead, sizeof bhead, "Backlinks (%zu)", a->back.len);
    draw_pane(a, by, L->rx, half, L->bh, bhead, a->back.len + a->ment.len, a->bsel,
              a->focus == FOCUS_BACK, label_back, lit(FOCUS_BACK));
    mvvline(by, L->rx + half, ACS_VLINE, L->bh);
    draw_pane(a, by, L->rx + half + 1, L->rw - half - 1, L->bh, "Links",
              links_count(a), a->lsel, a->focus == FOCUS_LINKS, label_link, lit(FOCUS_LINKS));
}

/* The status bar's text: the prompt, a message, or the keys that work here. */
static void status_text(const App *a, char *bar, size_t n)
{
    switch (a->mode) {
    case MODE_SEARCH: snprintf(bar, n, " /%s", a->input); return;
    case MODE_GOTO:
        if (a->input[0])
            snprintf(bar, n, " :%s", a->input);
        else                                /* (the cursor goes after the colon) */
            snprintf(bar, n, " :");
        return;
    case MODE_DELETE: snprintf(bar, n, " %s", a->input); return;
    case MODE_NEW:
        snprintf(bar, n, " New note: type a title  Enter create  Esc cancel");
        return;
    case MODE_RENAME:
        snprintf(bar, n, " Rename: edit the name  Enter rename  Esc cancel");
        return;
    case MODE_TASKIN:
        if (a->msg[0])
            snprintf(bar, n, " %s", a->msg);
        else
            snprintf(bar, n, " %s  Enter %s  Esc cancel", a->taskq == TQ_NEW_TEXT ? "New task: type what to do"
                     : a->taskq == TQ_EDIT_TEXT ? "Edit the task" : "Due date",
                     a->taskq == TQ_NEW_TEXT ? "next" : "save");
        return;
    case MODE_TASKDEL:
        snprintf(bar, n, " Delete the task? y deletes, any other key keeps it");
        return;
    case MODE_PICK:
        snprintf(bar, n, " Template: j/k move  Enter choose  Esc cancel");
        return;
    case MODE_SWITCH:
        snprintf(bar, n, " Up/Down or Ctrl-N/Ctrl-P move  Enter open  Esc cancel");
        return;
    }
    int pv = a->mode == MODE_NORMAL && a->focus == FOCUS_PREVIEW && !a->zoom;
    if (a->msg[0])
        snprintf(bar, n, " %s", a->msg);
    else if (a->selecting)
        snprintf(bar, n,
                 " selecting lines: \xE2\x86\x91\xE2\x86\x93 extend  + keep, pick another  "
                 "y copy  Esc cancel");
    else if (a->kept.len && (a->focus == FOCUS_PREVIEW || a->zoom))
        snprintf(bar, n,
                 " %zu chunk%s kept: v and + add more, + on one drops it  y copies them  Esc clears",
                 a->kept.len / 2, a->kept.len > 2 ? "s" : "");
    else if (pv && a->ssh_pane[0])
        snprintf(bar, n,
                 " ! run block  c capture  \xE2\x86\x91\xE2\x86\x93 move  v select  y copy  "
                 "\xE2\x86\x90 back  ? keys");
    else if (pv)
        snprintf(bar, n,
                 " \xE2\x86\x91\xE2\x86\x93 move  v select  + keep  :5-15 lines  y copy  # numbers  "
                 "z full screen  \xE2\x86\x90 back  Enter edit");
    else if (a->zoom)
        snprintf(bar, n,
                 " \xE2\x86\x91\xE2\x86\x93 scroll  PgUp/PgDn page  y copy  v select lines  "
                 "z or Esc: back");
    else if (a->focus == FOCUS_PREVIEW)
        snprintf(bar, n,
                 " \xE2\x86\x91\xE2\x86\x93 scroll  PgUp/PgDn page  y copy  v select lines  "
                 "z full screen  \xE2\x86\x90 back  Enter edit");
    else if (a->trashview && a->focus == FOCUS_LIST)
        snprintf(bar, n, " trash: Enter put back  D delete for good  Esc back to notes");
    else if (a->sessview && a->focus == FOCUS_LIST && session_cur(a))
        snprintf(bar, n, " %s  \xC2\xB7  Enter connect  e edit  n new  r refresh  Esc back",
                 session_cur(a)->where);
    else if (a->sessview && a->focus == FOCUS_LIST)
        snprintf(bar, n, " sessions: n adds one  Esc back");
    else if (a->propview && a->focus == FOCUS_LIST)
        snprintf(bar, n, " properties: Enter notes with it  R rename it everywhere  Esc back");
    else if (a->focus == FOCUS_BACK && a->bsel >= a->back.len && a->ment.len)
        snprintf(bar, n,
                 " unlinked mention: Enter go to it  L link it  Tab next pane  ? more keys");
    else if (a->query[0])
        snprintf(bar, n, " filter: %s  (%zu)  Esc clears  / edit  ? help",
                 a->query, a->view.len);
    else if (a->ssh_pane[0])
        snprintf(bar, n, " %s: c capture screen  \xE2\x86\x92 then ! run a block  "
                 "Enter open  ? keys", a->ssh_host);
    else
        snprintf(bar, n,
                 " Enter open  Tab pane  o find  / search  t tags  n new  "
                 "d daily  a tasks  ? more keys  q quit");
}

/* The keys the tutorial's step wants, lit where the status bar names them
 * (a key is the first word of a "key what" pair there). */
static void light_keys(const char *bar, int y, int cols)
{
    const char *want = tut_spot_keys();
    if (!want)
        return;
    for (const char *w = want; *w; ) {
        size_t wl = strcspn(w, " ");
        for (const char *p = bar; (p = strstr(p, " ")) != NULL; p++) {
            const char *k = p + 1;
            if (!strncmp(k, w, wl) && k[wl] == ' ' && k[wl + 1] != ' ') {
                char pre[1700];
                snprintf(pre, sizeof pre, "%.*s", (int)(k - bar), bar);
                int x = ulen(pre), c = mdt_cells(k, wl);
                if (x + c <= cols)
                    mvchgat(y, x, c, A_BOLD, g_color ? CP_HEAD : 0, NULL);
            }
        }
        w += wl;
        while (*w == ' ')
            w++;
    }
}

/* Whatever the mode puts over the screen: a box, a picker, the prompt's
 * cursor and Tab choices. */
static void draw_overlay(App *a, const char *bar, int rows, int cols, int *cy, int *cx)
{
    (void)bar;
    switch (a->mode) {
    case MODE_NEW: case MODE_RENAME:
        draw_input(a, rows, cols, cy, cx);
        break;
    case MODE_SEARCH: case MODE_GOTO: {
        int c = 2 + cells_n(a->input, input_cursor(a));     /* (" /" or " :", then the text) */
        *cy = rows - 1;
        *cx = c < cols - 1 ? c : cols - 1;
        a->fld_y = rows - 1;
        a->fld_x = 2;
        a->fld_from = 0;
        if (a->mode == MODE_GOTO && !a->input[0] && !a->tabhint[0] && rows > 2) {
            attron(A_REVERSE | A_DIM);       /* what : takes, until something is typed */
            mvprintw(rows - 2, 0, "%*s", cols, "");
            put(rows - 2, 0, cols, " :20 a line, :5-15 lines  \xC2\xB7  :tutorial :tasks "
                ":check :config ... a command (Tab lists them)");
            attroff(A_REVERSE | A_DIM);
        }
        if (a->tabhint[0] && rows > 2) {     /* the choices, just above the prompt */
            attron(A_REVERSE | A_DIM);
            mvprintw(rows - 2, 0, "%*s", cols, "");
            Buf hb = {0};
            buf_adds(&hb, " Tab: ");
            buf_adds(&hb, a->tabhint);
            put(rows - 2, 0, cols, hb.s);
            buf_free(&hb);
            attroff(A_REVERSE | A_DIM);
        }
        break;
    }
    case MODE_PICK:   draw_pick(a, rows, cols); break;
    case MODE_SWITCH: draw_switch(a, rows, cols, cy, cx); break;
    case MODE_HELP:   draw_help(a, rows, cols); break;
    case MODE_AGENDA: draw_agenda(a, rows, cols); break;
    case MODE_TASKIN: case MODE_TASKDEL:
        draw_agenda(a, rows, cols);
        draw_task_ask(a, rows, cols, cy, cx);
        break;
    case MODE_DELETE: draw_delete(a, rows, cols); break;
    case MODE_RUN: case MODE_RUNBOOK: draw_run(a, rows, cols); break;
    case MODE_MENU:   draw_menu(a, rows, cols); break;
    }
}

int g_tut_rows;

int tut_box_rows(int rows)
{
    if (!g_tut_rows)
        return 0;
    if (rows < 18)
        return 3;
    int h = tut_text_rows(COLS) + 2, most = rows * 2 / 5;   /* (the text, and its borders) */
    if (h > most)
        h = most;
    return h < 5 ? 5 : h;
}

void screen_size(int *rows, int *cols)
{
    getmaxyx(stdscr, *rows, *cols);
    *rows -= tut_box_rows(*rows);
}

int zoomed(const App *a)
{
    int rows, cols;
    screen_size(&rows, &cols);
    return a->zoom || cols < ZOOM_BELOW;
}

/* Draws the screen and reports the cursor spot (cy, cx), or -1 to hide it. */
void draw(App *a, int *cy, int *cx)
{
    int rows, cols;
    screen_size(&rows, &cols);
    erase();
    *cy = *cx = -1;

    if (rows < 6 || cols < 20) {
        mvaddstr(0, 0, "Terminal too small");
        return;
    }
    Layout L;
    layout(rows, cols, &L);
    const Note *n = current(a);

    if (zoomed(a) && (n || a->trashview)) {
        draw_zoomed(a, n, rows, cols);
    } else if (cols < ZOOM_BELOW) {          /* (narrow, and no note to show) */
        mvaddstr(0, 0, a->query[0] ? "No notes match: Esc clears the search" : "No notes");
    } else {
        draw_left(a, rows, &L);
        if (a->trashview)
            draw_trash_side(a, &L);
        else
            draw_note_side(a, n, &L);
    }

    char bar[1700];
    status_text(a, bar, sizeof bar);
    attron(A_REVERSE);
    mvprintw(rows - 1, 0, "%*s", cols, "");
    put(rows - 1, 0, cols, bar);
    attroff(A_REVERSE);
    if (a->mode == MODE_NORMAL)
        light_keys(bar, rows - 1, cols);
    draw_overlay(a, bar, rows, cols, cy, cx);
}

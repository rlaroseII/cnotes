/*
 * The mouse: exact text selection and copying in the preview, clicks and
 * double-clicks in the panes, the wheel.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"
#include "hosts.h"

#include <stdlib.h>
#include <string.h>

/* Text selected with the mouse, as shown: without the preview's marks, and
 * a property row as "name: value". */
static char *mouse_text(const char *lo, const char *hi)
{
    Buf b = {0};
    for (const char *p = lo; p < hi; p++) {
        if (*p == PROP_NAME_END) {
            while (b.len && b.s[b.len - 1] == ' ')
                b.len--;
            buf_adds(&b, ": ");
            for (int k = 0; k < 2 && p + 1 < hi && p[1] == ' '; k++)
                p++;
        } else if (*p != LINKS_EMBED_MARK && *p != PROP_ROW && *p != MDT_ROW &&
                   *p != MDT_HEAD && *p != '\r') {
            buf_add(&b, p, 1);
        }
    }
    if (!b.s)
        buf_add(&b, "", 0);
    else
        b.s[b.len] = '\0';
    return buf_take(&b);
}

/* Copies what the mouse selected, and says what it was. */
void mouse_copy(App *a)
{
    const char *t = preview_text(a);
    int c;
    const char *end = t + a->mhi + (t[a->mhi] ? char_cells(t + a->mhi, &c) : 0);
    char *text = mouse_text(t + a->mlo, end);
    size_t nl = 0, n = strlen(text);
    for (size_t i = 0; i < n; i++)
        nl += text[i] == '\n';
    char what[96];
    if (nl == 0 || (nl == 1 && text[n - 1] == '\n')) {
        char shown[64];
        size_t k = 0;
        for (const char *p = text; *p && *p != '\n' && k < 40; p++)
            shown[k++] = *p;
        while (k && ((unsigned char)shown[k - 1] & 0xc0) == 0x80)
            k--;                            /* not half a character */
        if (k && (unsigned char)shown[k - 1] >= 0xc0)
            k--;
        shown[k] = '\0';
        snprintf(what, sizeof what, "\"%s%s\"", shown, strlen(text) - nl > k ? "..." : "");
    } else {
        size_t lines = nl + (text[n - 1] != '\n');
        snprintf(what, sizeof what, "%zu lines", lines);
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

/* The word around offset `off` of the preview: a double-click selects it. */
static void word_at(const char *t, size_t off, size_t *lo, size_t *hi)
{
    static const char *const stop = " \t\n\r\"'()[]{}<>,;|`\x01\x02\x03";
    *lo = *hi = off;
    if (!t[off] || strchr(stop, t[off]))
        return;
    while (*lo > 0 && !strchr(stop, t[*lo - 1]))
        (*lo)--;
    size_t e = off;
    while (t[e + 1] && !strchr(stop, t[e + 1]))
        e++;
    while (e > *lo && ((unsigned char)t[e] & 0xc0) == 0x80)
        e--;                                /* the start of the last character */
    *hi = e;
}

/* The pane at (y, x), outside the preview text: FOCUS_*, the item row in
 * it (-1 for its title), or -1 if none. */
static int pane_at(const App *a, int y, int x, int rows, const Layout *L, int *item)
{
    *item = -1;
    if (zoomed(a))
        return -1;
    if (x < L->lw && y < rows - 1) {
        *item = y - 1;
        return FOCUS_LIST;
    }
    if (x <= L->rx)
        return -1;
    if (y == 0)
        return FOCUS_PREVIEW;
    int by = 2 + L->pv_h, half = L->rw / 2;
    if (a->trashview || y < by || y >= by + L->bh)
        return -1;
    *item = y - by - 1;
    return x < L->rx + half ? FOCUS_BACK : x > L->rx + half ? FOCUS_LINKS : -1;
}

/* The selected item and the number of items of a pane. */
static void pane_sel(const App *a, int pane, size_t *sel, size_t *count)
{
    const Note *n = current(a);
    switch (pane) {
    case FOCUS_BACK:
        *sel = a->bsel;
        *count = a->back.len + a->ment.len;
        break;
    case FOCUS_LINKS:
        *sel = a->lsel;
        *count = n ? links_count(a) : 0;
        break;
    default:
        *sel = a->trashview ? a->trsel : a->sessview ? a->sesssel : a->propview ? a->prsel
             : a->tagview ? a->tsel : a->sel;
        *count = a->trashview ? a->trash.len : a->sessview ? a->nsess
               : a->propview ? a->propnames.len : a->tagview ? a->tagnames.len : a->view.len;
    }
}

/* Where a mouse report landed. */
typedef struct {
    Layout L;
    int rows, ph;           /* screen rows; preview text rows */
    int in_pv;              /* on the note's text */
    int pane, item;         /* else the pane (-1: none) and its row (-1: title) */
    const char *t;          /* the preview's text */
    size_t off;             /* the character under it (or the drag's edge) */
} Spot;

/* Works out the Spot. A drag past the preview's edge scrolls it. */
static void mouse_spot(App *a, const MEVENT *ev, Spot *s)
{
    int cols;
    screen_size(&s->rows, &cols);
    layout(s->rows, cols, &s->L);
    int z = zoomed(a);
    int py = 1, px = z ? 0 : s->L.rx + 1, pw = z ? cols : s->L.pv_w;
    s->ph = z ? s->rows - 2 : s->L.pv_h;
    int g = gutter_width(a), tw = pw - g > 0 ? pw - g : 1;
    int have = current(a) || trash_cur(a);
    s->in_pv = have && ev->y >= py && ev->y < py + s->ph && ev->x >= px && ev->x < px + pw;
    s->t = preview_text(a);
    s->off = 0;
    if (s->in_pv || a->mdrag) {
        int y = ev->y;
        if (y < py) {                       /* dragged past the edge: scroll */
            y = py;
            if (a->mdrag)
                scroll_rows(a, -1);
        } else if (y >= py + s->ph) {
            y = py + s->ph - 1;
            if (a->mdrag)
                scroll_rows(a, 1);
        }
        int col = ev->x - px - g;
        s->off = text_at(s->t, tw, a->pscroll + (size_t)(y - py), col < 0 ? 0 : col);
    }
    s->item = -1;
    s->pane = s->in_pv ? FOCUS_PREVIEW : pane_at(a, ev->y, ev->x, s->rows, &s->L, &s->item);
}

/* The wheel: scrolls the preview, or moves the bar in a pane. */
static void mouse_wheel(App *a, const Spot *s, int dir)
{
    if (s->in_pv || s->pane == FOCUS_PREVIEW) {
        scroll_rows(a, dir * 3);
        size_t top, bottom;
        line_rows(a, a->cur, &top, &bottom);
        if (top < a->pscroll || top >= a->pscroll + (size_t)s->ph)
            cursor_to_top(a);               /* the bar stays in view */
    } else if (s->pane >= 0) {
        a->focus = s->pane;
        for (int k = 0; k < 3; k++)
            key_normal(a, dir > 0 ? KEY_DOWN : KEY_UP);
    }
}

/* The button let go after a press in the preview: a drag copies what it
 * covered, a double-click the word, a click moves the bar. */
static void preview_release(App *a, const Spot *s, int dbl)
{
    size_t off = s->off;
    a->mdrag = 0;
    if (a->msel || off != a->manchor) {     /* a drag (some terminals report no
                                             * moves between press and release) */
        a->msel = 1;
        a->mlo = off < a->manchor ? off : a->manchor;
        a->mhi = off < a->manchor ? a->manchor : off;
        a->mlast_ms = 0;
        mouse_copy(a);
        return;
    }
    const char *t = s->t;
    if (dbl) {                              /* a double-click: the word */
        word_at(t, off, &a->mlo, &a->mhi);
        if (t[a->mlo] && t[a->mlo] != '\n' && !strchr(" \t", t[a->mlo])) {
            a->msel = 1;
            mouse_copy(a);
        }
        return;
    }
    size_t line = 0;                        /* a click: the bar goes there */
    for (size_t i = 0; i < off && t[i]; i++)
        line += t[i] == '\n';
    a->cur = line;
}

/* A click in a pane: its title focuses it, a row selects (double: opens). */
static void pane_click(App *a, const Spot *s, int dbl)
{
    int pane = s->pane;
    if (pane < 0)
        return;
    if (s->item < 0 || pane == FOCUS_PREVIEW) {
        if (pane == FOCUS_PREVIEW && (current(a) || a->trashview))
            cursor_to_top(a);
        if (pane != FOCUS_PREVIEW || current(a) || a->trashview)
            a->focus = pane;
        return;
    }
    a->focus = pane;
    size_t sel, count;
    pane_sel(a, pane, &sel, &count);
    int vis = pane == FOCUS_LIST ? s->rows - 2 : s->L.bh - 1;
    size_t first = sel >= (size_t)vis ? sel - (size_t)vis + 1 : 0, want = first + (size_t)s->item;
    if (want >= count)
        return;
    while (sel != want) {                   /* step there, as the keys would */
        key_normal(a, want > sel ? KEY_DOWN : KEY_UP);
        size_t was = sel;
        pane_sel(a, pane, &sel, &count);
        if (sel == was)
            break;
    }
    if (dbl)
        key_normal(a, '\n');                /* a double-click opens it */
}

/* Clicks, drags and the wheel. In the note's text a drag selects exactly
 * the characters it passes over and copies them on release; a double-click
 * selects a word. Elsewhere a click selects, a double-click opens. */
static void one_mouse_event(App *a, MEVENT ev)
{
    cn_log("mouse: x %d y %d buttons %#lx", ev.x, ev.y, (unsigned long)ev.bstate);
    Spot s;
    mouse_spot(a, &ev, &s);
    mmask_t b = ev.bstate;

    if (b & (BUTTON4_PRESSED | BUTTON5_PRESSED)) {
        mouse_wheel(a, &s, b & BUTTON4_PRESSED ? -1 : 1);
        return;
    }
    if (b & (BUTTON3_PRESSED | BUTTON3_CLICKED)) {     /* right-click: copy again */
        if (!s.in_pv && s.pane == FOCUS_LIST && s.item >= 0) {
            a->msel = 0;                    /* on a row of the list: its menu */
            size_t was, count;
            pane_sel(a, FOCUS_LIST, &was, &count);
            pane_click(a, &s, 0);
            size_t now;
            pane_sel(a, FOCUS_LIST, &now, &count);
            int rows_shown = s.rows - 2;    /* (the row clicked, if it exists) */
            size_t first = was >= (size_t)rows_shown ? was - (size_t)rows_shown + 1 : 0;
            if (first + (size_t)s.item < count)
                menu_open(a, ev.y, ev.x);
            return;
        }
        if (a->msel)
            mouse_copy(a);
        else if (s.in_pv)
            snprintf(a->msg, sizeof a->msg, "drag over text to copy it (Shift+right-click: "
                     "the terminal's menu)");
        return;
    }
    if (b & REPORT_MOUSE_POSITION) {        /* dragging */
        if (a->mdrag) {
            a->mlo = s.off < a->manchor ? s.off : a->manchor;
            a->mhi = s.off < a->manchor ? a->manchor : s.off;
            a->msel = a->msel || s.off != a->manchor;
        }
        return;
    }
    if (b & BUTTON1_PRESSED) {
        a->msel = 0;
        a->msg[0] = '\0';
        if (s.in_pv) {
            a->focus = FOCUS_PREVIEW;
            a->selecting = 0;
            a->kept.len = 0;
            a->mdrag = 1;
            a->manchor = a->mlo = a->mhi = s.off;
        }
        return;
    }
    if (!(b & (BUTTON1_RELEASED | BUTTON1_CLICKED)))
        return;
    long long tnow = now_ms();              /* a second click within 400 ms */
    size_t key = s.in_pv ? s.off : ((size_t)1 << 40) + ((size_t)ev.y << 16) + (size_t)ev.x;
    int dbl = tnow - a->mlast_ms < 400 && a->mlast_off == key;
    a->mlast_ms = dbl ? 0 : tnow;
    a->mlast_off = key;
    if (a->mdrag)
        preview_release(a, &s, dbl);
    else
        pane_click(a, &s, dbl);
}

/* The mouse report being handled: the main loop reads every report that
 * is waiting (mouse_reports) and hands each to the keys as KEY_MOUSE. */
static MEVENT g_mev;
static int g_mev_ok;

int mouse_reports(MEVENT *out, int max)
{
    int n = 0;
    while (n < max && getmouse(&out[n]) == OK)
        n++;
    return n;
}

void mouse_set(const MEVENT *ev)
{
    g_mev = *ev;
    g_mev_ok = 1;
}

int mouse_take(MEVENT *ev)
{
    if (!g_mev_ok)
        return getmouse(ev);                /* (not from the main loop) */
    *ev = g_mev;
    g_mev_ok = 0;
    return OK;
}

void mouse_event(App *a)
{
    MEVENT ev;
    if (mouse_take(&ev) != OK) {
        cn_log("mouse: unreadable report");
        return;
    }
    one_mouse_event(a, ev);
}

/* ------------------------------------------------------- right-click menu */

/* The menu for the row under the bar of the left list: what makes sense
 * there, each with the key that does it (so the menu teaches the keys). */
void menu_open(App *a, int y, int x)
{
    int n = 0;
    const Note *note = a->sessview ? session_note(a) : current(a);
    if (a->trashview || a->tagview || a->propview)
        return;                             /* (their rows are not notes) */
    const Note *host = session_note(a);
    if (a->sessview || host)
        a->menu[n++] = (MenuItem){ "Connect", 'C' };
    const Property *pp = host ? props_get(&host->props, "protocol") : NULL;
    int files = 0;
    if ((a->sessview && !host) || (host && (!pp || !pp->values.len ||
                                            hosts_proto_parse(pp->values.items[0]) == PROTO_SSH)))
        files = 1;
    if (note && !a->sessview)
        a->menu[n++] = (MenuItem){ "Read", 'l' };
    if (files)
        a->menu[n++] = (MenuItem){ "Files (sftp)", 'F' };
    if (note) {
        a->menu[n++] = (MenuItem){ "Edit", 'e' };
        a->menu[n++] = (MenuItem){ "Rename", 'R' };
        a->menu[n++] = (MenuItem){ "Delete", 'D' };
    }
    if (!n)
        return;
    a->nmenu = n;
    a->menusel = 0;
    a->menuy = y;
    a->menux = x;
    a->mode = MODE_MENU;
}

/* Where the menu is drawn: its box's top row and left column. */
static void menu_box(const App *a, int rows, int cols, int *top, int *left, int *w)
{
    *w = 18;
    int h = a->nmenu + 2;
    *top = a->menuy + h <= rows - 1 ? a->menuy : rows - 1 - h;
    *left = a->menux + *w <= cols ? a->menux : cols - *w;
    if (*top < 0)
        *top = 0;
    if (*left < 0)
        *left = 0;
}

void draw_menu(const App *a, int rows, int cols)
{
    int top, left, w;
    menu_box(a, rows, cols, &top, &left, &w);
    draw_box(top, left, a->nmenu + 2, w, "");
    for (int i = 0; i < a->nmenu; i++) {
        const char *k = keyname(a->menu[i].key);
        char line[40];
        snprintf(line, sizeof line, " %-10s %s", a->menu[i].label, k ? k : "");
        int at = i == a->menusel ? A_REVERSE : A_NORMAL;
        attron(at);
        mvprintw(top + 1 + i, left + 1, "%-*s", w - 2, line);
        attroff(at);
    }
}

/* Does the menu's choice `i`: closes it, then presses its key. */
static void menu_choose(App *a, int i)
{
    a->mode = MODE_NORMAL;
    if (i >= 0 && i < a->nmenu)
        key_normal(a, a->menu[i].key);
}

void key_menu(App *a, int ch)
{
    if (ch == KEY_MOUSE) {
        MEVENT ev;
        if (mouse_take(&ev) != OK)
            return;
        int rows, cols, top, left, w;
        screen_size(&rows, &cols);
        menu_box(a, rows, cols, &top, &left, &w);
        int i = ev.y - top - 1;
        int inside = ev.x > left && ev.x < left + w - 1 && i >= 0 && i < a->nmenu;
        if (ev.bstate & (BUTTON4_PRESSED | BUTTON5_PRESSED)) {
            ch = ev.bstate & BUTTON4_PRESSED ? KEY_UP : KEY_DOWN;
        } else if (ev.bstate & (BUTTON1_RELEASED | BUTTON1_CLICKED)) {
            if (inside)                     /* (on release, so the click is not */
                menu_choose(a, i);          /*  seen again by the list below) */
            else
                a->mode = MODE_NORMAL;
            return;
        } else if (ev.bstate & BUTTON1_PRESSED) {
            if (inside)
                a->menusel = i;
            return;
        } else if (ev.bstate & BUTTON3_PRESSED && !inside) {
            a->mode = MODE_NORMAL;          /* right-click elsewhere: away */
            return;
        } else {
            return;
        }
    }
    switch (ch) {
    case KEY_UP: case 'k':
        a->menusel = (a->menusel + a->nmenu - 1) % a->nmenu;
        break;
    case KEY_DOWN: case 'j':
        a->menusel = (a->menusel + 1) % a->nmenu;
        break;
    case '\n': case KEY_ENTER:
        menu_choose(a, a->menusel);
        break;
    case 27: case 'q':
        a->mode = MODE_NORMAL;
        break;
    default:
        for (int i = 0; i < a->nmenu; i++)  /* an item's own key does it */
            if (a->menu[i].key == ch) {
                menu_choose(a, i);
                return;
            }
        a->mode = MODE_NORMAL;
    }
}

/*
 * Keys: the prompts (search, new note, rename, :lines) with Tab completion,
 * the quick switcher, the template picker, the task list, and normal mode.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"

#include <stdlib.h>
#include <string.h>

#include "search.h"

void key_agenda(App *a, int ch)
{
    switch (ch) {
    case 'j': case KEY_DOWN:
        if (a->agsel + 1 < a->agenda.len)
            a->agsel++;
        break;
    case 'k': case KEY_UP:
        if (a->agsel > 0)
            a->agsel--;
        break;
    case 'x':
        tick_task(a);
        break;
    case 'n':
        task_prompt(a, TQ_NEW, TF_WORDS);
        break;
    case 'e':
        task_prompt(a, TQ_EDIT, TF_WORDS);
        break;
    case 'd':
        task_prompt(a, TQ_EDIT, TF_DUE);
        break;
    case KEY_MOUSE:
        agenda_mouse(a);
        break;
    case KEY_DC: case 'X':
        if (a->agsel < a->agenda.len)
            a->mode = MODE_TASKDEL;
        break;
    case '?':                               /* Help; closing it comes back here */
        help_open(a, NULL);
        a->hw_from = MODE_AGENDA;
        break;
    case '\n': case KEY_ENTER:
        if (a->agsel < a->agenda.len) {
            size_t note = a->agenda.items[a->agsel].note;
            nav_mark(a);
            a->tagview = a->sessview = 0;
            a->query[0] = '\0';
            refilter(a);
            select_note(a, note);
        }
        /* fall through */
    case 27: case 'q': case 'a':
        a->mode = MODE_NORMAL;
        tasks_free(&a->agenda);
        break;
    }
}

/* the start of the character before byte p, and of the one after it (UTF-8) */
static size_t char_before(const char *b, size_t p)
{
    if (p == 0)
        return 0;
    p--;
    while (p > 0 && ((unsigned char)b[p] & 0xC0) == 0x80)
        p--;
    return p;
}

static size_t char_after(const char *b, size_t p)
{
    size_t n = strlen(b);
    if (p >= n)
        return n;
    p++;
    while (p < n && ((unsigned char)b[p] & 0xC0) == 0x80)
        p++;
    return p;
}

/* bytes from..to of buf go */
static void cut(char *buf, size_t from, size_t to)
{
    memmove(buf + from, buf + to, strlen(buf + to) + 1);
}

/*
 * Edits `buf` with one key, at the cursor (*back: the bytes after it).
 * Left/Right (Ctrl-B/F), Home/End (Ctrl-A/E), Backspace, Delete (Ctrl-D),
 * Ctrl-W a word back, Ctrl-U to the start, Ctrl-K to the end; letters go
 * in at the cursor. Returns 1 on Enter, -1 on Esc, 0 otherwise.
 */
static int prompt_key(char *buf, size_t cap, int ch, size_t *back)
{
    size_t len = strlen(buf);
    size_t pos = *back > len ? 0 : len - *back;
    if (ch == '\n' || ch == KEY_ENTER)
        return 1;
    if (ch == 27)
        return -1;
    switch (ch) {
    case KEY_LEFT: case CTRL('b'):
        pos = char_before(buf, pos);
        break;
    case KEY_RIGHT: case CTRL('f'):
        pos = char_after(buf, pos);
        break;
    case KEY_HOME: case CTRL('a'):
        pos = 0;
        break;
    case KEY_END: case CTRL('e'):
        pos = len;
        break;
    case KEY_BACKSPACE: case 127: case '\b': {
        size_t p = char_before(buf, pos);
        cut(buf, p, pos);
        pos = p;
        break;
    }
    case KEY_DC: case CTRL('d'):
        cut(buf, pos, char_after(buf, pos));
        break;
    case CTRL('u'):
        cut(buf, 0, pos);
        pos = 0;
        break;
    case CTRL('k'):
        buf[pos] = '\0';
        break;
    case CTRL('w'): {
        size_t p = pos;
        while (p > 0 && buf[p - 1] == ' ')
            p--;
        while (p > 0 && buf[p - 1] != ' ' && buf[p - 1] != '/')
            p--;
        if (p == pos && p > 0)
            p--;                            /* (just a slash: it goes) */
        cut(buf, p, pos);
        pos = p;
        break;
    }
    default:
        if (ch >= 32 && ch <= 255 && len + 1 < cap) {
            memmove(buf + pos + 1, buf + pos, len - pos + 1);
            buf[pos++] = (char)ch;
        }
        break;
    }
    *back = strlen(buf) - pos;
    return 0;
}

/* A click on the prompt's text: the cursor goes there. */
static void prompt_click(App *a)
{
    MEVENT ev;
    if (mouse_take(&ev) != OK)
        return;
    if (!(ev.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED | BUTTON1_RELEASED)))
        return;
    if (ev.y != a->fld_y || ev.x < a->fld_x)
        return;
    size_t len = strlen(a->input), p = a->fld_from > len ? len : a->fld_from;
    int col = a->fld_x;
    while (p < len) {
        int c;
        size_t n = char_cells(a->input + p, &c);
        if (n == 0 || col + c > ev.x)
            break;
        col += c;
        p += n;
    }
    a->iback = len - p;
}

/* In S, the preview shows the host note under the bar, if it has one. */
void show_session(App *a)
{
    const Session *s = session_cur(a);
    if (s && s->note >= 0)
        select_note(a, (size_t)s->note);
}

static void move_selection(App *a, int delta)
{
    size_t *sel, count;
    switch (a->focus) {
    case FOCUS_PREVIEW: return;
    case FOCUS_BACK:  sel = &a->bsel; count = a->back.len + a->ment.len; break;
    case FOCUS_LINKS: sel = &a->lsel; count = links_count(a); break;
    default:
        if (a->trashview) {
            sel = &a->trsel;
            count = a->trash.len;
        } else if (a->sessview) {
            sel = &a->sesssel;
            count = a->nsess;
        } else if (a->propview) {
            sel = &a->prsel;
            count = a->propnames.len;
        } else if (a->tagview) {
            sel = &a->tsel;
            count = a->tagnames.len;
        } else {
            sel = &a->sel;
            count = a->view.len;
        }
        break;
    }
    if (count == 0)
        return;
    if (delta < 0)
        *sel = *sel >= (size_t)-delta ? *sel - (size_t)-delta : 0;
    else
        *sel = *sel + (size_t)delta < count ? *sel + (size_t)delta : count - 1;
    if (a->focus == FOCUS_LIST && a->trashview)
        trash_load(a);
    else if (a->focus == FOCUS_LIST && a->sessview)
        show_session(a);
    else if (a->focus == FOCUS_LIST && !a->tagview && !a->propview)
        recompute(a);
}

void key_switch(App *a, int ch)
{
    if (ch == KEY_MOUSE) {
        prompt_click(a);
        return;
    }
    if (ch == KEY_DOWN || ch == CTRL('n')) {
        if (a->swsel + 1 < a->sw.len)
            a->swsel++;
        return;
    }
    if (ch == KEY_UP || ch == CTRL('p')) {
        if (a->swsel > 0)
            a->swsel--;
        return;
    }
    char before[sizeof a->input];
    memcpy(before, a->input, sizeof before);
    int r = prompt_key(a->input, sizeof a->input, ch, &a->iback);
    if (r == -1) {
        a->mode = MODE_NORMAL;
    } else if (r == 1) {
        a->mode = MODE_NORMAL;
        if (a->swsel < a->sw.len) {
            size_t idx = a->sw.items[a->swsel];
            nav_mark(a);
            a->tagview = a->sessview = 0;
            a->query[0] = '\0';
            refilter(a);
            select_note(a, idx);
        } else if (a->input[0]) {
            a->tpl[0] = '\0';
            if (open_or_create(a, a->input) && current(a))
                edit_made(a);
        }
    } else if (strcmp(before, a->input) != 0) {
        a->swsel = 0;
        switch_refresh(a);
    }
}

void key_pick(App *a, int ch)
{
    if ((ch == 'j' || ch == KEY_DOWN) && a->psel + 1 < a->picks.len) {
        a->psel++;
    } else if ((ch == 'k' || ch == KEY_UP) && a->psel > 0) {
        a->psel--;
    } else if (ch == '\n' || ch == KEY_ENTER) {
        snprintf(a->tpl, sizeof a->tpl, "%s", a->picks.items[a->psel]);
        a->mode = MODE_NEW;
        a->tabbing = 0;
        a->tabhint[0] = '\0';
        a->input[0] = '\0';
    } else if (ch == 27) {
        a->mode = MODE_NORMAL;
    }
}

static void tab_put(App *a, size_t pos, const char *s)
{
    snprintf(a->input + pos, sizeof a->input - pos, "%s", s);
    a->iback = 0;
}

/* Tab in the search, new note and rename boxes: completes the last word;
 * with several choices, the part they share, then each in turn. */
static void tab_complete(App *a)
{
    if (a->tabbing && a->tabc.len > 1) {
        a->tabi = (a->tabi + 1) % a->tabc.len;
        tab_put(a, a->tabpos, a->tabc.items[a->tabi]);
        return;
    }
    sv_free(&a->tabc);
    a->tabbing = 0;
    a->tabhint[0] = '\0';
    size_t start;
    search_complete(&a->vault, a->input,
                    a->mode == MODE_SEARCH ? SEARCH_COMPLETE_QUERY
                    : a->mode == MODE_NEW && !a->newsess ? SEARCH_COMPLETE_NOTE
                    : SEARCH_COMPLETE_FOLDER,
                    &a->tabc, &start);
    if (a->tabc.len == 0) {
        snprintf(a->tabhint, sizeof a->tabhint, "(nothing to complete)");
        return;
    }
    if (a->tabc.len == 1) {
        tab_put(a, start, a->tabc.items[0]);
        return;
    }
    for (size_t k = 0; k < a->tabc.len; k++) {
        size_t n = strlen(a->tabhint);
        const char *it = a->tabc.items[k];
        int il = (int)strlen(it);
        if (il > 0 && it[il - 1] == ' ')
            il--;                           /* the space that follows a value */
        snprintf(a->tabhint + n, sizeof a->tabhint - n, "%s%.*s", k ? "  " : "", il, it);
    }
    size_t common = search_common_prefix(&a->tabc), typed = strlen(a->input + start);
    if (common > typed) {                   /* fill in what they all share */
        char *shared = xstrndup(a->tabc.items[0], common);
        tab_put(a, start, shared);
        free(shared);
        a->tabbing = 1;
        a->tabi = a->tabc.len - 1;          /* the next Tab shows the first */
    } else {
        a->tabbing = 1;
        a->tabi = 0;
        tab_put(a, start, a->tabc.items[0]);
    }
    a->tabpos = start;
}

void key_prompt(App *a, int ch)
{
    if (ch == KEY_MOUSE && a->mode == MODE_TASKIN) {
        task_click(a);                      /* (two fields: either) */
        return;
    }
    if (ch == KEY_MOUSE) {
        prompt_click(a);
        return;
    }
    if (a->mode == MODE_TASKIN) {
        a->msg[0] = '\0';                  /* (a refusal: said until the next key) */
        if (a->taskrepl && ch >= 32 && ch < 256 && ch != 127) {
            a->input[0] = '\0';            /* a date: what is typed replaces it */
            a->iback = 0;
        }
        a->taskrepl = 0;
    }
    if (a->mode == MODE_TASKIN && (ch == '\t' || ch == KEY_BTAB)) {
        task_field(a, a->taskfld == TF_DUE ? TF_WORDS : TF_DUE);
        return;
    }
    if (a->mode == MODE_SEARCH && a->sessview) {   /* / in Sessions: hosts that match */
        if (ch == '\t')
            return;
        int r = prompt_key(a->input, sizeof a->input, ch, &a->iback);
        if (r == -1)
            a->input[0] = '\0';
        snprintf(a->sessq, sizeof a->sessq, "%.127s", a->input);
        a->sesssel = 0;
        sessions_load(a);
        show_session(a);
        if (r != 0)
            a->mode = MODE_NORMAL;
        return;
    }
    if (ch == '\t' && a->mode == MODE_GOTO) {
        colon_complete(a);                  /* : then Tab: the commands */
        return;
    }
    if (ch == '\t' && (a->mode == MODE_SEARCH || a->mode == MODE_NEW ||
                        (a->mode == MODE_RENAME && a->restoring))) {
        tab_complete(a);
        if (a->mode == MODE_SEARCH) {
            memcpy(a->query, a->input, sizeof a->query);
            a->sel = 0;
            refilter(a);
            recompute(a);
        }
        return;
    }
    a->tabbing = 0;
    a->tabhint[0] = '\0';
    int r = prompt_key(a->input, sizeof a->input, ch, &a->iback);
    if (a->mode == MODE_SEARCH) {
        if (r == -1)
            a->input[0] = '\0';
        memcpy(a->query, a->input, sizeof a->query);
        a->sel = 0;
        refilter(a);
        recompute(a);
    }
    if (r == 0)
        return;
    int m = a->mode;
    a->mode = MODE_NORMAL;
    if (m == MODE_TASKIN) {
        task_prompt_done(a, r);
        return;
    }
    if (m == MODE_GOTO) {
        const char *in = a->input + strspn(a->input, " :");
        if (r != 1 || !*in)
            return;
        if (*in >= '0' && *in <= '9') {     /* :20, :5-15: lines */
            if (current(a) || a->trashview)
                goto_lines(a, in);
            else
                snprintf(a->msg, sizeof a->msg, "no note open to go to a line in");
        } else {
            char line[sizeof a->input];
            snprintf(line, sizeof line, "%s", in);
            if (!run_colon(a, line))
                a->quit_now = 1;
        }
        return;
    }
    if (m == MODE_NEW && a->hw_put) {
        help_put_named(a, r);
    } else if (m == MODE_NEW && a->newsess) {
        a->newsess = 0;
        if (r == 1 && a->input[0])
            session_create(a, a->input);
    } else if (m == MODE_NEW) {
        if (r == 1 && open_or_create(a, a->input) && current(a))
            edit_made(a);
        a->tpl[0] = '\0';
    } else if (m == MODE_RENAME && r == 1 && a->restoring) {
        char rel[608];
        snprintf(rel, sizeof rel, "%s", a->delname);
        restore_note(a, rel, a->input);
    } else if (m == MODE_RENAME && r == 1 && a->renaming_prop) {
        rename_property(a, a->delname, a->input);
    } else if (m == MODE_RENAME && r == 1) {
        do_rename(a, a->input);
    }
    if (m == MODE_RENAME && r != 0)
        a->renaming_prop = a->restoring = 0;
}

/* Tab and Shift-Tab: the next or previous pane. */
static void cycle_focus(App *a, int step)
{
    a->focus = (a->focus + FOCUS_COUNT + step) % FOCUS_COUNT;
    a->selecting = 0;
    a->kept.len = 0;
    if (a->focus == FOCUS_PREVIEW)
        cursor_to_top(a);
}

/* Into the preview (l), or zoomed to the whole screen (z). */
static void enter_preview(App *a, int zoom)
{
    if (!current(a) && !a->trashview)
        return;
    if (zoom)
        a->zoom = 1;
    else if (a->focus != FOCUS_LIST)
        return;                             /* l only moves in from the list */
    a->focus = FOCUS_PREVIEW;
    cursor_to_top(a);
}

/* Opens a text prompt: search, new note (in S: a new session), :lines. */
static void start_prompt(App *a, int mode)
{
    a->mode = mode;
    free(a->hw_put);                        /* (not Help's question any more) */
    a->hw_put = NULL;
    a->newsess = mode == MODE_NEW && a->sessview && a->focus == FOCUS_LIST;
    a->tabbing = 0;
    a->tabhint[0] = '\0';
    if (mode == MODE_SEARCH && a->sessview)
        snprintf(a->input, sizeof a->input, "%s", a->sessq);
    else if (mode == MODE_SEARCH)
        memcpy(a->input, a->query, sizeof a->input);
    else
        a->input[0] = '\0';
    if (mode == MODE_NEW)
        a->tpl[0] = '\0';
}

/* N: pick a template for a new note. */
static void ask_template(App *a)
{
    sv_free(&a->picks);
    ops_template_names(&a->vault, a->set, &a->picks);
    if (a->picks.len == 0) {
        snprintf(a->msg, sizeof a->msg, "no templates in '%s/'",
                 a->set->template_folder[0] ? a->set->template_folder : "(unset)");
    } else {
        a->psel = 0;
        a->mode = MODE_PICK;
    }
}

/* D: delete the note, or in the trash, delete it for good. */
static void key_delete(App *a)
{
    if (a->trashview && a->focus == FOCUS_LIST) {
        const TrashItem *t = trash_cur(a);
        if (t) {
            snprintf(a->delname, sizeof a->delname, "%s", t->restore_as);
            a->delback = 0;
            a->purging = 1;
            a->mode = MODE_DELETE;
        }
    } else {
        a->purging = 0;
        ask_delete(a);
    }
}

/* R: rename the property under the bar, or the note. */
static void ask_rename(App *a)
{
    if (a->propview && a->focus == FOCUS_LIST) {
        if (a->prsel < a->propnames.len) {
            snprintf(a->delname, sizeof a->delname, "%s", a->propnames.items[a->prsel]);
            a->delback = a->propcounts.items[a->prsel];
            a->renaming_prop = 1;
            a->mode = MODE_RENAME;
            snprintf(a->input, sizeof a->input, "%s", a->propnames.items[a->prsel]);
        }
    } else if (current(a)) {
        const Note *n = current(a);
        a->renaming_prop = 0;
        IdxVec back = {0};
        links_backlinks(&a->vault, a->view.items[a->sel], &back);
        a->delback = back.len;
        iv_free(&back);
        snprintf(a->delname, sizeof a->delname, "%s", n->dup_title ? n->rel : n->title);
        a->mode = MODE_RENAME;
        snprintf(a->input, sizeof a->input, "%s", n->title);
    }
}

/* t, p, T: the tag, property and trash lists, each on and off. */
static void toggle_view(App *a, int ch)
{
    int *v = ch == 't' ? &a->tagview : ch == 'p' ? &a->propview
           : ch == 'S' ? &a->sessview : &a->trashview;
    int on = !*v, was_trash = a->trashview;
    a->tagview = a->propview = a->trashview = a->sessview = 0;
    *v = on;
    a->focus = FOCUS_LIST;
    if (ch == 'T' && on)
        trash_refresh(a);
    else if (was_trash)
        recompute(a);
    if (ch == 'S' && on) {
        sessions_load(a);
        show_session(a);
        if (!a->nsess)
            snprintf(a->msg, sizeof a->msg, "no sessions yet: n adds one (or cnotes ssh HOST)");
    }
}

/* Esc: leave the trash, property or tag list, else clear the filter. */
static void key_escape(App *a)
{
    if (a->trashview) {
        a->trashview = 0;
        recompute(a);
    } else if (a->sessview && a->sessq[0]) {
        a->sessq[0] = '\0';                /* (the filter first, then Sessions) */
        sessions_load(a);
        show_session(a);
    } else if (a->sessview) {
        a->sessview = 0;
    } else if (a->propview) {
        a->propview = 0;
    } else if (a->tagview) {
        a->tagview = 0;
    } else if (a->query[0]) {
        const Note *n = current(a);
        size_t keep = n ? a->view.items[a->sel] : 0;
        a->query[0] = '\0';
        refilter(a);
        if (n)
            select_note(a, keep);
        else
            recompute(a);
    }
}

/* Ctrl-C: copy what is selected. Returns 0 if nothing is (it quits). */
static int key_copy(App *a)
{
    if (a->msel)
        mouse_copy(a);                      /* (the mouse selection stays) */
    else if (a->selecting || a->kept.len)
        copy_preview(a);
    else
        return 0;                           /* nothing selected: quit, as before */
    return 1;
}

/* Handles a key in normal mode. Returns 0 to quit. */
int key_normal(App *a, int ch)
{
    if (a->focus == FOCUS_BACK || ch == 'L')
        ensure_mentions(a);                 /* the pane's keys work on them */
    if (ch == KEY_MOUSE) {
        mouse_event(a);
        return 1;
    }
    a->msg[0] = '\0';
    int armed = a->quit_armed;
    a->quit_armed = 0;                      /* (any other key: not quitting) */
    if (ch != 'Y')
        a->ylinked = 0;                     /* (Y again: only right after Y) */
    if (ch == 3)
        return key_copy(a) || !home_quit(a, armed);
    a->msel = 0;
    if ((a->focus == FOCUS_PREVIEW || a->zoom) && key_preview(a, ch))
        return 1;
    if (a->selecting && ch != '\n' && ch != KEY_ENTER)
        a->selecting = 0;                   /* any other key ends a selection */
    switch (ch) {
    case 'q':                  return !home_quit(a, armed);
    case KEY_RIGHT: case 'l':  enter_preview(a, 0); break;     /* into the text */
    case 'z':                  enter_preview(a, 1); break;
    case '\t':                 cycle_focus(a, 1); break;
    case KEY_BTAB:             cycle_focus(a, -1); break;
    case 'j': case KEY_DOWN:   move_selection(a, 1); break;
    case 'k': case KEY_UP:     move_selection(a, -1); break;
    case KEY_NPAGE:            scroll_preview(a, 1); break;
    case KEY_PPAGE:            scroll_preview(a, -1); break;
    case '\n': case KEY_ENTER: activate(a); break;
    case '/':                  start_prompt(a, MODE_SEARCH); break;
    case 'n':                  start_prompt(a, MODE_NEW); break;
    case 'N':                  ask_template(a); break;
    case 'D':                  key_delete(a); break;
    case 'R':                  ask_rename(a); break;
    case 'L':                  link_mention(a); break;
    case 't': case 'p': case 'T': case 'S':
        a->sessq[0] = '\0';                /* (a filter is for one visit) */
        toggle_view(a, ch);
        break;
    case KEY_BACKSPACE: case 127: case '\b': case '[':
                               nav_step(a, 1); break;
    case ']':                  nav_step(a, 0); break;
    case 'Y':                  copy_link(a); break;
    case 'g': case KEY_HOME:   move_selection(a, -1000000000); break;
    case 'G': case KEY_END:    move_selection(a, 1000000000); break;
    case 'C':                  connect_session(a); break;
    case 'F':                  sftp_session(a); break;
    case '$':                  open_shell(a); break;
    case 'u':                  undo_delete(a); break;
    case 'd':                  open_daily(a); break;
    case 'c':                  capture_screen(a); break;
    case 27:                   key_escape(a); break;
    case 'e':
        if (a->sessview && a->focus == FOCUS_LIST && !session_note(a))
            snprintf(a->msg, sizeof a->msg, "no note for this host yet: C connects and makes one");
        else if (a->sessview && a->focus == FOCUS_LIST)
            edit_note(a, session_note(a));
        else if (current(a))
            edit_note(a, current(a));
        break;
    case '!':
        if (!a->set->ssh_runbooks)
            ask_run(a);                     /* says it is turned off */
        else
            snprintf(a->msg, sizeof a->msg, "\xE2\x86\x92 into the note, put the bar on a "
                     "command block, then !");
        break;
    case '#':                               /* line numbers on and off */
        a->numbers = !a->numbers;
        a->numbers_chosen = 1;
        snprintf(a->msg, sizeof a->msg, "line numbers %s (here and in Vim)",
                 a->numbers ? "on" : "off");
        break;
    case ':':                               /* :20 or :5-15, or a command */
        if ((current(a) || a->trashview) && a->focus != FOCUS_PREVIEW)
            cursor_to_top(a);
        a->mode = MODE_GOTO;
        a->input[0] = '\0';
        a->tabhint[0] = '\0';
        break;
    case 'o': case CTRL('p'):
        a->mode = MODE_SWITCH;
        a->input[0] = '\0';
        a->swsel = 0;
        switch_refresh(a);
        break;
    case '?':
        help_open(a, NULL);
        break;
    case CTRL('v'): case 'P':               /* the clipboard's picture, into the note */
        paste_picture(a);
        break;
    case 'V':                               /* a picture, full screen */
        view_picture(a);
        break;
    case 'a':
        a->agsel = 0;
        agenda_load(a);
        a->mode = MODE_AGENDA;
        break;
    case 'r':
        reload(a, current(a) ? current(a)->rel : NULL);     /* (and S's list) */
        snprintf(a->msg, sizeof a->msg, "reloaded %zu notes", a->vault.count);
        break;
    }
    return 1;
}

/* A : command's output, in a box. Arrows, j/k, PgUp/PgDn, Space, g/G and
 * the wheel scroll it; q, Esc, ?, Enter, or any other key, close it. */
void key_help(App *a, int ch)
{
    int page = a->help_page > 0 ? a->help_page : 1;
    if (ch == KEY_MOUSE) {
        MEVENT ev;
        if (mouse_take(&ev) != OK)
            return;
        if (ev.bstate & BUTTON4_PRESSED)
            a->help_top -= 3;
        else if (ev.bstate & BUTTON5_PRESSED)
            a->help_top += 3;
        return;                             /* (clicks: nothing; q closes) */
    }
    switch (ch) {
    case KEY_DOWN: case 'j': case 14:       /* Ctrl-N */
        a->help_top++;
        break;
    case KEY_UP: case 'k': case 16:         /* Ctrl-P */
        a->help_top--;
        break;
    case ' ': case KEY_NPAGE: case 'f': case 6: case 4:   /* Ctrl-F, Ctrl-D */
        a->help_top += page;
        break;
    case KEY_PPAGE: case 'b': case 2: case 21:            /* Ctrl-B, Ctrl-U */
        a->help_top -= page;
        break;
    case 'g': case KEY_HOME:
        a->help_top = 0;
        break;
    case 'G': case KEY_END:
        a->help_top = a->help_rows;         /* (drawing keeps it in range) */
        break;
    case KEY_RESIZE:
        break;
    default:                                /* q, Esc, ?, Enter, anything else */
        a->mode = MODE_NORMAL;
        sv_free(&a->out);                   /* (a command's output: gone) */
    }
    if (a->help_top < 0)
        a->help_top = 0;
}

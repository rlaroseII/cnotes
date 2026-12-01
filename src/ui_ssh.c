/*
 * Beside a cnotes ssh session: c captures its screen into the host's note,
 * and ! runs a code block in it after showing every command in a box.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"

#include <stdlib.h>
#include <string.h>

#include "hosts.h"

/* The run box's width and the number of rows its commands take, wrapped
 * so every character of every command shows. */
static int run_box_w(const App *a, int cols)
{
    const char *keys = "y  run them        any other key  cancel";
    int w = ulen(keys) + 6, t = ulen(a->ssh_host) + 13;
    if (t > w)
        w = t;
    for (size_t i = 0; i < a->run.len; i++)
        if (ulen(a->run.items[i]) + 8 > w)
            w = ulen(a->run.items[i]) + 8;
    return w > cols - 2 ? cols - 2 : w;
}

/* The next piece of `s` that fits in `width` cells: its length in bytes. */
static size_t fit_piece(const char *s, int width)
{
    int used = 0;
    size_t n = 0;
    while (s[n]) {
        int c;
        size_t k = char_cells(s + n, &c);
        if (c < 0)
            c = 1;
        if (used + c > width && n)
            break;
        used += c;
        n += k;
    }
    return n;
}

static int run_rows(const App *a, int width)
{
    int rows = 0;
    for (size_t i = 0; i < a->run.len; i++)
        for (const char *p = a->run.items[i]; ; ) {
            size_t n = fit_piece(p, width);
            rows++;
            p += n;
            if (!*p || !n)
                break;
        }
    return rows;
}

/* The commands ! is about to send, in the middle of the screen, each in
 * full: long ones wrap, so nothing that will run is out of sight. */
void draw_run(const App *a, int rows, int cols)
{
    const char *keys = "y  run them        any other key  cancel";
    char title[300];
    snprintf(title, sizeof title, " Run on %s? ", a->ssh_host);
    int w = run_box_w(a, cols), tw = w - 8 > 1 ? w - 8 : 1;
    int lines = run_rows(a, tw);
    int h = lines + 5 < rows ? lines + 5 : rows;
    int y = (rows - h) / 2, x = (cols - w) / 2;
    if (y < 0)
        y = 0;
    attron(COLOR_PAIR(CP_HEAD));
    draw_box(y, x, h, w, title);
    attroff(COLOR_PAIR(CP_HEAD));
    int r = y + 2;
    attron(A_BOLD);
    for (size_t i = 0; i < a->run.len && r < y + h - 3; i++) {
        int first = 1;
        for (const char *p = a->run.items[i]; r < y + h - 3; first = 0) {
            size_t n = fit_piece(p, tw);
            char *piece = xstrndup(p, n);
            put(r, x + 3, 2, first ? "$ " : "  ");
            put(r++, x + 5, tw, piece);
            free(piece);
            p += n;
            if (!*p || !n)
                break;
        }
    }
    attroff(A_BOLD);
    attron(A_DIM);
    put(y + h - 2, x + 3, w - 6, keys);
    attroff(A_DIM);
}

int no_session(App *a, const char *what)
{
    if (a->ssh_pane[0])
        return 0;
    snprintf(a->msg, sizeof a->msg, "%s works beside an SSH session: start one with "
             "cnotes ssh HOST", what);
    return 1;
}

/* A feature turned off by a setting: says so (and whose setting) and
 * returns 1. */
static int turned_off(App *a, int on, const char *key, const char *what)
{
    if (on)
        return 0;
    snprintf(a->msg, sizeof a->msg, "%s is turned off (%s = off%s)", what, key,
             settings_locked(a->set, key) ? ", this system's policy" : "");
    return 1;
}

/* c: the session's screen, added to the host's note as a code block. */
void capture_screen(App *a)
{
    if (turned_off(a, a->set->ssh_capture, "ssh_capture", "c (capturing the screen)") ||
        no_session(a, "c"))
        return;
    Redactor rd;                            /* secrets never reach the note */
    char rerr[400];
    if (redactor_init(&rd, a->set->ssh_redact_builtin, a->set->ssh_redact, rerr,
                      sizeof rerr) != 0) {
        snprintf(a->msg, sizeof a->msg, "not captured: %s", rerr);
        return;
    }
    char *argv[] = { "tmux", "capture-pane", "-p", "-J", "-t", a->ssh_pane, NULL };
    Buf out = {0};
    if (hosts_run(argv, &out) != 0) {
        buf_free(&out);
        redactor_free(&rd);
        snprintf(a->msg, sizeof a->msg, "the SSH session to %s has ended", a->ssh_host);
        return;
    }
    Buf clean = {0};                        /* without trailing spaces or blank lines */
    size_t lines = 0;
    for (const char *p = out.s; *p; ) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        while (n && (p[n - 1] == ' ' || p[n - 1] == '\r'))
            n--;
        if (p == out.s && hosts_is_connecting(p, n))
            n = 0;                          /* cnotes's line, not the host's */
        if (n || clean.len) {
            buf_add(&clean, p, n);
            buf_adds(&clean, "\n");
        }
        p = e ? e + 1 : p + strlen(p);
    }
    while (clean.len && clean.s[clean.len - 1] == '\n' &&
           (clean.len == 1 || clean.s[clean.len - 2] == '\n'))
        clean.len--;
    if (clean.s)
        clean.s[clean.len] = '\0';
    for (size_t i = 0; i < clean.len; i++)
        lines += clean.s[i] == '\n';
    buf_free(&out);
    if (clean.len) {
        size_t n;
        char *safe = redact(&rd, clean.s, clean.len, &n);
        buf_free(&clean);
        buf_add(&clean, safe, n);
        free(safe);
    }
    redactor_free(&rd);
    if (!clean.len) {
        buf_free(&clean);
        snprintf(a->msg, sizeof a->msg, "nothing on the SSH screen yet");
        return;
    }
    char *path = ops_note_path(a->root, a->ssh_note);
    char *text = read_file(path);
    char *with = hosts_add_block(text ? text : "", clean.s);
    int rc = write_file_atomic(path, with, strlen(with));
    free(with);
    free(text);
    free(path);
    buf_free(&clean);
    if (rc != 0) {
        snprintf(a->msg, sizeof a->msg, "cannot write %s", a->ssh_note);
        return;
    }
    const Note *n = current(a);
    char *keep = n ? xstrdup(n->rel) : xstrdup(a->ssh_note);
    int here = n && !strcmp(n->rel, a->ssh_note);
    reload(a, keep);
    free(keep);
    if (here) {                             /* show what came in */
        a->cur = line_count(preview_text(a)) - 1;
        scroll_rows(a, 1L << 30);
    }
    snprintf(a->msg, sizeof a->msg, "captured %zu line%s from %s into %s", lines,
             lines == 1 ? "" : "s", a->ssh_host, a->ssh_note);
}

/* !: the command block under the bar (or the selected lines), shown in a
 * box; y sends them to the session. */
void ask_run(App *a)
{
    if (turned_off(a, a->set->ssh_runbooks, "ssh_runbooks", "! (running a note's commands)") ||
        no_session(a, "!"))
        return;
    const Note *n = current(a);
    if (!n || a->trashview)
        return;
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    size_t fl = 0, fh = 0, first, last;
    for (size_t k = lo; k <= hi; k++) {
        size_t l = file_line(a, k);
        if (l && (!fl || l < fl))
            fl = l;
        if (l > fh)
            fh = l;
    }
    if (a->selecting && fl) {
        first = fl;
        last = fh;
    } else if (!fl || hosts_code_block(n->text, fl, &first, &last) != 0) {
        snprintf(a->msg, sizeof a->msg, "put the bar on a command block (a ``` code block), "
                 "or select lines with v");
        return;
    }
    sv_free(&a->run);
    hosts_commands(n->text, first, last, &a->run);
    a->selecting = 0;
    if (!a->run.len) {
        snprintf(a->msg, sizeof a->msg, "no commands there");
        return;
    }
    for (size_t i = 0; i < a->run.len; i++)  /* what the box shows is what runs */
        for (const char *p = a->run.items[i]; *p; p++)
            if (((unsigned char)*p < 0x20 && *p != '\t') || *p == 0x7f) {
                snprintf(a->msg, sizeof a->msg, "not sent: a command there has a control "
                         "character, which would act unseen in the session");
                sv_free(&a->run);
                return;
            }
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    int w = run_box_w(a, cols);
    if (run_rows(a, w - 8 > 1 ? w - 8 : 1) + 5 > rows) {
        snprintf(a->msg, sizeof a->msg, "too long to show in full here: select part of "
                 "it with v, or make the window taller");
        sv_free(&a->run);
        return;
    }
    a->mode = MODE_RUN;
}

void run_commands(App *a)
{
    size_t sent = 0;
    for (size_t i = 0; i < a->run.len; i++) {
        char *text[] = { "tmux", "send-keys", "-t", a->ssh_pane, "-l", a->run.items[i], NULL };
        char *enter[] = { "tmux", "send-keys", "-t", a->ssh_pane, "Enter", NULL };
        if (hosts_run(text, NULL) != 0 || hosts_run(enter, NULL) != 0)
            break;
        sent++;
    }
    if (sent < a->run.len) {
        snprintf(a->msg, sizeof a->msg, "the SSH session to %s has ended%s", a->ssh_host,
                 sent ? " part way" : "");
    } else {
        char *sel[] = { "tmux", "select-pane", "-t", a->ssh_pane, NULL };
        hosts_run(sel, NULL);               /* over to the session, to watch it */
        snprintf(a->msg, sizeof a->msg, "sent %zu command%s to %s", sent,
                 sent == 1 ? "" : "s", a->ssh_host);
    }
    sv_free(&a->run);
}

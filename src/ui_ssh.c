/*
 * Beside a cnotes ssh session: c captures its screen into the host's note,
 * and ! runs a code block in it after showing every command in a box.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>

#include "dbs.h"
#include "hosts.h"
#include "inventory.h"

/* The run box's width and the number of rows its commands take, wrapped
 * so every character of every command shows. */
static int run_box_w(const App *a, int cols)
{
    const char *keys = a->mode == MODE_RUNBOOK
                       ? "y  run this step    s  skip it    Esc  stop (the run is recorded)"
                       : a->run_local
                       ? "y  run them here (Ctrl-C stops)        any other key  cancel"
                       : "y  run them        any other key  cancel";
    int w = ulen(keys) + 6, t = ulen(a->ssh_host) + 13;
    if (a->mode == MODE_RUNBOOK && ulen(a->rb_where) + 30 > t)
        t = ulen(a->rb_where) + 30;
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
    char writes[120];
    snprintf(writes, sizeof writes, "Y  run them (%s changes data)    other keys  cancel",
             a->run_writes);
    const char *keys = a->mode == MODE_RUNBOOK ? (a->run_writes[0]
                       ? "Y  run this step (it changes data)    s  skip it    Esc  stop"
                       : "y  run this step    s  skip it    Esc  stop (the run is recorded)")
                     : a->run_writes[0] ? writes
                     : a->run_local ? "y  run them here (Ctrl-C stops)        any other key  cancel"
                     : "y  run them        any other key  cancel";
    char title[400];
    if (a->run_writes[0] && a->mode != MODE_RUNBOOK)
        snprintf(title, sizeof title, " Change data on %s? ", a->ssh_host);
    else if (a->mode == MODE_RUNBOOK)
        snprintf(title, sizeof title, " Runbook: step %zu of %zu, %s ", a->rb_at + 1, a->rb_n,
                 a->rb_where);
    else if (a->run_local)
        snprintf(title, sizeof title, " Run on this computer? ");
    else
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
        snprintf(a->msg, sizeof a->msg, "the session to %s has ended", a->ssh_host);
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

static int fence_kind(const char *text, size_t ln, int *tagged);
static int beside_db(const App *a);

/* Is file line `ln` under one of cnotes's own records: the nearest "## "
 * heading above it a visit or a run ("## 2026-12-03 14:02 ...", "## Run ")?
 * What is kept there is output, not commands. */
static int under_record(const char *text, size_t ln)
{
    const char *head = NULL, *p = text;
    for (size_t k = 1; k < ln && *p; k++) {
        if (!strncmp(p, "## ", 3))
            head = p + 3;
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    if (!head)
        return 0;
    if (!strncmp(head, "Run ", 4))
        return 1;
    static const char shape[] = "dddd-dd-dd dd:dd";
    for (size_t i = 0; shape[i]; i++)
        if (shape[i] == 'd' ? !isdigit((unsigned char)head[i]) : head[i] != shape[i])
            return 0;
    return 1;
}

/* !: the command block under the bar (or the selected lines), shown in a
 * box; y sends them to the session. */
void ask_run(App *a)
{
    if (turned_off(a, a->set->ssh_runbooks, "ssh_runbooks", "! (running a note's commands)"))
        return;
    a->run_local = !a->ssh_pane[0];         /* no session: here, on this computer */
    if (a->run_local && turned_off(a, a->set->local_run, "local_run",
                                   "! on this computer (with no session open)"))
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
    int tagged = 0, db = beside_db(a);
    if (!a->selecting && under_record(n->text, first)) {
        snprintf(a->msg, sizeof a->msg, "that is output cnotes kept, not commands to run "
                 "(select lines with v to run them anyway)");
        return;
    }
    int kind = !a->selecting && first > 1 ? fence_kind(n->text, first - 1, &tagged) : 0;
    if (tagged && kind == 2 && db != 2) {
        snprintf(a->msg, sizeof a->msg, "a ```sql block runs in a database's session (C on "
                 "its note), or as :sql HOST -- QUERY");
        return;
    }
    if (tagged && kind == 1 && db) {
        snprintf(a->msg, sizeof a->msg, "the session beside is a database's: a shell block "
                 "would go to it (select lines with v to send them anyway)");
        return;
    }
    if (tagged && kind == 0) {
        snprintf(a->msg, sizeof a->msg, "that block is not shell commands (```sh, ```bash, "
                 "...) or SQL; select lines with v to run them anyway");
        return;
    }
    sv_free(&a->run);
    hosts_commands(n->text, first, last, &a->run);
    a->selecting = 0;
    a->run_writes[0] = '\0';               /* SQL that changes data: Y, not y */
    if (db == 2) {
        Buf all = {0};
        buf_add(&all, "", 0);
        for (size_t i = 0; i < a->run.len; i++) {
            buf_adds(&all, a->run.items[i]);
            buf_adds(&all, "\n");
        }
        char verb[40];
        if (!db_sql_reads(all.s, verb, sizeof verb)) {
            for (char *v = verb; *v; v++)
                *v = (char)toupper((unsigned char)*v);
            snprintf(a->run_writes, sizeof a->run_writes, "%s", verb[0] ? verb : "WRITE");
        }
        buf_free(&all);
    }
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
    screen_size(&rows, &cols);
    int w = run_box_w(a, cols);
    if (run_rows(a, w - 8 > 1 ? w - 8 : 1) + 5 > rows) {
        snprintf(a->msg, sizeof a->msg, "too long to show in full here: select part of "
                 "it with v, or make the window taller");
        sv_free(&a->run);
        return;
    }
    a->mode = MODE_RUN;
}

/* What a command printed, as plain text for a note: escape sequences and
 * control characters out, a \r that rewrites its line (progress meters)
 * keeps only what was written last, a backspace takes back a character. */
static char *plain_text(const char *s, size_t n)
{
    Buf o = {0};
    buf_add(&o, "", 0);
    size_t line = 0;                        /* where the current line starts in o */
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0x1b) {                    /* ESC [ ... final, ESC ] ... BEL/ST, ESC x */
            if (i + 1 < n && s[i + 1] == '[') {
                i += 2;
                while (i < n && !((unsigned char)s[i] >= 0x40 && (unsigned char)s[i] <= 0x7e))
                    i++;
            } else if (i + 1 < n && s[i + 1] == ']') {
                i += 2;
                while (i < n && s[i] != '\a' && !(s[i] == 0x1b && i + 1 < n && s[i + 1] == '\\'))
                    i++;
                if (i < n && s[i] == 0x1b)
                    i++;
            } else {
                i++;
            }
            continue;
        }
        if (c == '\r') {
            if (i + 1 < n && s[i + 1] == '\n')
                continue;
            o.len = line;                   /* the line is written again */
            continue;
        }
        if (c == '\b') {
            if (o.len > line)
                o.len--;
            continue;
        }
        if (c == '\n') {
            buf_add(&o, "\n", 1);
            line = o.len;
            continue;
        }
        if ((c < 0x20 && c != '\t') || c == 0x7f)
            continue;
        buf_add(&o, s + i, 1);
    }
    o.s[o.len] = '\0';
    return buf_take(&o);
}

/* At most `keep` lines: the first and last halves, with how many were
 * left out between. Takes `s`. */
static char *ends_of(char *s, size_t keep)
{
    size_t lines = 0;
    for (const char *p = s; *p; p++)
        lines += *p == '\n';
    if (lines <= keep)
        return s;
    size_t head = keep / 2, tail = keep - head;
    const char *p = s;
    for (size_t k = 0; k < head; k++)
        p = strchr(p, '\n') + 1;
    const char *q = s + strlen(s);
    for (size_t k = 0; k <= tail && q > s; ) {
        q--;
        if (*q == '\n' && ++k > tail)
            break;
    }
    q++;
    Buf o = {0};
    buf_add(&o, s, (size_t)(p - s));
    char m[80];
    snprintf(m, sizeof m, "... (%zu lines left out) ...\n", lines - keep);
    buf_adds(&o, m);
    buf_adds(&o, q);
    free(s);
    return buf_take(&o);
}

/* ' quoted for sh. */
static void sh_quote(Buf *b, const char *s)
{
    buf_adds(b, "'");
    for (; *s; s++) {
        if (*s == '\'')
            buf_adds(b, "'\\''");
        else
            buf_add(b, s, 1);
    }
    buf_adds(b, "'");
}

#define LOCAL_KEEP_BYTES (4u << 20)     /* what a run keeps for the note, at most */
#define LOCAL_KEEP_LINES 400

/* ! with no session: the commands run here, in the vault's folder, with
 * the terminal (so ping and a sudo password work, and Ctrl-C stops them);
 * what they print is shown as it comes and added to the note, with
 * secrets hidden. */
static void run_here(App *a)
{
    const Note *n = current(a);
    if (!n || !a->run.len) {
        sv_free(&a->run);
        return;
    }
    char *rel = xstrdup(n->rel);
    Buf script = {0};
    for (size_t i = 0; i < a->run.len; i++) {
        Buf shown = {0};
        buf_adds(&shown, "$ ");
        buf_adds(&shown, a->run.items[i]);
        buf_adds(&script, "printf '%s\\n' ");
        sh_quote(&script, shown.s);
        buf_adds(&script, "\n");
        buf_adds(&script, a->run.items[i]);
        buf_adds(&script, "\n");
        buf_free(&shown);
    }
    size_t count = a->run.len;
    sv_free(&a->run);

    def_prog_mode();
    mouse_drags(0);
    endwin();
    printf("\n-- cnotes: running %zu command%s on this computer, in %s (Ctrl-C stops)\n\n",
           count, count == 1 ? "" : "s", a->root);
    fflush(stdout);
    struct sigaction ign, old_int, old_quit, old_tstp;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old_int);      /* Ctrl-C is for the commands, not us */
    sigaction(SIGQUIT, &ign, &old_quit);
    sigaction(SIGTSTP, &ign, &old_tstp);    /* (and stays ignored in them: no Ctrl-Z) */
    Buf out = {0};
    int fds[2], status = 0, cut = 0, started = 0;
    if (pipe(fds) == 0) {
        pid_t pid = fork();
        if (pid == 0) {
            struct sigaction dfl;
            memset(&dfl, 0, sizeof dfl);
            dfl.sa_handler = SIG_DFL;
            sigemptyset(&dfl.sa_mask);
            sigaction(SIGINT, &dfl, NULL);
            sigaction(SIGQUIT, &dfl, NULL);
            dup2(fds[1], 1);
            dup2(fds[1], 2);
            close(fds[0]);
            close(fds[1]);
            static const char *const drop[] = { "CNOTES_SSH_PANE", "CNOTES_SSH_NOTE",
                "CNOTES_SSH_HOST", "CNOTES_HOME", "CNOTES_START_NOTE", "CNOTES_TUTORIAL", NULL };
            for (const char *const *d = drop; *d; d++)
                unsetenv(*d);
            if (chdir(a->root) != 0)
                _exit(126);
            execl("/bin/sh", "sh", "-c", script.s, (char *)NULL);
            _exit(127);
        }
        close(fds[1]);
        if (pid > 0) {
            started = 1;
            char chunk[4096];
            for (;;) {
                ssize_t got = read(fds[0], chunk, sizeof chunk);
                if (got < 0 && errno == EINTR)
                    continue;
                if (got <= 0)
                    break;
                size_t w = 0;
                while (w < (size_t)got) {   /* on screen as it comes */
                    ssize_t k = write(1, chunk + w, (size_t)got - w);
                    if (k < 0 && errno == EINTR)
                        continue;
                    if (k <= 0)
                        break;
                    w += (size_t)k;
                }
                if (out.len + (size_t)got <= LOCAL_KEEP_BYTES)
                    buf_add(&out, chunk, (size_t)got);
                else
                    cut = 1;
            }
            cn_waitpid(pid, &status);
        }
        close(fds[0]);
    }
    char state[64];
    if (!started)
        snprintf(state, sizeof state, "could not start");
    else if (WIFSIGNALED(status))
        snprintf(state, sizeof state, "stopped");
    else
        snprintf(state, sizeof state, "exit %d", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    printf("\n-- %s; the output is at the end of %s. Enter: back to cnotes ", state, rel);
    fflush(stdout);
    for (;;) {                              /* (Ctrl-C is still ignored here) */
        char ch;
        ssize_t k = read(0, &ch, 1);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0 || ch == '\n' || ch == '\r')
            break;
    }
    sigaction(SIGINT, &old_int, NULL);
    sigaction(SIGQUIT, &old_quit, NULL);
    sigaction(SIGTSTP, &old_tstp, NULL);
    reset_prog_mode();
    flushinp();
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);
    buf_free(&script);

    char *plain = plain_text(out.s ? out.s : "", out.len);
    buf_free(&out);
    Redactor rd;
    char rerr[400];
    if (redactor_init(&rd, a->set->ssh_redact_builtin, a->set->ssh_redact, rerr,
                      sizeof rerr) == 0) {
        size_t ol;
        char *safe = redact(&rd, plain, strlen(plain), &ol);
        redactor_free(&rd);
        free(plain);
        plain = safe;
    }
    plain = ends_of(plain, LOCAL_KEEP_LINES);
    Buf body = {0};
    buf_adds(&body, plain[0] ? plain : "(no output)\n");
    if (cut)
        buf_adds(&body, "(the output went on past 4 MB: the rest is not kept)\n");
    free(plain);
    char when[40], head[300];
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
    if (a->run_title[0])                    /* :ping web01 and the like */
        snprintf(head, sizeof head, "%s %.100s (%s)", when, a->run_title, state);
    else
        snprintf(head, sizeof head, "%s on this computer (%s)", when, state);
    a->run_title[0] = '\0';
    char *path = ops_note_path(a->root, rel);
    char *text = read_file(path);
    char *with = hosts_add_visit(text ? text : "", head, NULL);
    char *done = hosts_add_block(with, body.s);
    int rc = write_file_atomic(path, done, strlen(done));
    free(done);
    free(with);
    free(text);
    free(path);
    buf_free(&body);
    if (rc != 0) {
        snprintf(a->msg, sizeof a->msg, "ran (%s), but cannot write %s", state, rel);
        snprintf(a->run_state, sizeof a->run_state, "%s", state);
        free(rel);
        return;
    }
    reload(a, rel);
    const Note *back = current(a);
    if (back && !strcmp(back->rel, rel)) {  /* show what came in */
        a->cur = line_count(preview_text(a)) - 1;
        scroll_rows(a, 1L << 30);
    }
    snprintf(a->msg, sizeof a->msg, "ran %zu command%s here (%s): the output is at the end",
             count, count == 1 ? "" : "s", state);
    snprintf(a->run_state, sizeof a->run_state, "%s", state);
    free(rel);
}

void run_commands(App *a)
{
    if (a->run_local) {
        run_here(a);
        return;
    }
    size_t sent = 0;
    for (size_t i = 0; i < a->run.len; i++) {
        /* tmux takes a ; at the end of an argument for the end of its command
         * (and drops it); \; is a ; that stays: SQL's last character, often */
        const char *line = a->run.items[i];
        size_t ll = strlen(line);
        char *esc = xmalloc(ll + 2);
        memcpy(esc, line, ll + 1);
        if (ll && line[ll - 1] == ';') {
            esc[ll - 1] = '\\';
            esc[ll] = ';';
            esc[ll + 1] = '\0';
        }
        char *text[] = { "tmux", "send-keys", "-t", a->ssh_pane, "-l", esc, NULL };
        char *enter[] = { "tmux", "send-keys", "-t", a->ssh_pane, "Enter", NULL };
        int bad = hosts_run(text, NULL) != 0 || hosts_run(enter, NULL) != 0;
        free(esc);
        if (bad)
            break;
        sent++;
    }
    if (sent < a->run.len) {
        snprintf(a->msg, sizeof a->msg, "the session to %s has ended%s", a->ssh_host,
                 sent ? " part way" : "");
        snprintf(a->run_state, sizeof a->run_state, "the session had ended");
    } else {
        snprintf(a->run_state, sizeof a->run_state, "sent to %s", a->ssh_host);
        char *sel[] = { "tmux", "select-pane", "-t", a->ssh_pane, NULL };
        hosts_run(sel, NULL);               /* over to the session, to watch it */
        snprintf(a->msg, sizeof a->msg, "sent %zu command%s to %s", sent,
                 sent == 1 ? "" : "s", a->ssh_host);
    }
    sv_free(&a->run);
}

/* ---------------------------------------------------------------- connect */

/* The host note under the bar, in the Sessions view or a notes list. */
const Note *session_note(const App *a)
{
    if (a->sessview) {
        const Session *se = session_cur(a);
        return se && se->note >= 0 ? &a->vault.notes[se->note] : NULL;
    }
    const Note *n = current(a);
    return n && hosts_is_session(n, a->set->ssh_folder) ? n : NULL;
}

/* The first line of a command's output, made safe for the status line. */
static void first_line(const Buf *out, char *said, size_t n)
{
    const char *line = out->s ? out->s : "";
    while (*line == '\n')
        line++;
    size_t ll = strcspn(line, "\n");
    snprintf(said, n, "%.*s", (int)(ll < n - 1 ? ll : n - 1), line);
    for (char *q = said; *q; q++)           /* no escape sequences on our screen */
        if ((unsigned char)*q < 0x20 || *q == 0x7f)
            *q = '?';
}

#define HOME_SESSION "cnotes"

/* Is `needle` in the first n bytes of `hay`? (memmem is not POSIX.) */
static int memmem_ok(const char *hay, size_t n, const char *needle)
{
    size_t k = strlen(needle);
    for (size_t i = 0; i + k <= n; i++)
        if (!memcmp(hay + i, needle, k))
            return 1;
    return 0;
}

/* Outside tmux, C and $ move cnotes into a tmux session of its own,
 * "cnotes": cnotes in its first window (the home, on the same note), and
 * each connection (or the shell) beside it. Then this cnotes hands the
 * terminal to tmux attach and is gone, so nothing waits behind tmux; q in
 * the home closes the lot. A "cnotes" session that is already there (from
 * before, detached) is used as it is. `name`: the host to connect to, or
 * NULL for a shell. Returns only if it could not (the message says why). */
static const char *shell_command(App *a, Buf *cmd, int *device);

static void move_into_tmux(App *a, const char *name)
{
    char *tv[] = { "tmux", "-V", NULL };
    if (hosts_run(tv, NULL) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s uses tmux, which is not installed: "
                 "sudo dnf install tmux (or apt install tmux)", name ? "C" : "$");
        return;
    }
    char *exe = cn_self_exe();
    char *has[] = { "tmux", "has-session", "-t", "=" HOME_SESSION, NULL };
    int made = 0;
    Buf out = {0};
    char said[300] = "";
    if (hosts_run(has, NULL) != 0) {        /* the home: cnotes, on this note */
        const Note *n = current(a);
        Buf start = {0}, homev = {0}, conf = {0};
        buf_adds(&start, "CNOTES_START_NOTE=");
        buf_adds(&start, n ? n->rel : "");
        buf_adds(&homev, "CNOTES_HOME=" HOME_SESSION);
        const char *cf = getenv("CNOTES_CONFIG");   /* (tmux's own server may not have it) */
        buf_adds(&conf, "CNOTES_CONFIG=");
        buf_adds(&conf, cf ? cf : "");
        const char *tut = tut_env();        /* the tutorial goes on in there */
        Buf tutv = {0};
        buf_adds(&tutv, tut ? tut : homev.s);
        char *argv[] = { "tmux", "new-session", "-d", "-s", HOME_SESSION, "-n", "notes",
                         "-c", a->root, "--", "env", homev.s, start.s,
                         cf && *cf ? conf.s : homev.s, tutv.s,
                         exe, "--vault", a->root, NULL };
        int rc = hosts_run_all(argv, &out);
        buf_free(&start);
        buf_free(&homev);
        buf_free(&conf);
        buf_free(&tutv);
        if (rc != 0) {
            first_line(&out, said, sizeof said);
            snprintf(a->msg, sizeof a->msg, "tmux: %s", said[0] ? said : "could not start");
            buf_free(&out);
            free(exe);
            return;
        }
        made = 1;
        buf_free(&out);
    }
    /* From here, tmux commands land in that session: $TMUX and $TMUX_PANE
     * say where, as they would inside it. */
    char *where[] = { "tmux", "display", "-p", "-t", "=" HOME_SESSION ":^",
                      "#{socket_path},#{pid},#{session_id} #{pane_id}", NULL };
    char info[600] = "", pane[32] = "";
    if (hosts_run(where, &out) == 0 && out.s) {
        char *sp = strchr(out.s, ' ');
        if (sp) {
            snprintf(info, sizeof info, "%.*s", (int)(sp - out.s), out.s);
            snprintf(pane, sizeof pane, "%.*s", (int)strcspn(sp + 1, "\n"), sp + 1);
        }
    }
    buf_free(&out);
    char *dollar = strrchr(info, '$');      /* (TMUX's last part: the number) */
    if (dollar)
        memmove(dollar, dollar + 1, strlen(dollar));
    int rc = -1;
    if (info[0] && pane[0]) {
        setenv("TMUX", info, 1);
        setenv("TMUX_PANE", pane, 1);
        if (name) {                         /* "--": the name is never an option */
            char *argv[] = { exe, "--vault", a->root, "connect", "--", (char *)name, NULL };
            rc = hosts_run_all(argv, &out);
        } else {                            /* (in a course: the lesson's host, as $ in tmux) */
            Buf cmd = {0};
            int device = 0;
            shell_command(a, &cmd, &device);
            char *argv[] = { "tmux", "split-window", "-h", "-c", a->root, "-t", pane,
                             cmd.len ? cmd.s : NULL, NULL };
            rc = hosts_run_all(argv, &out);
            buf_free(&cmd);
        }
        unsetenv("TMUX");
        unsetenv("TMUX_PANE");
    }
    free(exe);
    if (rc != 0) {
        first_line(&out, said, sizeof said);
        snprintf(a->msg, sizeof a->msg, "%s", said[0] ? said : "tmux could not open it");
        buf_free(&out);
        if (made) {                         /* (nothing in it but a home: gone) */
            char *kill[] = { "tmux", "kill-session", "-t", "=" HOME_SESSION, NULL };
            hosts_run(kill, NULL);
        }
        return;
    }
    buf_free(&out);
    char *say[] = { "tmux", "run-shell", "-b", made
        ? "sleep 1; tmux display-message -d 7000 'cnotes moved into tmux (session cnotes): "
          "Ctrl-b 0 your notes, Ctrl-b 1-9 connections, q at home closes it all'"
        : "sleep 1; tmux display-message -d 7000 'back in your cnotes tmux session: "
          "Ctrl-b 0 your notes, Ctrl-b w lists the windows'", NULL };
    hosts_run(say, NULL);                   /* (once attached: shown on tmux's bar) */
    def_prog_mode();                        /* over to tmux, for good */
    mouse_drags(0);
    endwin();
    cn_exec_attach("=" HOME_SESSION, "cnotes: closed the cnotes tmux session, its "
                   "connections and notes; each visit is in its host's note");
    reset_prog_mode();                      /* (tmux would not start) */
    refresh();
    mouse_drags(1);
    snprintf(a->msg, sizeof a->msg, "could not attach to tmux: tmux attach -t %s",
             HOME_SESSION);
}

/* Runs cnotes itself (argv[0], from cn_self_exe) for C and F. Inside
 * tmux (or when `quiet`: what it opens needs no terminal) it runs apart,
 * and its first line becomes the message; outside, it takes the terminal
 * (as the editor does) and cnotes comes back when it ends. */
static void run_self(App *a, char **argv, const char *fallback, int quiet)
{
    const char *tmux = getenv("TMUX");
    if (quiet || (tmux && *tmux)) {        /* quiet: it needs no terminal (RDP, VNC) */
        Buf out = {0};
        int rc = hosts_run_all(argv, &out);
        char said[300];                     /* its first line says what happened */
        first_line(&out, said, sizeof said);
        if (rc == 0 && fallback[0])
            snprintf(a->msg, sizeof a->msg, "%s", fallback);
        else
            snprintf(a->msg, sizeof a->msg, "%s", said[0] ? said : "cnotes failed");
        buf_free(&out);
        return;
    }
    def_prog_mode();
    mouse_drags(0);
    endwin();
    pid_t pid = fork();
    if (pid == 0) {
        execv(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    if (pid > 0 && cn_waitpid(pid, &status) < 0)
        status = 1 << 8;                    /* (as if it failed: say so) */
    if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fputs("\n[press Enter to go back to cnotes]", stdout);
        fflush(stdout);
        int ch;
        while ((ch = getchar()) != EOF && ch != '\n')
            ;
    }
    reset_prog_mode();
    flushinp();                             /* (what was typed meanwhile: not ours) */
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);
}

/* The host under the bar (its note's title, or the Sessions row's name),
 * into name. Says why not and returns -1 if there is none. */
static int bar_host(App *a, char *name, size_t n, const char *key_says)
{
    const Note *note = session_note(a);
    const Session *se = a->sessview ? session_cur(a) : NULL;
    if (!note && !se) {
        snprintf(a->msg, sizeof a->msg, "%s: put the bar on a host note (S lists them)",
                 key_says);
        return -1;
    }
    snprintf(name, n, "%s", note ? note->title : se->name);
    if (name[0] == '-') {                   /* (a file called -x.md: not a host) */
        snprintf(a->msg, sizeof a->msg, "'%s' is not a host name", name);
        return -1;
    }
    return 0;
}

/* C: cnotes connect to the host under the bar. */
void connect_session(App *a)
{
    char name[256], ok[400];
    if (bar_host(a, name, sizeof name, "C connects to a host") != 0)
        return;
    char *exe = cn_self_exe();              /* "--": the name is never an option */
    char *argv[] = { exe, "--vault", a->root, "connect", "--", name, NULL };
    snprintf(ok, sizeof ok, "%s: connected in a new tmux window", name);
    const Note *n = session_note(a);        /* RDP, VNC: cnotes says where it opened */
    HostSession hs;
    char err[400];
    int viewer = n && hosts_session(n, name, &hs, err, sizeof err) == 0 &&
                 (hs.proto == PROTO_RDP || hs.proto == PROTO_VNC);
    const char *tmux = getenv("TMUX");
    if (!viewer && !(tmux && *tmux))
        move_into_tmux(a, name);            /* (returns only if it could not) */
    else
        run_self(a, argv, viewer ? "" : ok, viewer);
    free(exe);
    char rel[600];
    snprintf(rel, sizeof rel, "%s", current(a) ? current(a)->rel : "");
    reload(a, rel[0] ? rel : NULL);         /* the visit is in the note now */
}

/* F: sftp to a host: under the live session's pane when cnotes ssh opened
 * this cnotes and the bar is on that host (or on no host), else to the
 * host under the bar, as C would connect. */
void sftp_session(App *a)
{
    char name[256];
    const Note *note = session_note(a);
    const Session *se = a->sessview ? session_cur(a) : NULL;
    int beside = 0;
    if (a->ssh_pane[0] && !note && !se) {
        snprintf(name, sizeof name, "%s", a->ssh_host);
        beside = 1;
    } else if (bar_host(a, name, sizeof name, "F opens sftp to a host") != 0) {
        return;
    } else {
        beside = a->ssh_pane[0] && strcmp(name, a->ssh_host) == 0;
    }
    char *exe = cn_self_exe();
    char *with[] = { exe, "--vault", a->root, "sftp", "--pane", a->ssh_pane, "--", name, NULL };
    char *alone[] = { exe, "--vault", a->root, "sftp", "--", name, NULL };
    run_self(a, beside ? with : alone, "", 0);
    free(exe);
}

/* folder/name, or name when the folder is "" (the vault's top). */
static void join_rel(char *out, size_t n, const char *folder, const char *name)
{
    snprintf(out, n, "%s%s%s", folder, folder[0] ? "/" : "", name);
}

/* n in S: saves a new session as a host note, from what was typed:
 * [folder/][scheme://][user@]host[:port] or [folder/]serial:/dev/x[@baud]. */
void session_create(App *a, const char *typed)
{
    NewSession ns;
    char err[400];
    if (hosts_parse_new(typed, &ns, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "not saved: %s", err);
        return;
    }
    long had = hosts_find(&a->vault, a->set->ssh_folder, ns.name);
    if (had >= 0) {
        snprintf(a->msg, sizeof a->msg, "%s is already saved (%s): e edits it", ns.name,
                 a->vault.notes[had].rel);
        reload(a, a->vault.notes[had].rel);
        return;
    }
    char sub[460], rel[720];
    if (ns.folder[0])
        join_rel(sub, sizeof sub, a->set->ssh_folder, ns.folder);
    else
        snprintf(sub, sizeof sub, "%s", a->set->ssh_folder);
    join_rel(rel, sizeof rel, sub, ns.name);
    Buf b = {0};                            /* every value was checked by the parser */
    buf_adds(&b, "---\n");
    if (ns.proto != PROTO_SSH) {
        buf_adds(&b, "protocol: ");
        buf_adds(&b, hosts_proto_name(ns.proto));
        buf_adds(&b, "\n");
    }
    if (ns.proto == PROTO_SERIAL) {
        buf_adds(&b, "device: ");
        buf_adds(&b, ns.device);
        buf_adds(&b, "\nbaud: ");
        buf_adds(&b, ns.baud[0] ? ns.baud : "9600");
    } else if (ns.proto == PROTO_SQLITE) {
        buf_adds(&b, "file: \"");           /* (checked: no " or \ in it) */
        buf_adds(&b, ns.file);
        buf_adds(&b, "\"");
    } else {
        buf_adds(&b, "host: ");
        buf_adds(&b, ns.target);
        if (ns.port[0]) {
            buf_adds(&b, "\nport: ");
            buf_adds(&b, ns.port);
        }
        if (ns.database[0]) {
            buf_adds(&b, "\ndatabase: ");
            buf_adds(&b, ns.database);
        }
    }
    buf_adds(&b, "\n---\n# ");
    buf_adds(&b, ns.name);
    buf_adds(&b, "\n");
    int rc = ops_create_note(a->root, rel, b.s, err, sizeof err);
    buf_free(&b);
    if (rc != 0) {
        snprintf(a->msg, sizeof a->msg, "not saved: %s", err);
        return;
    }
    reload(a, rel);
    for (size_t i = 0; i < a->nsess; i++)   /* the bar on the new one */
        if (!strcmp(a->sess[i].name, ns.name))
            a->sesssel = i;
    snprintf(a->msg, sizeof a->msg, "saved %s: Enter connects, e edits its settings", ns.name);
}

/* Open connections in this cnotes' tmux session: windows other than our
 * own that are not marked (closed), (failed), (stopped) or (ended). */
static int open_connections(void)
{
    const char *me = getenv("TMUX_PANE");
    char mine[32] = "";
    Buf out = {0};
    if (!me || !*me)
        return 0;
    char *own[] = { "tmux", "display", "-p", "-t", (char *)me, "#{window_id}", NULL };
    if (hosts_run(own, &out) == 0 && out.s)
        snprintf(mine, sizeof mine, "%.*s", (int)strcspn(out.s, "\n"), out.s);
    buf_free(&out);
    if (!mine[0])
        return 0;
    char *argv[] = { "tmux", "list-windows", "-t", (char *)me, "-F",
                     "#{window_id} #{window_name}", NULL };
    int open = 0;
    size_t ml = strlen(mine);
    if (hosts_run(argv, &out) == 0 && out.s)
        for (char *l = out.s; *l; ) {
            size_t n = strcspn(l, "\n");
            int ours = n > ml && !strncmp(l, mine, ml) && l[ml] == ' ';
            int home = n > ml + 1 && !strncmp(l + ml + 1, "notes", 5) && n == ml + 6;
            int ended = n > 1 && l[n - 1] == ')' &&
                        (memmem_ok(l, n, "(closed)") || memmem_ok(l, n, "(failed)") ||
                         memmem_ok(l, n, "(stopped)") || memmem_ok(l, n, "(ended "));
            open += n && !ours && !home && !ended;
            l += n + (l[n] == '\n');
        }
    buf_free(&out);
    return open;
}

/* q (or Ctrl-C) in the home cnotes of a cnotes tmux session: quitting
 * closes the session's windows too. With connections still open, the
 * first q asks (`armed`: it already did). Returns 1 to quit. */
int home_quit(App *a, int armed)
{
    if (!a->home[0])
        return 1;
    int open = open_connections();
    if (open && !armed) {
        a->quit_armed = 1;
        snprintf(a->msg, sizeof a->msg, "%d connection%s still open: q again closes %s and "
                 "quits, any other key stays", open, open == 1 ? " is" : "s are",
                 open == 1 ? "it" : "them");
        return 0;
    }
    a->kill_home = 1;
    return 1;
}

/* How the session beside us went, from its window's name (the wrapper
 * marks it), and how long it has been since it started. */
static void session_outcome(char *how, size_t hn, char *len, size_t ln)
{
    const char *me = getenv("TMUX_PANE"), *t0 = getenv("CNOTES_VISIT_T0");
    Buf out = {0};
    snprintf(how, hn, "ended");
    if (me && *me) {
        char *argv[] = { "tmux", "display", "-p", "-t", (char *)me, "#{window_name}", NULL };
        if (hosts_run(argv, &out) == 0 && out.s) {
            const char *w = out.s;
            if (strstr(w, "(closed)"))
                snprintf(how, hn, "closed normally");
            else if (strstr(w, "(failed)"))
                snprintf(how, hn, "the connection failed or was lost");
            else if (strstr(w, "(stopped)"))
                snprintf(how, hn, "stopped with Ctrl-C");
            else if (strstr(w, "(ended "))
                snprintf(how, hn, "ended with status %d", atoi(strstr(w, "(ended ") + 7));
        }
        buf_free(&out);
    }
    long long secs = t0 && *t0 ? (long long)cn_now() - atoll(t0) : -1;
    len[0] = '\0';
    if (secs >= 60)
        snprintf(len, ln, secs < 3600 ? "%lld min" : "%lld h", secs < 3600 ? secs / 60 : secs / 3600);
    else if (secs >= 0)
        snprintf(len, ln, "under a minute");
}

/* As the cnotes beside a session quits: a word on tmux's bar about what
 * happened (the window is about to close) and what is still open. */
void leaving_message(const App *a)
{
    if (!a->ssh_pane[0] || !getenv("TMUX"))
        return;
    int open = open_connections();
    char text[1000], more[160];
    if (open)
        snprintf(more, sizeof more, "%d connection%s still open (Ctrl-b w lists them)", open,
                 open == 1 ? "" : "s");
    else
        snprintf(more, sizeof more, "no connections open");
    if (a->ssh_ended)
        snprintf(text, sizeof text, "%.200s: window closed. The visit is in %.400s; %s",
                 a->ssh_host, a->ssh_note, more);
    else
        snprintf(text, sizeof text, "%.200s: notes closed, the connection is still open "
                 "(type exit there to end it)", a->ssh_host);
    for (char *q = text; *q; q++)           /* (tmux reads # as a format) */
        if (*q == '#')
            *q = ' ';
    char *argv[] = { "tmux", "display-message", "-d", "6000", text, NULL };
    hosts_run(argv, NULL);
}

/* Beside a session (cnotes ssh): once the session has ended (its pane is
 * gone) and its window has been shown since, this cnotes quits when the
 * window is left, so the window closes instead of staying "(closed)".
 * Called on idle wake-ups. Returns 1 to quit, -1 to redraw (it has just
 * ended: the status line says so), else 0. */
int watch_session(App *a)
{
    if (!a->ssh_pane[0])
        return 0;
    Buf out = {0};
    int fresh = 0;
    if (!a->ssh_ended) {
        char *argv[] = { "tmux", "display", "-p", "-t", a->ssh_pane, "#{pane_id}", NULL };
        size_t pl = strlen(a->ssh_pane);    /* (a pane that is gone: tmux may say */
        if (hosts_run(argv, &out) == 0 && out.s &&   /* nothing, and still succeed) */
            !strncmp(out.s, a->ssh_pane, pl) && (out.s[pl] == '\n' || !out.s[pl])) {
            buf_free(&out);
            return 0;                       /* still going */
        }
        buf_free(&out);
        a->ssh_ended = 1;
        char how[160], len[48] = "";
        session_outcome(how, sizeof how, len, sizeof len);
        snprintf(a->msg, sizeof a->msg, "%s: %s%s%s. Visit noted; leave this window "
                 "(Ctrl-b 0, or q) and it closes", a->ssh_host, how, len[0] ? ", " : "", len);
        fresh = 1;
    }
    const char *me = getenv("TMUX_PANE");
    if (!me || !*me)
        return 0;
    char *argv[] = { "tmux", "display", "-p", "-t", (char *)me, "#{window_active}", NULL };
    int quit = 0;
    if (hosts_run(argv, &out) == 0 && out.s && (out.s[0] == '0' || out.s[0] == '1')) {
        int active = out.s[0] == '1';
        if (active)
            a->ssh_seen_end = 1;
        quit = !active && a->ssh_seen_end;
    }
    buf_free(&out);
    return quit ? 1 : fresh ? -1 : 0;
}

/* What $ runs in its pane: in a course, the lesson's host (its device's
 * console, or ssh to it); else nothing (the user's shell). *device: 1 for a
 * device's console. Returns the host, or NULL. */
static const char *shell_command(App *a, Buf *cmd, int *device)
{
    const char *lab = tut_lab_host();       /* a course: a shell on its lesson's host */
    char *console = lab ? tut_lab_console() : NULL;
    *device = console != NULL;
    if (console) {                          /* a device: its console */
        buf_adds(cmd, console);
        buf_adds(cmd, "; echo; printf '(the console of ");
        buf_adds(cmd, lab);
        buf_adds(cmd, " closed) Enter closes this pane. '; read x");
        free(console);
    } else if (lab) {                       /* (the host: a-z 0-9 . _ -, checked) */
        buf_adds(cmd, a->set->ssh_command);
        buf_adds(cmd, " ");
        buf_adds(cmd, lab);
        buf_adds(cmd, "; echo; printf '(ssh to ");
        buf_adds(cmd, lab);
        buf_adds(cmd, " ended) Enter closes this pane. '; read x");
    }
    return lab;
}

/* $: a shell beside cnotes, in the vault's folder: a tmux pane to the
 * right; outside tmux, cnotes moves into tmux first, as C does. */
void open_shell(App *a)
{
    const char *tmux = getenv("TMUX"), *me = getenv("TMUX_PANE");
    if (!(tmux && *tmux)) {
        move_into_tmux(a, NULL);
        return;
    }
    Buf cmd = {0};
    int device = 0;
    const char *lab = shell_command(a, &cmd, &device);
    char *with[] = { "tmux", "split-window", "-h", "-c", a->root, "-t", (char *)me,
                     cmd.s, NULL };
    char *without[] = { "tmux", "split-window", "-h", "-c", a->root, cmd.s, NULL };
    Buf out = {0};
    if (hosts_run_all(me && *me ? with : without, &out) == 0) {
        if (lab && device)
            snprintf(a->msg, sizeof a->msg, "the console of %s, beside the lesson: Ctrl-] leaves it", lab);
        else if (lab)
            snprintf(a->msg, sizeof a->msg, "%s, beside the lesson: exit closes it", lab);
        else
            snprintf(a->msg, sizeof a->msg, "a shell beside cnotes, in the vault's folder: "
                     "exit (or Ctrl-D) closes it");
    } else {
        char said[300];
        first_line(&out, said, sizeof said);
        snprintf(a->msg, sizeof a->msg, "tmux: %s", said[0] ? said : "could not open a shell");
    }
    buf_free(&out);
    buf_free(&cmd);
}

/* --------------------------------------------- S: is each host answering */

/* While S shows, `cnotes status all --tsv` runs apart about once a minute
 * (a host that does not answer takes its whole timeout, and a name may
 * take long to look up, so not in here); its lines come in at the idle
 * ticks, and the rows show up or DOWN. */
#define STATUS_EVERY 60

static int status_read(App *a)
{
    char chunk[4096];
    ssize_t got;
    while ((got = read(a->stat_fd, chunk, sizeof chunk)) > 0)
        if (a->stat_out.len < 1024 * 1024)
            buf_add(&a->stat_out, chunk, (size_t)got);
    if (got != 0)
        return 0;                           /* more to come */
    close(a->stat_fd);
    a->stat_fd = -1;
    int st;
    cn_waitpid(a->stat_pid, &st);
    a->stat_pid = 0;
    a->stat_at = (long long)cn_now();
    sv_free(&a->stat_names);
    iv_free(&a->stat_state);
    sv_free(&a->stat_seen);
    for (const char *p = a->stat_out.s; p && *p; ) {   /* name state ms seen why */
        size_t len = strcspn(p, "\n");
        char line[1200];
        snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line - 1 ? len : sizeof line - 1), p);
        p += len + (p[len] == '\n');
        char *f[5] = { 0 };
        char *save = line;
        for (int k = 0; k < 5 && save; k++) {
            f[k] = save;
            char *tab = strchr(save, '\t');
            if (tab)
                *tab = '\0';
            save = tab ? tab + 1 : NULL;
        }
        if (!f[3])
            continue;
        int state = PROBE_UNKNOWN;
        for (int k = PROBE_UNKNOWN; k <= PROBE_LOCAL; k++)
            if (!strcmp(f[1], inv_probe_word(k)))
                state = k;
        sv_push(&a->stat_names, xstrdup(f[0]));
        iv_push(&a->stat_state, (size_t)state);
        sv_push(&a->stat_seen, xstrdup(f[3]));
    }
    buf_free(&a->stat_out);
    if (a->sessview)
        sessions_load(a);
    return 1;
}

int status_tick(App *a)
{
    if (a->stat_pid > 0 && a->stat_fd >= 0)
        return status_read(a);
    if (!a->sessview || !a->set->host_status || a->ssh_pane[0] ||
        (long long)cn_now() - a->stat_at < STATUS_EVERY)
        return 0;
    int fd[2];
    if (pipe(fd) != 0)
        return 0;
    char *exe = cn_self_exe();
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 2);
        }
        dup2(fd[1], 1);
        close(fd[0]);
        close(fd[1]);
        StrVec argv = {0};
        sv_push(&argv, xstrdup(exe ? exe : "cnotes"));
        static const char *const rest[] = { "--vault", NULL, "status", "all", "--tsv",
                                            "--timeout", "3" };
        for (size_t k = 0; k < sizeof rest / sizeof rest[0]; k++)
            sv_push(&argv, xstrdup(rest[k] ? rest[k] : a->root));
        sv_push(&argv, NULL);
        execv(argv.items[0], argv.items);
        _exit(127);
    }
    free(exe);
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        a->stat_at = (long long)cn_now();   /* (not again at once) */
        return 0;
    }
    fcntl(fd[0], F_SETFL, fcntl(fd[0], F_GETFL) | O_NONBLOCK);
    fcntl(fd[0], F_SETFD, FD_CLOEXEC);
    a->stat_pid = pid;
    a->stat_fd = fd[0];
    buf_free(&a->stat_out);
    return 0;
}

void status_stop(App *a)
{
    if (a->stat_pid > 0) {
        kill(a->stat_pid, SIGTERM);
        int st;
        cn_waitpid(a->stat_pid, &st);
    }
    if (a->stat_fd >= 0)
        close(a->stat_fd);
    a->stat_pid = 0;
    a->stat_fd = -1;
    buf_free(&a->stat_out);
    sv_free(&a->stat_names);
    iv_free(&a->stat_state);
    sv_free(&a->stat_seen);
}

/* ---------------------------------------------------------------- runbook */

/* What the fence line (file line `ln`, 1-based) says its block is: 1 a
 * shell's ("```sh", "```bash", "~~~console" and the like), 2 SQL ("```sql",
 * "```psql", "```mysql", "```tsql"...), 0 something else or nothing
 * (*tagged says which). */
static int fence_kind(const char *text, size_t ln, int *tagged)
{
    const char *p = text;
    for (size_t k = 1; k < ln && p; k++) {
        p = strchr(p, '\n');
        if (p)
            p++;
    }
    *tagged = 0;
    if (!p)
        return 0;
    while (*p == ' ')
        p++;
    while (*p == '`' || *p == '~')
        p++;
    while (*p == ' ')
        p++;
    size_t l = strcspn(p, " \r\n{");
    if (!l)
        return 0;
    *tagged = 1;
    static const char *const sh[] = { "sh", "bash", "shell", "console", "zsh", "fish", "ksh",
                                      "powershell", "ps1", "pwsh", "cmd", "bat", "batch", NULL };
    static const char *const sql[] = { "sql", "psql", "pgsql", "plpgsql", "postgresql",
                                       "mysql", "tsql", "sqlite", "plsql", NULL };
    for (size_t i = 0; sh[i]; i++)
        if (strlen(sh[i]) == l && !strncasecmp(p, sh[i], l))
            return 1;
    for (size_t i = 0; sql[i]; i++)
        if (strlen(sql[i]) == l && !strncasecmp(p, sql[i], l))
            return 2;
    return 0;
}

/* The session beside this cnotes: 2 a SQL database's, 1 another database's
 * (mongo, redis), 0 none or not a database. */
static int beside_db(const App *a)
{
    if (!a->ssh_pane[0])
        return 0;
    long idx = vault_find_rel(&a->vault, a->ssh_note);
    HostSession hs;
    char err[300];
    if (idx < 0 || hosts_session(&a->vault.notes[idx], a->ssh_host, &hs, err, sizeof err) != 0)
        return 0;
    return hosts_proto_is_sql(hs.proto) ? 2 : hosts_proto_is_db(hs.proto) ? 1 : 0;
}

/* Where cnotes's own records start (a dated "## 2026-..." heading, or
 * "## Run"), so output kept there is not taken for steps: a line number,
 * or 0. */
static size_t records_start(const char *text)
{
    size_t ln = 1;
    for (const char *p = text; *p; ln++) {
        if (!strncmp(p, "## 20", 5) || !strncmp(p, "## Run ", 7))
            return ln;
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

void runbook_free(App *a)
{
    for (size_t i = 0; i < a->rb_n; i++)
        sv_free(&a->rb_steps[i]);
    free(a->rb_steps);
    a->rb_steps = NULL;
    a->rb_n = a->rb_at = 0;
    sv_free(&a->rb_log);
}

/* The step's commands into a->run, for the box (and for running). */
static void runbook_show(App *a)
{
    sv_free(&a->run);
    for (size_t i = 0; a->rb_at < a->rb_n && i < a->rb_steps[a->rb_at].len; i++)
        sv_push(&a->run, xstrdup(a->rb_steps[a->rb_at].items[i]));
    a->run_writes[0] = '\0';               /* beside a database: does the step write? */
    if (a->run.len && beside_db(a) == 2) {
        Buf all = {0};
        buf_add(&all, "", 0);
        for (size_t i = 0; i < a->run.len; i++) {
            buf_adds(&all, a->run.items[i]);
            buf_adds(&all, "\n");
        }
        char verb[40];
        if (!db_sql_reads(all.s, verb, sizeof verb))
            snprintf(a->run_writes, sizeof a->run_writes, "%s", verb[0] ? verb : "write");
        buf_free(&all);
    }
}

void runbook_start(App *a)
{
    const Note *n = current(a);
    if (!n || a->trashview || a->sessview) {
        snprintf(a->msg, sizeof a->msg, ":runbook steps through the code blocks of the note "
                 "on screen: open one first");
        return;
    }
    if (turned_off(a, a->set->ssh_runbooks, "ssh_runbooks", ":runbook"))
        return;
    a->run_local = !a->ssh_pane[0];
    if (a->run_local && turned_off(a, a->set->local_run, "local_run",
                                   ":runbook on this computer (with no session open)"))
        return;
    runbook_free(a);
    size_t stop = records_start(n->text), lines = 1;
    for (const char *p = n->text; *p; p++)
        lines += *p == '\n';
    /* the shell blocks (beside a database: the SQL ones); or, if no block
     * says what it is, all of them */
    int want = beside_db(a) == 2 ? 2 : 1;
    for (int pass = 0; pass < 2 && !a->rb_n; pass++) {
        int any_tagged = 0;
        for (size_t ln = 1; ln <= lines; ln++) {
            size_t first, last;
            if (stop && ln >= stop)
                break;
            if (hosts_code_block(n->text, ln, &first, &last) != 0)
                continue;
            int tagged;
            int shell = fence_kind(n->text, first - 1, &tagged) == want;
            any_tagged |= tagged;
            if (pass == 0 ? shell : !tagged) {
                StrVec cmds = {0};
                hosts_commands(n->text, first, last, &cmds);
                if (cmds.len) {
                    a->rb_steps = xrealloc(a->rb_steps, (a->rb_n + 1) * sizeof *a->rb_steps);
                    a->rb_steps[a->rb_n++] = cmds;
                } else {
                    sv_free(&cmds);
                }
            }
            ln = last + 1;                  /* (on past its closing fence) */
        }
        if (pass == 0 && any_tagged && !a->rb_n)
            break;                          /* tagged, but none of them a shell */
    }
    if (!a->rb_n) {
        snprintf(a->msg, sizeof a->msg, "no steps: a runbook is a note with ```%s code blocks, "
                 "one per step", want == 2 ? "sql" : "sh");
        return;
    }
    for (size_t k = 0; k < a->rb_n; k++)
        for (size_t i = 0; i < a->rb_steps[k].len; i++)
            for (const char *p = a->rb_steps[k].items[i]; *p; p++)
                if (((unsigned char)*p < 0x20 && *p != '\t') || *p == 0x7f) {
                    snprintf(a->msg, sizeof a->msg, "not run: step %zu has a control "
                             "character, which would act unseen", k + 1);
                    runbook_free(a);
                    return;
                }
    snprintf(a->rb_rel, sizeof a->rb_rel, "%s", n->rel);
    if (a->run_local)
        snprintf(a->rb_where, sizeof a->rb_where, "on this computer");
    else
        snprintf(a->rb_where, sizeof a->rb_where, "on %s", a->ssh_host);
    a->rb_t0 = (long long)time(NULL);
    a->rb_done = a->rb_skipped = 0;
    a->rb_at = 0;
    a->selecting = 0;
    runbook_show(a);
    a->mode = MODE_RUNBOOK;
}

static void hhmm(char *out, size_t n)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, n, "%H:%M", &tm);
}

/* A step's line in the record: "- [x] 14:02 step 2: `cmd` (exit 0)". */
static void runbook_note(App *a, int done, const char *how)
{
    char t[16];
    hhmm(t, sizeof t);
    const StrVec *st = &a->rb_steps[a->rb_at];
    Buf b = {0};
    char head[80];
    if (done)
        snprintf(head, sizeof head, "- [x] %s step %zu: `", t, a->rb_at + 1);
    else                                    /* (no time for a step not run) */
        snprintf(head, sizeof head, "- [ ] step %zu: `", a->rb_at + 1);
    buf_adds(&b, head);
    for (const char *p = st->len ? st->items[0] : ""; *p; p++)
        buf_add(&b, *p == '`' ? "'" : p, 1);
    buf_adds(&b, st->len > 1 ? "` and more" : "`");
    if (how && *how) {
        buf_adds(&b, " (");
        buf_adds(&b, how);
        buf_adds(&b, ")");
    }
    sv_push(&a->rb_log, buf_take(&b));
}

/* The record, at the end of the runbook's note; then back to the notes. */
static void runbook_finish(App *a, int stopped)
{
    while (stopped && a->rb_at < a->rb_n) {  /* what was left */
        runbook_note(a, 0, "not run");
        a->rb_at++;
    }
    char from[16], to[16], day[16];
    struct tm tm;
    time_t t0 = (time_t)a->rb_t0, t1 = time(NULL);
    localtime_r(&t0, &tm);
    strftime(day, sizeof day, "%Y-%m-%d", &tm);
    strftime(from, sizeof from, "%H:%M", &tm);
    localtime_r(&t1, &tm);
    strftime(to, sizeof to, "%H:%M", &tm);
    char head[400];
    snprintf(head, sizeof head, "## Run %s %s\xE2\x80\x93%s, %s: %d of %zu done%s", day, from, to,
             a->rb_where, a->rb_done, a->rb_n, stopped ? " (stopped)" : "");
    char *path = ops_note_path(a->root, a->rb_rel);
    char *text = read_file(path);
    Buf b = {0};
    buf_adds(&b, text ? text : "");
    if (b.len && b.s[b.len - 1] != '\n')
        buf_adds(&b, "\n");
    buf_adds(&b, "\n");
    buf_adds(&b, head);
    buf_adds(&b, "\n\n");
    for (size_t i = 0; i < a->rb_log.len; i++) {
        buf_adds(&b, a->rb_log.items[i]);
        buf_adds(&b, "\n");
    }
    int rc = write_file_atomic(path, b.s, b.len);
    buf_free(&b);
    free(text);
    free(path);
    a->mode = MODE_NORMAL;
    sv_free(&a->run);
    char rel[512];
    snprintf(rel, sizeof rel, "%s", a->rb_rel);
    int done = a->rb_done, skipped = a->rb_skipped;
    size_t total = a->rb_n;
    runbook_free(a);
    reload(a, rel);
    if (rc != 0)
        snprintf(a->msg, sizeof a->msg, "runbook: %d of %zu done, but %s cannot be written",
                 done, total, rel);
    else
        snprintf(a->msg, sizeof a->msg, "runbook: %d of %zu done%s%s; the run is at the end "
                 "of the note", done, total, skipped ? ", skipped " : "",
                 skipped ? "some" : "");
}

void runbook_key(App *a, int ch)
{
    if (a->rb_at >= a->rb_n) {
        runbook_finish(a, 0);
        return;
    }
    if (a->run_writes[0] && (ch == 'y' || ch == '\n' || ch == KEY_ENTER)) {
        snprintf(a->msg, sizeof a->msg, "step %zu changes data (%s): Y (capital) runs it, s "
                 "skips it", a->rb_at + 1, a->run_writes);
        return;
    }
    if (ch == 'y' || ch == 'Y' || ch == '\n' || ch == KEY_ENTER) {
        a->run_state[0] = '\0';
        runbook_show(a);
        if (a->run_local) {
            a->mode = MODE_NORMAL;          /* (run_here takes the screen) */
            run_here(a);
        } else {
            run_commands(a);
        }
        runbook_note(a, 1, a->run_state);
        a->rb_done++;
    } else if (ch == 's' || ch == 'S') {
        runbook_note(a, 0, "skipped");
        a->rb_skipped++;
    } else if (ch == 27 || ch == 'q') {
        runbook_finish(a, 1);
        return;
    } else {
        snprintf(a->msg, sizeof a->msg, "runbook: y runs step %zu, s skips it, Esc stops",
                 a->rb_at + 1);
        return;
    }
    a->rb_at++;
    if (a->rb_at >= a->rb_n) {
        runbook_finish(a, 0);
        return;
    }
    runbook_show(a);
    a->mode = MODE_RUNBOOK;
}

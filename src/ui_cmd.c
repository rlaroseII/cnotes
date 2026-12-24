/*
 * The : command line. A number (:20, :5-15) goes to lines, as before; a
 * word runs a cnotes command from inside the UI:
 *   - tutorial, guide, setup take the screen: cnotes runs them as it runs
 *     the editor, and comes back to the notes after;
 *   - commands that show something (tasks, check, links, ...) run apart,
 *     and what they print opens in a box that scrolls like ? does;
 *   - commands that change notes (new, rename, daily, done, ...) run the
 *     same way, then the notes are read again;
 *   - help and q are the UI's own.
 * A command is passed to cnotes as its own words (quotes group them), never
 * through a shell.
 */
#define _XOPEN_SOURCE 700
#include "ui_app.h"
#include "findings.h"
#include "nettools.h"
#include "hosts.h"

#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { C_SCREEN, C_SHOW, C_CHANGE, C_UI, C_COPY };

typedef struct {
    const char *name;
    int kind;
    int note_arg;           /* with no argument: 1, the note on screen; 2, the host;
                               3: --ticket, if the note on screen is a ticket;
                               5: the note on screen even with options, and the
                               selected lines (v, :5-15) as --lines */
    const char *what;       /* for Tab's list and :help */
} Cmd;

static const Cmd CMDS[] = {
    { "tutorial",        C_SCREEN, 0, "the lessons (:tutorial 8 starts at lesson 8)" },
    { "guide",           C_SCREEN, 0, "the guide, a note per chapter" },
    { "setup",           C_SCREEN, 0, "the setup questions again" },
    { "playground",      C_SCREEN, 0, "the tutorial's vault, every lab ready, no lessons (--reset)" },
    { "secret",          C_SCREEN, 2, "a host's password from your password manager, to the clipboard for 30s" },
    { "tasks",           C_SHOW,   0, "open tasks by due date (--all: done ones too)" },
    { "check",           C_SHOW,   0, "broken links and notes nothing links to" },
    { "config",          C_SHOW,   0, "the settings in effect, and where each came from" },
    { "list",            C_SHOW,   0, "every note" },
    { "search",          C_SHOW,   0, "notes that match, with the lines" },
    { "tags",            C_SHOW,   0, "every tag, with counts" },
    { "properties",      C_SHOW,   0, "every property, with its type" },
    { "links",           C_SHOW,   1, "what this note links to" },
    { "backlinks",       C_SHOW,   1, "what links to this note" },
    { "mentions",        C_SHOW,   1, "where this note is named without a link" },
    { "headings",        C_SHOW,   1, "this note's headings" },
    { "trash",           C_SHOW,   0, "deleted notes" },
    { "dump",            C_SHOW,   0, "everything cnotes knows, for a bug report" },
    { "status",          C_SHOW,   0, "which hosts answer (all, a folder, #tag, names)" },
    { "inventory",       C_SHOW,   0, "the hosts and their details (--xlsx FILE, --template FILE)" },
    { "backups",         C_SHOW,   2, "a host's kept configurations" },
    { "backup-diff",     C_SHOW,   2, "what changed in a host's configuration" },
    { "subnet",          C_SHOW,   0, "a network's range: 10.0.0.0/22 (--split 24)" },
    { "table",           C_SHOW,   1, "a folder's notes or this note's tables (--xlsx FILE)" },
    { "report",          C_SHOW,   0, "the fleet and the help desk in one workbook (--xlsx FILE)" },
    { "change",          C_CHANGE, 4, "a change: ID HOSTS (--title T) keeps them first; --close (in its note) ends it" },
    { "spell",           C_SHOW,   1, "words this note's spelling checker does not know (--add WORD)" },
    { "print",           C_CHANGE, 5, "this note on paper (v or :5-15 first: those lines; --printer NAME, --copies N, --browser)" },
    { "publish",         C_CHANGE, 0, "a folder as a website: FOLDER (--to DIR)" },
    { "sync",            C_CHANGE, 0, "send and receive the vault's changes (setup URL, create NAME, status)" },
    { "changes",         C_SHOW,   0, "the open changes (--all: closed ones too)" },
    { "handoff",         C_CHANGE, 0, "the shift's handoff: down, open, due, ending, changed, today (--save)" },
    { "timesheet",       C_SHOW,   0, "this week's work log, by day and ticket (--xlsx FILE)" },
    { "import",          C_CHANGE, 0, "host notes from ssh-config, csv, ansible or nmap" },
    { "scan",            C_CHANGE, 0, "who answers on a network: NET/PREFIX (--add: notes)" },
    { "snapshot",        C_CHANGE, 2, "keep a host's snapshots (disk, routes...)" },
    { "snapshots",       C_SHOW,   2, "a host's kept snapshots" },
    { "snapshot-diff",   C_SHOW,   0, "what changed in a snapshot: HOST NAME" },
    { "certs",           C_CHANGE, 2, "when a host's TLS certificates end" },
    { "fanout",          C_CHANGE, 0, "run a command on many hosts: HOSTS -- COMMAND" },
    { "backup",          C_CHANGE, 2, "keep the configuration of hosts (or this one)" },
    { "log",             C_CHANGE, 3, "a timestamped line in today's note (and this ticket's)" },
    { "ticket",          C_CHANGE, 0, "a ticket's note (made if new) and its summary" },
    { "tickets",         C_SHOW,   0, "the open tickets (--all: closed ones too)" },
    { "snip",            C_COPY,   0, "a snippet, filled in, to the clipboard: NAME BLANK=TEXT" },
    { "sql",             C_CHANGE, 0, "a query on a database: HOST -- SELECT ... (--save: in its note)" },
    { "new",             C_CHANGE, 0, "a new note (no editor)" },
    { "daily",           C_CHANGE, 0, "today's note, made if need be (no editor)" },
    { "rename",          C_CHANGE, 0, "rename NOTE NEW, links follow" },
    { "move",            C_CHANGE, 0, "move NOTE FOLDER, links follow" },
    { "delete",          C_CHANGE, 0, "move NOTE to the trash" },
    { "restore",         C_CHANGE, 0, "bring NOTE back from the trash" },
    { "done",            C_CHANGE, 0, "tick the task on NOTE:LINE" },
    { "rename-property", C_CHANGE, 0, "rename a property in every note" },
    { "attach",          C_UI,     0, "FILE...: into the attachment folder, linked in this note (Tab completes)" },
    { "runbook",         C_UI,     0, "step through this note's code blocks, a run recorded" },
    { "capture",         C_UI,     0, "packets with tcpdump (on a host's note: there; here: this computer), kept in this note" },
    { "nmap",            C_UI,     0, "[PROFILE] TARGET... [-- NMAP ARGS]: a scan, kept whole, into each host's note" },
    { "ir",              C_UI,     0, "evidence from a machine that may be compromised (on a host's note: it; here), --sudo" },
    { "baseline",        C_UI,     0, "a host's state while it is good, to compare with later (on its note: it), --sudo" },
    { "drift",           C_UI,     0, "what changed on a host since its baseline (on its note: it); --last, --accept" },
    { "harden",          C_UI,     0, "is a host set up as it should be (on its note: it), what to fix and how; --sudo" },
    { "patches",         C_UI,     0, "the security updates a host waits for (on its note: it), or all of them; --sudo" },
    { "findings",        C_SHOW,   0, "what is wrong, the worst first ([HOST] --all --xlsx FILE)" },
    { "finding",         C_CHANGE, 0, "collect; new TITLE; report; on a finding's note: fixed, rate high, accept --why TEXT, at HOST" },
    { "cvss",            C_SHOW,   0, "VECTOR: its score, and what it says in words" },
    { "case",            C_CHANGE, 0, "add TEXT: a line in this incident case's timeline (--at WHEN, UTC)" },
    { "jobs",            C_SHOW,   0, "background scans: progress (log ID, stop ID, clear)" },
    { "ping",            C_UI,     0, "ping a host (on a host's note: it), the answer kept in this note" },
    { "trace",           C_UI,     0, "the route to a host (mtr, traceroute), kept in this note" },
    { "dns",             C_UI,     0, "NAME [TYPE] [@SERVER]: a DNS lookup (dig), kept in this note" },
    { "port",            C_UI,     0, "[HOST] PORT...: does each TCP port answer? kept in this note" },
    { "http",            C_UI,     0, "URL: status, redirects and timing (curl), kept in this note" },
    { "help",            C_UI,     0, "Help: examples by topic (:help tasks; ? too)" },
    { "q",               C_UI,     0, "quit (as q)" },
    { "quit",            C_UI,     0, "quit (as q)" },
};
#define NCMDS (sizeof CMDS / sizeof CMDS[0])

static const Cmd *find_cmd(const char *name)
{
    for (size_t i = 0; i < NCMDS; i++)
        if (!strcmp(CMDS[i].name, name))
            return &CMDS[i];
    return NULL;
}

/* The line's words: spaces split them, "double" or 'single' quotes group
 * them (a quote inside the other kind is kept). */
static void split_words(const char *s, StrVec *out)
{
    for (;;) {
        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s)
            return;
        Buf w = {0};
        buf_add(&w, "", 0);
        while (*s && *s != ' ' && *s != '\t') {
            if (*s == '"' || *s == '\'') {
                char q = *s++;
                const char *e = strchr(s, q);
                size_t n = e ? (size_t)(e - s) : strlen(s);
                buf_add(&w, s, n);
                s += n + (e ? 1 : 0);
            } else {
                buf_add(&w, s++, 1);
            }
        }
        sv_push(out, buf_take(&w));
    }
}

/* Runs cnotes with the terminal, as the editor runs: for tutorial, guide
 * and setup. What started this cnotes (a session beside it, the tmux home)
 * is not passed on: the new one is a cnotes of its own. */
static int run_with_screen(StrVec *argv)
{
    def_prog_mode();
    mouse_drags(0);
    endwin();
    sv_push(argv, NULL);
    pid_t pid = fork();
    if (pid == 0) {
        static const char *const drop[] = { "CNOTES_SSH_PANE", "CNOTES_SSH_NOTE",
            "CNOTES_SSH_HOST", "CNOTES_HOME", "CNOTES_START_NOTE", "CNOTES_TUTORIAL", NULL };
        for (const char *const *d = drop; *d; d++)
            unsetenv(*d);
        setenv("CNOTES_SETUP_RETURN", "1", 1);  /* setup: back here, not a second notes */
        execv(argv->items[0], argv->items);
        _exit(127);
    }
    argv->len--;
    int status = 0, rc = -1;
    if (pid > 0 && cn_waitpid(pid, &status) == pid && WIFEXITED(status))
        rc = WEXITSTATUS(status);
    reset_prog_mode();
    flushinp();
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);
    return rc;
}

/* What a command printed, into the box (MODE_HELP shows a->out). Escape
 * sequences and control characters are dropped. */
static void show_output(App *a, const char *title, const char *text)
{
    sv_free(&a->out);
    snprintf(a->outtitle, sizeof a->outtitle, "%s", title);
    const char *p = text ? text : "";
    size_t lines = 0;
    while (*p && lines < 5000) {
        size_t n = strcspn(p, "\n");
        char *line = xmalloc(n + 1);
        size_t k = 0;
        for (size_t i = 0; i < n; i++) {
            unsigned char c = (unsigned char)p[i];
            if (c == 0x1b) {                /* an escape sequence: skip it */
                if (i + 1 < n && p[i + 1] == '[') {
                    i += 2;
                    while (i < n && !((unsigned char)p[i] >= 0x40 && (unsigned char)p[i] <= 0x7e))
                        i++;
                }
                continue;
            }
            if (c == '\t') {
                line[k++] = ' ';
                continue;
            }
            if (c < 0x20 || c == 0x7f)
                continue;
            line[k++] = (char)c;
        }
        line[k] = '\0';
        sv_push(&a->out, line);
        lines++;
        p += n;
        if (*p == '\n')
            p++;
    }
    if (*p)
        sv_push(&a->out, xstrdup("(the rest was cut: run it in a terminal to see it all)"));
    if (a->out.len == 0)
        sv_push(&a->out, xstrdup("(nothing)"));
    sv_push(&a->out, NULL);                 /* (drawing wants the end marked) */
    a->out.len--;
    a->help_top = 0;
    a->mode = MODE_HELP;
}

/* :finding fixed, rate high, at web09... on a finding's note, no finding
 * named: this one. */
static void this_finding(App *a, StrVec *w)
{
    static const char *const S[] = { "fixed", "open", "accept", "false", "rate", "at", "merge", NULL };
    const Note *n = current(a);
    int sub = 0;
    if (!n || a->trashview || !fd_is(n) || w->len < 2)
        return;
    while (S[sub] && strcmp(S[sub], w->items[1]) != 0)
        sub++;
    if (!S[sub] || (!strcmp(S[sub], "merge") && w->len != 3))
        return;
    if (strcmp(S[sub], "merge") && w->len > 2) {
        long named = fd_number(w->items[2]) >= 0 ? 0 : vault_resolve(&a->vault, w->items[2]);
        if (fd_number(w->items[2]) >= 0 || (named >= 0 && fd_is(&a->vault.notes[named])))
            return;
    }
    sv_push(w, NULL);
    memmove(w->items + 3, w->items + 2, (w->len - 3) * sizeof *w->items);
    w->items[2] = xstrdup(n->rel);
}

/* :help, :q, or a command's name followed by its words. Returns 0 to quit. */
int run_colon(App *a, const char *line)
{
    StrVec w = {0};
    const char *raw = strstr(line, " -- ");
    if (raw && !strncmp(line + strspn(line, " "), "sql ", 4)) {
        char *head = xstrndup(line, (size_t)(raw - line));  /* :sql HOST -- the SQL as typed, */
        split_words(head, &w);                                /* its quotes kept */
        free(head);
        sv_push(&w, xstrdup("--"));
        sv_push(&w, xstrdup(raw + 4));
    } else {
        split_words(line, &w);
    }
    if (w.len == 0) {
        sv_free(&w);
        return 1;
    }
    const char *name = w.items[0];
    const Cmd *c = find_cmd(name);
    int keep = 1, dry = 0, copy = 0;
    for (size_t i = 1; i < w.len; i++) {
        dry |= !strcmp(w.items[i], "--dry-run");
        copy |= !strcmp(w.items[i], "--copy");
    }
    static Cmd shown;                       /* :ssh --dry-run and the like: what it runs */
    if (!c && dry && (!strcmp(name, "ssh") || !strcmp(name, "connect") ||
                      !strcmp(name, "sftp"))) {
        shown.name = name;
        shown.kind = C_SHOW;
        shown.note_arg = 2;
        shown.what = "";
        c = &shown;
    }
    static Cmd copied;                      /* --copy: the UI's clipboard, not the child's */
    if (c && copy && (!strcmp(c->name, "ticket") || !strcmp(c->name, "snip"))) {
        copied = *c;
        copied.kind = C_COPY;
        c = &copied;
        size_t k = 0;
        for (size_t i = 0; i < w.len; i++) {
            if (i && !strcmp(w.items[i], "--copy"))
                free(w.items[i]);
            else
                w.items[k++] = w.items[i];
        }
        w.len = k;
        name = w.items[0];
    }
    for (size_t i = 1; i + 1 < w.len; i++) {    /* --xlsx book.xlsx: kept in the vault */
        int file = !strcmp(w.items[i], "--xlsx") || !strcmp(w.items[i], "--html") || !strcmp(w.items[i], "--docx") ||
                   (!strcmp(w.items[i], "--template") && !strcmp(name, "inventory")) ||
                   (!strcmp(w.items[i], "--to") && !strcmp(name, "publish"));
        if (!file || w.items[i + 1][0] == '/' || w.items[i + 1][0] == '~')
            continue;
        Buf p = {0};
        buf_adds(&p, a->root);
        buf_adds(&p, "/");
        buf_adds(&p, w.items[i + 1]);
        free(w.items[i + 1]);
        w.items[i + 1] = buf_take(&p);
    }
    if (c && !strcmp(c->name, "finding"))
        this_finding(a, &w);
    if (!c && (!strcmp(name, "ssh") || !strcmp(name, "connect") || !strcmp(name, "sftp"))) {
        snprintf(a->msg, sizeof a->msg, "%s: in cnotes, S lists your sessions, C connects, "
                 "F opens sftp (:%s --dry-run HOST shows what it runs)", name, name);
    } else if (!c) {
        snprintf(a->msg, sizeof a->msg, "not a command: %.60s (: then Tab lists them)", name);
    } else if (c->kind == C_UI && !strcmp(c->name, "help")) {
        Buf topic = {0};                    /* :help tasks: that topic */
        buf_add(&topic, "", 0);
        for (size_t i = 1; i < w.len; i++) {
            if (i > 1)
                buf_adds(&topic, " ");
            buf_adds(&topic, w.items[i]);
        }
        help_open(a, topic.s);
        buf_free(&topic);
    } else if (c->kind == C_UI && !strcmp(c->name, "attach")) {
        a->mode = MODE_NORMAL;
        StrVec files = {0};                 /* ~/ is home; others: from where cnotes started */
        for (size_t i = 1; i < w.len; i++) {
            const char *f = w.items[i], *home = getenv("HOME");
            Buf p = {0};
            if (f[0] == '~' && (f[1] == '/' || !f[1]) && home) {
                buf_adds(&p, home);
                buf_adds(&p, f + 1);
            } else {
                buf_adds(&p, f);
            }
            sv_push(&files, buf_take(&p));
        }
        if (!files.len)
            snprintf(a->msg, sizeof a->msg, ":attach FILE... copies files into the attachment "
                     "folder and links them here (Tab completes; a picture: Ctrl-V or P)");
        else
            attach_files(a, &files);
        sv_free(&files);
    } else if (c->kind == C_UI && (!strcmp(c->name, "ir") || !strcmp(c->name, "baseline") ||
                                   !strcmp(c->name, "drift") || !strcmp(c->name, "harden") ||
                                   !strcmp(c->name, "patches"))) {
        StrVec rest = {0};
        for (size_t i = 1; i < w.len; i++)
            sv_push(&rest, xstrdup(w.items[i]));
        machine_here(a, c->name, &rest);
        sv_free(&rest);
    } else if (c->kind == C_UI && !strcmp(c->name, "nmap")) {
        StrVec rest = {0};
        for (size_t i = 1; i < w.len; i++)
            sv_push(&rest, xstrdup(w.items[i]));
        nmap_here(a, &rest);
        sv_free(&rest);
    } else if (c->kind == C_UI && (nettool_kind(c->name) >= 0 || !strcmp(c->name, "capture"))) {
        StrVec rest = {0};
        for (size_t i = 1; i < w.len; i++)
            sv_push(&rest, xstrdup(w.items[i]));
        if (!strcmp(c->name, "capture"))
            capture_here(a, &rest);
        else
            net_check(a, nettool_kind(c->name), &rest);
        sv_free(&rest);
    } else if (c->kind == C_UI && !strcmp(c->name, "runbook")) {
        a->mode = MODE_NORMAL;
        runbook_start(a);
    } else if (c->kind == C_UI) {
        a->mode = MODE_NORMAL;
        keep = key_normal(a, 'q');          /* (as q: the tmux home asks first) */
    } else {
        int kind = c->kind;                 /* :secret --check: what it says, in a box */
        for (size_t i = 1; i < w.len && !strcmp(c->name, "secret"); i++)
            if (!strcmp(w.items[i], "--check"))
                kind = C_SHOW;
        char *exe = cn_self_exe();
        StrVec argv = {0};
        sv_push(&argv, xstrdup(exe ? exe : "cnotes"));
        free(exe);
        if (kind != C_SCREEN || !strcmp(c->name, "secret")) {
            sv_push(&argv, xstrdup("--vault"));
            sv_push(&argv, xstrdup(a->root));
        }
        if (kind == C_SCREEN && !strcmp(c->name, "tutorial") && w.len == 2 &&
            strspn(w.items[1], "0123456789") == strlen(w.items[1])) {
            sv_push(&argv, xstrdup("tutorial"));
            sv_push(&argv, xstrdup("--lesson"));
            sv_push(&argv, xstrdup(w.items[1]));
        } else {
            for (size_t i = 0; i < w.len; i++)
                sv_push(&argv, xstrdup(w.items[i]));
        }
        const Note *n = current(a);
        const Session *se = a->sessview ? session_cur(a) : NULL;
        if (c->note_arg == 2 && w.len == 1 && (se || (n && a->ssh_host[0]))) {
            sv_push(&argv, xstrdup(se ? se->name : a->ssh_host));   /* the host on screen */
        } else if (c->note_arg == 1 && w.len == 1 && n) {
            sv_push(&argv, xstrdup("--"));
            sv_push(&argv, xstrdup(n->rel));
        } else if (c->note_arg == 5 && n && !a->trashview) {
            int named = 0, given = 0;       /* :print NOTE, :print --lines A-B: as typed */
            for (size_t i = 1; i < w.len; i++) {
                given |= !strcmp(w.items[i], "--lines") || !strcmp(w.items[i], "--list");
                if (w.items[i][0] != '-' && !(i > 1 && (!strcmp(w.items[i - 1], "--printer") ||
                                                       !strcmp(w.items[i - 1], "--copies") ||
                                                       !strcmp(w.items[i - 1], "--lines"))))
                    named = 1;
            }
            if (a->selecting && !given) {   /* the selected lines alone */
                size_t lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
                size_t hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor, fl = 0, fh = 0;
                for (size_t k = lo; k <= hi; k++) {
                    size_t l = file_line(a, k);
                    if (l && (!fl || l < fl))
                        fl = l;
                    if (l > fh)
                        fh = l;
                }
                if (fl) {
                    char r[48];
                    snprintf(r, sizeof r, "%zu-%zu", fl, fh);
                    sv_push(&argv, xstrdup("--lines"));
                    sv_push(&argv, xstrdup(r));
                }
                a->selecting = 0;
            }
            if (!named) {                   /* the note on screen */
                sv_push(&argv, xstrdup("--"));
                sv_push(&argv, xstrdup(n->rel));
            }
        } else if (c->note_arg == 4 && n) {   /* :change --close in a change's note */
            const char *cf = a->set->change_folder;
            size_t cl = strlen(cf);
            int closing = 0, positional = 0;
            for (size_t i = 1; i < w.len; i++) {
                closing |= !strcmp(w.items[i], "--close");
                positional |= w.items[i][0] != '-';
            }
            if (closing && !positional && cl && !strncmp(n->rel, cf, cl) && n->rel[cl] == '/' &&
                !strchr(n->rel + cl + 1, '/'))
                sv_push(&argv, xstrdup(n->title));
        } else if (c->note_arg == 3 && n) {   /* :log in a ticket's note: to that ticket */
            const char *tf = a->set->ticket_folder;
            size_t tl = strlen(tf);
            int given = 0;
            for (size_t i = 1; i < w.len; i++)
                given |= !strcmp(w.items[i], "--ticket");
            if (!given && tl && !strncmp(n->rel, tf, tl) && n->rel[tl] == '/' &&
                !strchr(n->rel + tl + 1, '/')) {
                sv_push(&argv, xstrdup("--ticket"));
                sv_push(&argv, xstrdup(n->rel + tl + 1));
            }
        }
        const Note *was = current(a);
        char *keep_rel = was ? xstrdup(was->rel) : NULL;
        if (kind == C_SCREEN) {
            int rc = run_with_screen(&argv);
            reload(a, keep_rel);
            if (!strcmp(c->name, "secret"))
                snprintf(a->msg, sizeof a->msg, rc == 0 ? "the password is on the clipboard "
                         "for 30 seconds" : "no password: :secret --check HOST says why");
            else if (!strcmp(c->name, "setup") && rc == 0)
                snprintf(a->msg, sizeof a->msg, "setup saved your settings: they apply "
                         "the next time cnotes starts");
            else if (rc != 0)
                snprintf(a->msg, sizeof a->msg, "cnotes %s stopped (%d)", c->name, rc);
            else
                snprintf(a->msg, sizeof a->msg, "back in your notes, from cnotes %s", c->name);
        } else {
            Buf out = {0};
            sv_push(&argv, NULL);
            int rc = hosts_run_all(argv.items, &out);
            argv.len--;
            char title[200];
            snprintf(title, sizeof title, ":%.150s", line);
            if (kind == C_COPY && rc == 0 && w.len > 1 && out.len) {
                const char *via = "";       /* a snippet: to the clipboard */
                int cr = copy_text(a, out.s, &via);
                size_t lines = 0;
                for (size_t i = 0; i < out.len; i++)
                    lines += out.s[i] == '\n';
                if (cr < 0)
                    snprintf(a->msg, sizeof a->msg, "copy failed: '%s' did not work",
                             a->set->clipboard);
                else
                    snprintf(a->msg, sizeof a->msg, "copied %s (%zu line%s) via %s%s%s",
                             w.items[1], lines, lines == 1 ? "" : "s", via,
                             cr > 0 ? "; if pasting gives nothing, " : "",
                             cr > 0 ? clip_hint() : "");
            } else if (kind == C_CHANGE) {
                reload(a, keep_rel);
                size_t len = out.s ? strcspn(out.s, "\n") : 0;
                if (out.s && out.s[len] == '\n' && out.s[len + 1] == '\0' && len < 300) {
                    char said[320];             /* one line: the status line says it */
                    snprintf(said, sizeof said, "%.*s", (int)len, out.s);
                    for (char *q = said; *q; q++)
                        if ((unsigned char)*q < 0x20 || *q == 0x7f)
                            *q = '?';
                    snprintf(a->msg, sizeof a->msg, "%s%s", rc == 0 ? "" : "failed: ", said);
                } else if (out.len) {
                    show_output(a, title, out.s);
                } else {
                    snprintf(a->msg, sizeof a->msg, rc == 0 ? "done" : "failed (%d)", rc);
                }
            } else {
                show_output(a, title, out.s);
            }
            buf_free(&out);
        }
        free(keep_rel);
        sv_free(&argv);
    }
    sv_free(&w);
    return keep;
}

/* :attach's last word, completed as a file's path: all of it when one
 * name fits, else what the names share, with the names shown. */
static int by_name(const void *x, const void *y)
{
    return strcmp(*(char *const *)x, *(char *const *)y);
}

static void path_complete(App *a, char *word)
{
    const char *home = getenv("HOME");
    char typed[1024];
    if (word[0] == '~' && word[1] == '/' && home)
        snprintf(typed, sizeof typed, "%.500s%.500s", home, word + 1);
    else
        snprintf(typed, sizeof typed, "%s", word);
    const char *slash = strrchr(typed, '/');
    char dir[1024];
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - typed) + 1 : 0, typed);
    const char *pre = slash ? slash + 1 : typed;
    DIR *d = opendir(dir[0] ? dir : ".");
    if (!d) {
        snprintf(a->tabhint, sizeof a->tabhint, "(no folder %.400s)", dir[0] ? dir : ".");
        return;
    }
    StrVec hits = {0};
    for (struct dirent *e; (e = readdir(d)) != NULL; )
        if (strncmp(e->d_name, pre, strlen(pre)) == 0 && (pre[0] == '.' || e->d_name[0] != '.'))
            sv_push(&hits, xstrdup(e->d_name));
    closedir(d);
    if (!hits.len) {
        snprintf(a->tabhint, sizeof a->tabhint, "(nothing called %.400s...)", pre);
        return;
    }
    qsort(hits.items, hits.len, sizeof *hits.items, by_name);
    size_t common = strlen(hits.items[0]);
    for (size_t i = 1; i < hits.len; i++) {
        size_t k = 0;
        while (k < common && hits.items[i][k] == hits.items[0][k])
            k++;
        common = k;
    }
    char done[1200];
    snprintf(done, sizeof done, "%.*s%.*s", (int)(pre - typed), typed, (int)common,
             hits.items[0]);
    struct stat st;
    int dir_done = hits.len == 1 && stat(done, &st) == 0 && S_ISDIR(st.st_mode);
    size_t at = (size_t)(word - a->input);
    int quoted = strchr(done, ' ') != NULL; /* a name with spaces: in quotes */
    const char *end = hits.len != 1 ? "" : dir_done ? "/" : quoted ? "\" " : " ";
    if (at + (size_t)quoted + strlen(done) + strlen(end) >= sizeof a->input) {
        snprintf(a->tabhint, sizeof a->tabhint, "(too long for this line: %.400s)", hits.items[0]);
        sv_free(&hits);                     /* (cut short it would be another file's name) */
        return;
    }
    Buf whole = {0};
    buf_adds(&whole, quoted ? "\"" : "");
    buf_adds(&whole, done);
    buf_adds(&whole, end);
    memcpy(a->input + at, whole.s ? whole.s : "", whole.len + 1);
    buf_free(&whole);
    a->iback = 0;
    for (size_t i = 0; hits.len > 1 && i < hits.len &&
                       strlen(a->tabhint) < sizeof a->tabhint - 60; i++) {
        size_t n = strlen(a->tabhint);
        snprintf(a->tabhint + n, sizeof a->tabhint - n, "%s%s", i ? "  " : "", hits.items[i]);
    }
    sv_free(&hits);
}

/* Tab at ":": the commands that start with what is typed (and with one,
 * the whole name). */
void colon_complete(App *a)
{
    const char *typed = a->input;
    while (*typed == ' ')
        typed++;
    a->tabhint[0] = '\0';
    if (!strncmp(typed, "attach ", 7)) {     /* :attach FILE: a path */
        char *word = strrchr(a->input, ' ') + 1;
        path_complete(a, word);
        return;
    }
    if (strchr(typed, ' ') || (*typed >= '0' && *typed <= '9')) {
        snprintf(a->tabhint, sizeof a->tabhint, "(nothing to complete)");
        return;
    }
    size_t tl = strlen(typed), found = 0, last = 0;
    for (size_t i = 0; i < NCMDS; i++)
        if (!strncmp(CMDS[i].name, typed, tl)) {
            size_t n = strlen(a->tabhint);
            snprintf(a->tabhint + n, sizeof a->tabhint - n, "%s%s", found ? "  " : "",
                     CMDS[i].name);
            found++;
            last = i;
        }
    if (!found) {
        snprintf(a->tabhint, sizeof a->tabhint, "(no command starts so; :20 goes to a line)");
    } else if (found == 1) {
        snprintf(a->input, sizeof a->input, "%s ", CMDS[last].name);
        a->iback = 0;
        snprintf(a->tabhint, sizeof a->tabhint, "%s", CMDS[last].what);
    }
}

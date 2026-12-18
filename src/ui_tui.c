/*
 * The terminal UI (ncurses): sets up the screen, loads the vault and runs
 * the loop that draws, waits for a key and hands it to the current mode.
 * The other ui_*.c files hold the rest; ui_app.h describes what they share.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui.h"
#include "ui_app.h"

#include <ctype.h>

#include <locale.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

/* Load the vault and everything the first screen shows. */
static int app_open(App *a, const char *root, const Settings *set)
{
    memset(a, 0, sizeof *a);
    a->stat_fd = -1;
    a->root = xstrdup(root);
    a->set = set;
    if (vault_load(&a->vault, root) != 0) {
        fprintf(stderr, "cnotes: cannot open vault '%s'\n", root);
        free(a->root);
        return -1;
    }
    links_add_date_links(&a->vault, set->daily_folder, set->daily_format);
    vault_exclude(&a->vault, set->exclude);
    vault_tags(&a->vault, &a->tagnames, &a->tagcounts);
    vault_props(&a->vault, &a->propnames, &a->propcounts, &a->propkinds);
    a->numbers = set->line_numbers == 1;
    a->numbers_chosen = set->line_numbers != -1;
    refilter(a);
    recompute(a);
    const char *pane = getenv("CNOTES_SSH_PANE"), *note = getenv("CNOTES_SSH_NOTE");
    const char *home0 = getenv("CNOTES_HOME");
    int sessions = 0;
    if (!(pane && *pane) && !(home0 && *home0))
        sessions = place_restore(a);        /* where you were last time */
    if (pane && *pane && note && *note) {   /* started by cnotes ssh */
        snprintf(a->ssh_pane, sizeof a->ssh_pane, "%s", pane);
        snprintf(a->ssh_note, sizeof a->ssh_note, "%s", note);
        const char *host = getenv("CNOTES_SSH_HOST");
        snprintf(a->ssh_host, sizeof a->ssh_host, "%s", host && *host ? host : note);
        long idx = vault_find_rel(&a->vault, note);
        if (idx >= 0) {
            select_note(a, (size_t)idx);
            scroll_rows(a, 1L << 30);       /* this visit, at the end */
        }
    }
    const char *home = getenv("CNOTES_HOME");   /* the home of a cnotes tmux session */
    if (home && *home && getenv("TMUX")) {
        snprintf(a->home, sizeof a->home, "%s", home);
        const char *start = getenv("CNOTES_START_NOTE");
        long idx = start && *start ? vault_find_rel(&a->vault, start) : -1;
        if (idx >= 0)
            select_note(a, (size_t)idx);    /* where the cnotes that made it was */
        unsetenv("CNOTES_HOME");            /* (not for what it starts) */
        snprintf(a->msg, sizeof a->msg, "home: your notes, in tmux. Connections open in "
                 "windows beside this one (Ctrl-b 1, 2...); q here closes them all");
        unsetenv("CNOTES_START_NOTE");
    }
    if (sessions) {                         /* Sessions was open: again, on that host */
        const Note *was = current(a);
        long wi = was ? (long)(was - a->vault.notes) : -1;
        key_normal(a, 'S');
        for (size_t i = 0; wi >= 0 && i < a->nsess; i++)
            if (a->sess[i].note == wi)
                a->sesssel = i;
        show_session(a);
    }
    tut_begin(a);                           /* cnotes tutorial, cnotes guide */
    char due[96];
    due_summary(a, due, sizeof due);
    if (a->vault.recovered)
        snprintf(a->msg, sizeof a->msg, "finished a change that was interrupted (%zu file%s)",
                 a->vault.recovered, a->vault.recovered == 1 ? "" : "s");
    else if (due[0])
        snprintf(a->msg, sizeof a->msg, "%s: press a to see them", due);
    return 0;
}

static void app_free(App *a)
{
    vault_free(&a->vault);
    iv_free(&a->view);
    iv_free(&a->viewhits);
    iv_free(&a->back);
    mentions_free(&a->ment);
    iv_free(&a->hits);
    buf_free(&a->disp);
    iv_free(&a->dmap);
    sv_free(&a->tabc);
    sv_free(&a->out);
    sv_free(&a->attach_ask);
    free(a->hw_put);
    status_stop(a);
    iv_free(&a->lnum);
    iv_free(&a->kept);
    sv_free(&a->undo_rel);
    sv_free(&a->undo_as);
    sv_free(&a->run);
    runbook_free(a);
    trash_free(&a->trash);
    buf_free(&a->trashtext);
    iv_free(&a->sw);
    sv_free(&a->tagnames);
    sv_free(&a->propnames);
    iv_free(&a->propcounts);
    iv_free(&a->propkinds);
    iv_free(&a->tagcounts);
    sv_free(&a->picks);
    tasks_free(&a->agenda);
    free(a->sess);
    sv_free(&a->hback);
    sv_free(&a->hfwd);
    sv_free(&a->urls);
    free(a->root);
}

/* What a signal handler needs to give the terminal back: the shell's
 * terminal modes, and the escape sequences that undo ours. */
static struct termios g_shell_tio;
static int g_have_shell_tio;
static char g_undo[160];
static size_t g_undo_len;

/* Ctrl-C (when the terminal is not ours), kill, a closed window, or a
 * crash: turn every mouse mode off (ncurses does not know about 1002),
 * leave the full-screen view, give the shell its modes, then die as the
 * signal would have. Only async-signal-safe calls. */
static void on_fatal(int sig)
{
    if (g_undo_len && write(1, g_undo, g_undo_len) < 0) {
        /* nothing to do: we are going anyway */
    }
    if (g_have_shell_tio)
        tcsetattr(0, TCSANOW, &g_shell_tio);
    signal(sig, SIG_DFL);
    raise(sig);
}

static void catch_fatal(void)
{
    const char *rmcup = tigetstr("rmcup"), *cnorm = tigetstr("cnorm");
    snprintf(g_undo, sizeof g_undo, "\033[?1002l\033[?1003l\033[?1000l\033[?1006l%s%s\r\n",
             rmcup && rmcup != (char *)-1 && strlen(rmcup) < 40 ? rmcup : "",
             cnorm && cnorm != (char *)-1 && strlen(cnorm) < 40 ? cnorm : "");
    g_undo_len = strlen(g_undo);
    static const int sigs[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT,
                                SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL };
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_fatal;
        sigemptyset(&sa.sa_mask);
        sigaction(sigs[i], &sa, NULL);
    }
}

/* Something else on this terminal (a program that outlived its turn,
 * say) put it back to line mode: then keys only arrive after Enter and
 * clicks are echoed. Take it back, and say if it was taken. */
static int reclaim_terminal(void)
{
    struct termios t;
    if (tcgetattr(0, &t) != 0 || !(t.c_lflag & (ICANON | ECHO)))
        return 0;
    reset_prog_mode();
    if (tcgetattr(0, &t) == 0 && (t.c_cc[VINTR] != _POSIX_VDISABLE || t.c_cc[VSUSP] != _POSIX_VDISABLE ||
                                   t.c_cc[VLNEXT] != _POSIX_VDISABLE)) {
        t.c_cc[VINTR] = _POSIX_VDISABLE;    /* (Ctrl-C, Ctrl-Z and Ctrl-V keys again) */
        t.c_cc[VSUSP] = _POSIX_VDISABLE;
        t.c_cc[VLNEXT] = _POSIX_VDISABLE;
        tcsetattr(0, TCSANOW, &t);
    }
    flushinp();                             /* (half-typed echoes: not keys) */
    clearok(stdscr, TRUE);
    mouse_drags(1);
    cn_log("the terminal was put back to line mode by something else: taken back");
    return 1;
}

/*
 * Ctrl-Z: give the shell back its terminal (its modes, no mouse reports,
 * no bracketed paste, the normal screen), stop as a job does; on fg, take
 * the terminal again as it was and draw everything. (Left to ncurses'
 * own handler, fg came back with Ctrl-C a signal again, which ended
 * cnotes, and without mouse drags or bracketed paste.)
 */
static void suspend(void)
{
    def_prog_mode();
    mouse_drags(0);
    endwin();
    cn_log("suspended (Ctrl-Z)");
    void (*was)(int) = signal(SIGTSTP, SIG_DFL);
    kill(0, SIGTSTP);                       /* (the whole job, as the shell expects) */
    signal(SIGTSTP, was);
    cn_log("resumed");
    reset_prog_mode();
    flushinp();
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);
}

/* ncurses: raw keys, Ctrl-C as a key, the mouse if asked for, colours. */
static void screen_start(const App *a)
{
    const Settings *set = a->set;
    g_have_shell_tio = tcgetattr(0, &g_shell_tio) == 0;
    initscr();
    cbreak();
    noecho();
    struct termios tio;                     /* Ctrl-C copies, so it is a key, not */
    if (tcgetattr(0, &tio) == 0) {          /* a signal (the editor still gets it) */
        tio.c_cc[VINTR] = _POSIX_VDISABLE;
        tio.c_cc[VSUSP] = _POSIX_VDISABLE;  /* Ctrl-Z too: suspend() does it, */
        tio.c_cc[VLNEXT] = _POSIX_VDISABLE; /* and gives the shell its terminal back; */
        tcsetattr(0, TCSANOW, &tio);        /* Ctrl-V pastes a picture */
    }
    keypad(stdscr, TRUE);
    set_escdelay(25);

    cn_log("cnotes %s: TERM=%s, %d colours, %dx%d, vault %s (%zu notes), mouse %s",
           "ui", getenv("TERM") ? getenv("TERM") : "(unset)", has_colors() ? COLORS : 0,
           COLS, LINES, a->root, a->vault.count, set->mouse ? "on" : "off");
    if (set->mouse) {                       /* clicks, drags (Shift: the terminal's) */
        mmask_t got = mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, NULL);
        cn_log("mouse: the terminal reports %#lx%s", (unsigned long)got,
               got ? "" : " (nothing: its terminfo has no mouse)");
        mouseinterval(0);
        g_mouse = 1;
        refresh();
        mouse_drags(1);
    } else {
        mouse_drags(1);                     /* (bracketed paste alone) */
    }
    define_key("\033[200~", KEY_PASTE_BEGIN);
    define_key("\033[201~", KEY_PASTE_END);
    const char *nc = getenv("NO_COLOR");    /* no-color.org: a choice in the */
    g_theme = set->theme_chosen ? set->theme  /* settings wins over it */
            : nc && *nc ? THEME_MONO : THEME_DEFAULT;
    if (!has_colors() && g_theme == THEME_DEFAULT)
        g_theme = THEME_MONO;               /* (say missing links in words) */
    if (has_colors() && g_theme != THEME_MONO) {
        int cb = g_theme == THEME_COLORBLIND;   /* no red against green */
        start_color();
        use_default_colors();
        init_pair(CP_LINK, COLOR_CYAN, -1);
        init_pair(CP_MISSING, cb ? COLOR_MAGENTA : COLOR_RED, -1);
        init_pair(CP_HEAD, COLOR_YELLOW, -1);
        init_pair(CP_CODE, cb ? COLOR_BLUE : COLOR_GREEN, -1);
        init_pair(CP_LIST, cb ? COLOR_WHITE : COLOR_MAGENTA, -1);
        init_pair(CP_HIT, COLOR_BLACK, COLOR_YELLOW);
        init_pair(CP_KEPT, COLOR_BLACK, COLOR_CYAN);
        g_hit_attr = COLOR_PAIR(CP_HIT) | A_BOLD;
        g_color = 1;
    }
}

/* ------------------------------------------------------------ key remaps */

typedef struct {
    int from, to;
} KeyMap;
static KeyMap g_keys[64];
static size_t g_nkeys;

/* A key's name in the settings: one character, ^X for Ctrl-X, or a name. */
static int key_code(const char *s)
{
    static const struct {
        const char *name;
        int code;
    } names[] = {
        { "space", ' ' }, { "tab", '\t' }, { "enter", '\n' }, { "esc", 27 },
        { "backspace", KEY_BACKSPACE }, { "delete", KEY_DC }, { "insert", KEY_IC },
        { "up", KEY_UP }, { "down", KEY_DOWN }, { "left", KEY_LEFT }, { "right", KEY_RIGHT },
        { "pgup", KEY_PPAGE }, { "pgdn", KEY_NPAGE }, { "home", KEY_HOME }, { "end", KEY_END },
        { "shift-tab", KEY_BTAB },
    };
    size_t n = strlen(s);
    if (n == 1 && (unsigned char)s[0] > 32 && (unsigned char)s[0] < 127)
        return s[0];
    if (n == 2 && s[0] == '^' && isalpha((unsigned char)s[1]))
        return CTRL(tolower((unsigned char)s[1]));
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (str_ieq(s, names[i].name))
            return names[i].code;
    if ((s[0] == 'f' || s[0] == 'F') && atoi(s + 1) >= 1 && atoi(s + 1) <= 12)
        return KEY_F(atoi(s + 1));
    return -1;
}

/* Reads the key = FROM TO settings; a name not understood is reported. */
static void load_keys(App *a)
{
    g_nkeys = 0;
    for (const char *p = a->set->keys; *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[128], from[64], to[64];
        snprintf(line, sizeof line, "%.*s", (int)(len < 127 ? len : 127), p);
        p += len + (e != NULL);
        if (sscanf(line, "%63s %63s", from, to) != 2)
            continue;
        int f = key_code(from), t = key_code(to);
        if (f < 0 || t < 0) {
            snprintf(a->msg, sizeof a->msg, "key = %s: '%s' is not a key name (see man cnotes)",
                     line, f < 0 ? from : to);
            continue;
        }
        if (g_nkeys < sizeof g_keys / sizeof g_keys[0])
            g_keys[g_nkeys++] = (KeyMap){ f, t };
    }
}

/* In normal mode, a remapped key means the key it was mapped to. */
static int remap(int ch)
{
    for (size_t i = 0; i < g_nkeys; i++)
        if (g_keys[i].from == ch)
            return g_keys[i].to;
    return ch;
}

/* Hand a key to the current mode. Returns 0 to quit. */
static int dispatch_key(App *a, int ch)
{
    switch (a->mode) {
    case MODE_HELP:   key_help(a, ch); break;
    case MODE_HELPWIN: key_helpwin(a, ch); break;
    case MODE_ATTACHASK: paste_answer(a, ch); break;
    case MODE_AGENDA: key_agenda(a, ch); break;
    case MODE_TASKDEL:
        a->mode = MODE_AGENDA;
        if (ch == 'y' || ch == 'Y')
            task_delete(a);
        else
            snprintf(a->msg, sizeof a->msg, "not deleted");
        break;
    case MODE_DELETE:
        a->mode = MODE_NORMAL;
        if ((ch == 'y' || ch == 'Y') && a->purging)
            purge_note(a);
        else if (ch == 'y' || ch == 'Y')
            do_delete(a);
        else
            snprintf(a->msg, sizeof a->msg, "not deleted");
        a->purging = 0;
        break;
    case MODE_RUNBOOK:
        runbook_key(a, ch);
        break;
    case MODE_RUN:
        if (a->run_writes[0] && ch == 'y') {    /* (SQL that changes data: Y) */
            snprintf(a->msg, sizeof a->msg, "it changes data (%s): Y (capital) sends it, any "
                     "other key cancels", a->run_writes);
            break;
        }
        a->mode = MODE_NORMAL;
        if (ch == 'y' || ch == 'Y')
            run_commands(a);
        else {
            sv_free(&a->run);
            snprintf(a->msg, sizeof a->msg, "not run");
        }
        break;
    case MODE_PICK:   key_pick(a, ch); break;
    case MODE_MENU:   key_menu(a, ch); break;
    case MODE_SWITCH: key_switch(a, ch); break;
    case MODE_NORMAL: return key_normal(a, ch);
    default:          key_prompt(a, ch); break;
    }
    return 1;
}

/* A paste (bracketed: the terminal marks it): into a prompt as text, a
 * line; anywhere else it is set aside, so pasted words do not run as keys
 * (a pasted "http://lb/" in the list would be h, t, t, p, :...). */
static void paste(App *a)
{
    char buf[4096];
    size_t n = 0;
    timeout(500);
    for (int ch; (ch = getch()) != ERR && ch != KEY_PASTE_END;)
        if (n < sizeof buf - 1 && ch >= 0 && ch < 256)
            buf[n++] = (char)ch;
    buf[n] = '\0';
    int prompt = a->mode == MODE_SEARCH || a->mode == MODE_NEW || a->mode == MODE_RENAME ||
                 a->mode == MODE_GOTO || a->mode == MODE_TASKIN;
    if (!prompt && a->mode == MODE_NORMAL && paste_ask(a, buf))
        return;                             /* files (copied or dropped): attach them? */
    if (!prompt) {
        snprintf(a->msg, sizeof a->msg, "a paste is not keys here: `:` or `/` first to paste "
                 "into a line (a picture: Ctrl-V or P)");
        return;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c == '\n' || c == '\r' || c == '\t')
            c = ' ';
        if (c < 32 || c == 127)
            continue;
        dispatch_key(a, c);
    }
}

int tui_run(const char *root, const Settings *set)
{
    setlocale(LC_ALL, "");

    App a;
    if (app_open(&a, root, set) != 0)
        return 1;
    screen_start(&a);
    load_keys(&a);
    catch_fatal();
    sync_bg_start(&a);                      /* sync = on: what changed elsewhere */

    for (int running = 1, dirty = 1; running; ) {
        int cy, cx;
        if (dirty) {                        /* idle wake-ups draw nothing */
            display_refit(&a);              /* (a resize, z or #: tables fit again) */
            draw(&a, &cy, &cx);
            tut_draw(&a, &cy, &cx);         /* (cnotes tutorial: its box) */
            if (cy >= 0) {
                curs_set(1);
                move(cy, cx);
            } else {
                curs_set(0);
            }
            refresh();
        }
        dirty = 1;

        timeout(a.ment_due ? 120 : 1000);    /* (1 s: see reclaim_terminal) */
        int ch = getch();
        if (ch == ERR && reclaim_terminal())
            continue;
        int watched = ch == ERR ? watch_session(&a) : 0;
        if (watched > 0)
            break;                          /* its session ended and was left */
        if (watched < 0)
            continue;                       /* (it ended just now: say so) */
        int fresh = status_tick(&a);        /* S: hosts up or down */
        if (ch == ERR && a.ment_due)
            ensure_mentions(&a);            /* the keys paused */
        else if (ch == ERR)
            dirty = fresh ||
                    (set->auto_reload && a.mode == MODE_NORMAL && !a.mdrag && check_disk(&a));
        if (ch == ERR && sync_bg_poll(&a))
            dirty = 1;                      /* (a sync finished: what it brought) */
        if (ch == ERR && check_self(&a))
            dirty = 1;                      /* (cnotes itself was reinstalled) */
        if (ch == ERR && tut_idle(&a))
            dirty = 1;                      /* (a step done in another window) */
        if (ch == KEY_RESIZE || ch == ERR)
            continue;
        if (ch == KEY_PASTE_BEGIN) {        /* a paste: text, never keys */
            paste(&a);
            continue;
        }
        if (ch == KEY_PASTE_END)
            continue;
        if (ch != KEY_MOUSE)                /* letters are not logged: they may be */
            cn_log("key %s", ch >= 32 && ch < 127 ? "(a letter)" : keyname(ch));   /* a search */
        if (ch == CTRL('z')) {
            suspend();
            continue;
        }
        if (ch == 3 && a.mode != MODE_NORMAL)
            ch = 27;                        /* Ctrl-C in a box or prompt: Esc */
        if (a.mode == MODE_NORMAL)
            ch = remap(ch);                 /* key = FROM TO (not while typing) */
        if (tut_key(&a, ch)) {              /* the tutorial's: Ctrl-T, Enter to go on */
            MEVENT gone[32];
            if (ch == KEY_MOUSE)
                mouse_reports(gone, 32);    /* (its menu has no mouse: not left waiting) */
            if (a.quit_now)
                break;                      /* (q, then y: leaving the tutorial) */
            continue;
        }
        tut_before(&a, ch);
        if (ch == KEY_MOUSE) {              /* each report waiting, in order */
            MEVENT evs[32];
            int n = mouse_reports(evs, 32);
            running = 1;
            for (int i = 0; i < n && running; i++) {
                mouse_set(&evs[i]);
                running = dispatch_key(&a, ch);
            }
            running = running && !a.quit_now;
        } else {
            running = dispatch_key(&a, ch) && !a.quit_now;
        }
        if (running)
            tut_after(&a, ch);
        if (a.mode != MODE_SEARCH && a.mode != MODE_NEW && a.mode != MODE_RENAME && a.mode != MODE_GOTO &&
            a.mode != MODE_SWITCH && a.mode != MODE_TASKIN)
            a.iback = 0;                    /* (the next prompt starts with it at the end) */
    }

    sync_at_exit(&a);                       /* sync = on: the last changes go */
    leaving_message(&a);                    /* (beside a session: what happened) */
    if (!a.ssh_pane[0])
        place_save(&a);                     /* (for next time) */
    mouse_drags(0);
    endwin();
    char home[sizeof a.home];
    snprintf(home, sizeof home, "%s", a.kill_home ? a.home : "");
    app_free(&a);
    tut_end();                              /* (a lesson's listeners) */
    if (home[0]) {                          /* its connections close with it */
        char target[80];
        snprintf(target, sizeof target, "=%s", home);
        fflush(stdout);
        execlp("tmux", "tmux", "kill-session", "-t", target, (char *)NULL);
    }
    return 0;
}

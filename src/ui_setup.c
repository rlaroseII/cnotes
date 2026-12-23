/*
 * First-time setup: a few screens, each with its answer already chosen
 * (Enter takes it, arrows change it, Left goes back, Esc keeps the defaults
 * for the rest), then a check of the programs the chosen features need,
 * with an offer to install the missing ones. It writes the user's config
 * file, changing only the settings it asks about.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"
#include "setup.h"
#include "ui.h"

#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { GO_NEXT, GO_BACK, GO_SKIP, GO_QUIT };

typedef struct {
    const char *label;
    char detail[300];
} Choice;

/* The screen's frame: a title, then `text` wrapped to the width. Returns
 * the first free row. */
static int frame(const char *title, const char *step, const char *text)
{
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    (void)rows;
    erase();
    attron(A_BOLD | A_REVERSE);
    mvprintw(0, 0, "%*s", cols, "");
    put(0, 1, cols - 2, title);
    if (step[0])
        put(0, cols - ulen(step) - 1, ulen(step), step);
    attroff(A_BOLD | A_REVERSE);
    int y = 2, w = cols - 4 < 76 ? cols - 4 : 76;
    for (const char *p = text; *p; ) {      /* wrap at spaces; \n breaks a line */
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (1) {
            size_t take, chars = 0;
            const char *q = p, *cut = NULL;
            while (q < p + len && (int)chars < w) {
                if (*q == ' ')
                    cut = q;
                q++;
                while (q < p + len && (*q & 0xC0) == 0x80)
                    q++;
                chars++;
            }
            if (q < p + len && cut)
                take = (size_t)(cut - p);
            else
                take = (size_t)(q - p);
            char line[400];
            snprintf(line, sizeof line, "%.*s", (int)take, p);
            put(y++, 2, w, line);
            p += take;
            len -= take;
            while (len && *p == ' ')
                p++, len--;
            if (!len)
                break;
        }
        if (!nl)
            break;
        p = nl + 1;
        if (!*p)
            break;
    }
    return y + 1;
}

static void footer(const char *keys)
{
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    attron(A_REVERSE);
    mvprintw(rows - 1, 0, "%*s", cols, "");
    put(rows - 1, 1, cols - 2, keys);
    attroff(A_REVERSE);
}

/* One question: its text and choices, `*sel` the chosen one (the default
 * on the way in). */
static int ask(const char *title, const char *step, const char *text, const Choice *c, int n,
               int *sel, int first)
{
    for (;;) {
        int y = frame(title, step, text), cols = getmaxx(stdscr);
        for (int i = 0; i < n; i++) {
            if (i == *sel)
                attron(A_REVERSE | A_BOLD);
            char line[400];
            snprintf(line, sizeof line, "%s %s", i == *sel ? ">" : " ", c[i].label);
            put(y, 4, cols - 8, line);
            if (i == *sel)
                attroff(A_REVERSE | A_BOLD);
            y++;
            if (c[i].detail[0]) {
                attron(A_DIM);
                put(y++, 8, cols - 12, c[i].detail);
                attroff(A_DIM);
            }
        }
        footer(first ? "\xE2\x86\x91\xE2\x86\x93 choose   Enter: this one   q: leave setup"
                     : "\xE2\x86\x91\xE2\x86\x93 choose   Enter: this one   \xE2\x86\x90 back   "
                       "Esc: keep the rest as they are");
        refresh();
        int ch = getch();
        switch (ch) {
        case KEY_UP: case 'k':
            *sel = (*sel + n - 1) % n;
            break;
        case KEY_DOWN: case 'j':
            *sel = (*sel + 1) % n;
            break;
        case '\n': case KEY_ENTER: case ' ':
            return GO_NEXT;
        case KEY_LEFT: case KEY_BACKSPACE: case 127: case 'h':
            if (!first)
                return GO_BACK;
            break;
        case 27:
            return first ? GO_QUIT : GO_SKIP;
        case 'q':
            if (first)
                return GO_QUIT;
            break;
        default:
            if (ch >= '1' && ch <= '9' && ch - '1' < n)
                *sel = ch - '1';
        }
    }
}

/* A line of text to type (a folder, say), starting from `buf`. */
static int type_in(const char *title, const char *step, const char *text, char *buf, size_t n)
{
    curs_set(1);
    for (;;) {
        int y = frame(title, step, text), cols = getmaxx(stdscr);
        attron(A_REVERSE);
        mvprintw(y, 4, "%-*s", cols - 8, "");
        put(y, 4, cols - 8, buf);
        attroff(A_REVERSE);
        footer("type, then Enter   Esc: back without it");
        move(y, 4 + ulen(buf));
        refresh();
        int ch = getch();
        size_t len = strlen(buf);
        if (ch == '\n' || ch == KEY_ENTER) {
            curs_set(0);
            return GO_NEXT;
        } else if (ch == 27) {
            curs_set(0);
            return GO_BACK;
        } else if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
            while (len && (buf[len - 1] & 0xC0) == 0x80)
                buf[--len] = '\0';
            if (len)
                buf[--len] = '\0';
        } else if (ch == 21) {              /* Ctrl-U */
            buf[0] = '\0';
        } else if (ch >= 0x20 && ch < 0x100 && ch != 0x7f && len + 1 < n) {
            buf[len] = (char)ch;
            buf[len + 1] = '\0';
        }
    }
}

/* ~/x for show. */
static void tilde(const char *path, char *out, size_t n)
{
    const char *home = getenv("HOME");
    size_t hl = home ? strlen(home) : 0;
    if (hl && !strncmp(path, home, hl) && (path[hl] == '/' || !path[hl]))
        snprintf(out, n, "~%s", path + hl);
    else
        snprintf(out, n, "%s", path);
}

/* ~/x typed: the real path. */
static void untilde(const char *in, char *out, size_t n)
{
    const char *home = getenv("HOME");
    if (in[0] == '~' && (in[1] == '/' || !in[1]) && home)
        snprintf(out, n, "%s%s", home, in + 1);
    else
        snprintf(out, n, "%s", in);
}

int setup_run_here(StrVec *argv, const char *back, int answers)
{
    def_prog_mode();
    endwin();
    printf("\n");
    for (size_t i = 0; i < argv->len; i++)
        printf("%s%s", i ? " " : "  $ ", argv->items[i]);
    printf("\n\n");
    fflush(stdout);
    sv_push(argv, NULL);
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv->items[0], argv->items);
        fprintf(stderr, "could not run %s: %s\n", argv->items[0], strerror(errno));
        _exit(127);
    }
    argv->len--;
    int status = 0, rc = -1;
    if (pid > 0 && cn_waitpid(pid, &status) == pid && WIFEXITED(status))
        rc = WEXITSTATUS(status);
    printf("\n%s Press Enter to go back to %s.", rc >= 0 && rc <= answers ? "Done." : "That did not work.",
           back);
    fflush(stdout);
    int ch;
    while ((ch = getchar()) != EOF && ch != '\n')
        ;
    reset_prog_mode();
    clearok(stdscr, TRUE);
    refresh();
    return rc;
}

/* The software step: what the chosen features still need, and the offer
 * to install it. */
static int software(const Settings *set, const char *step, const int *want)
{
    int pm = setup_pkg_manager(), root = geteuid() == 0;
    int can_sudo = root || pm == PM_BREW || setup_have_any("sudo");
    int sel = 0;
    for (;;) {
        Buf text = {0}, pkgs = {0};
        int missing = 0, unknown = 0;
        buf_adds(&text, "What the features you chose need, and whether it is here:\n\n");
        for (int f = 0; f < FEAT_COUNT; f++) {
            if (!want[f])
                continue;
            const SetupNeed *needs[4] = { NULL };
            size_t n = setup_needs(f, needs, 4);
            int ok = 1;
            Buf line = {0};
            for (size_t i = 0; i < n; i++) {
                if (setup_have_any(needs[i]->progs))
                    continue;
                ok = 0;
                const char *pkg = needs[i]->pkg[pm];
                char w[160];
                snprintf(w, sizeof w, "%.*s", (int)strcspn(needs[i]->progs, " "), needs[i]->progs);
                buf_adds(&line, line.len ? ", " : "");
                buf_adds(&line, w);
                if (pkg) {
                    if (!strstr(pkgs.s ? pkgs.s : "", pkg)) {
                        buf_adds(&pkgs, pkgs.len ? " " : "");
                        buf_adds(&pkgs, pkg);
                    }
                } else {
                    unknown = 1;
                }
            }
            char row[600];
            snprintf(row, sizeof row, "  %s  %s%s%s\n", ok ? "\xE2\x9C\x93" : "\xE2\x9C\x97",
                     setup_feature_name(f), ok ? "" : ": needs ", ok ? "" : line.s);
            buf_adds(&text, row);
            missing += !ok;
            buf_free(&line);
        }
        if (!missing)
            buf_adds(&text, "\nEverything is here.");
        StrVec cmd = {0};
        char shown[700] = "";
        if (missing && pkgs.len && setup_install_argv(pm, pkgs.s, root, &cmd) == 0) {
            Buf c = {0};
            for (size_t i = 0; i < cmd.len; i++) {
                buf_adds(&c, i ? " " : "");
                buf_adds(&c, cmd.items[i]);
            }
            snprintf(shown, sizeof shown, "%s", c.s);
            buf_free(&c);
            buf_adds(&text, "\nTo install what is missing:\n    ");
            buf_adds(&text, shown);
            if (!set->install_offers)
                buf_adds(&text, "\n\nThis computer's policy leaves installing to your "
                                "administrators: give them that command.");
            else if (!can_sudo)
                buf_adds(&text, "\n\nYou are not an administrator here (no sudo): ask "
                                "whoever looks after this computer to run it.");
        } else if (missing && pm == PM_NONE) {
            buf_adds(&text, "\nNo package manager found here: install them the way this "
                            "system does.");
        }
        if (unknown)
            buf_adds(&text, "\n(Some have no package known for this system; cnotes says "
                            "what is missing when you use them.)");
        int offer = missing && shown[0] && set->install_offers && can_sudo;
        Choice c[2];                        /* (Carry on first: Enter installs nothing) */
        int n = 0;
        c[n].label = missing ? "Carry on without them" : "Carry on";
        snprintf(c[n++].detail, sizeof c[0].detail, "%s", missing
                 ? "cnotes says what is missing when you use a feature; cnotes setup "
                   "--check looks again" : "");
        if (offer) {
            c[n].label = "Install them now";
            snprintf(c[n++].detail, sizeof c[0].detail, "runs the command above%s",
                     root || pm == PM_BREW ? "" : "; sudo asks for your password");
        }
        if (sel >= n)
            sel = 0;
        int go = ask("cnotes setup: software", step, text.s, c, n, &sel, 0);
        buf_free(&text);
        buf_free(&pkgs);
        if (go == GO_NEXT && offer && sel == 1) {
            setup_run_here(&cmd, "setup", 0);
            sv_free(&cmd);
            sel = 0;
            continue;                       /* look again */
        }
        sv_free(&cmd);
        return go;
    }
}

int setup_run(const Settings *set, int first, SetupResult *res)
{
    memset(res, 0, sizeof *res);
    setlocale(LC_ALL, "");
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    set_escdelay(25);
    curs_set(0);

    /* the answers, with their defaults */
    const char *home = getenv("HOME");
    char vault[1100] = "", editor[256] = "", daily[256], when[16], typed[1024] = "";
    int mouse = set->mouse, theme = set->theme, markdown = set->markdown_links;
    int want[FEAT_COUNT] = {0};
    snprintf(daily, sizeof daily, "%s", set->daily_folder[0] ? set->daily_folder : "daily");
    snprintf(when, sizeof when, "%02d:%02d", set->remind_at / 60, set->remind_at % 60);
    want[FEAT_CLIPBOARD] = want[FEAT_OPEN] = 1;
    char sshconf[1100];
    struct stat st;
    snprintf(sshconf, sizeof sshconf, "%s/.ssh/config", home ? home : "");
    want[FEAT_SESSIONS] = setup_have_any("ssh tmux") || (home && stat(sshconf, &st) == 0);

    StrVec vaults = {0}, editors = {0};
    if (set->vault[0] && stat(set->vault, &st) == 0)
        sv_push(&vaults, xstrdup(set->vault));  /* (the one in use: first, chosen) */
    setup_obsidian_vaults(&vaults);
    for (size_t i = 1; i < vaults.len; i++)     /* (once) */
        if (!strcmp(vaults.items[i], vaults.items[0])) {
            free(vaults.items[i]);
            vaults.items[i--] = vaults.items[--vaults.len];
        }
    char notes[1100];
    snprintf(notes, sizeof notes, "%s/Notes", home ? home : ".");
    char cwd[1024] = "";
    if (!getcwd(cwd, sizeof cwd))
        cwd[0] = '\0';
    if (set->editor[0])
        sv_push(&editors, xstrdup(set->editor));    /* (the one in use: first) */
    setup_editors(&editors);
    for (size_t i = 1; i < editors.len; i++)
        if (!strcmp(editors.items[i], editors.items[0])) {
            free(editors.items[i]);
            memmove(editors.items + i, editors.items + i + 1,
                    (editors.len - i - 1) * sizeof *editors.items);
            editors.len--;
            i--;
        }
    const char *envedit = getenv("VISUAL");
    if (!envedit || !*envedit)
        envedit = getenv("EDITOR");

    enum { S_WELCOME, S_VAULT, S_EDITOR, S_LOOK, S_DAILY, S_FEATURES, S_SOFTWARE, S_DONE };
    int step = first ? S_WELCOME : S_VAULT, sels[S_DONE + 1] = {0}, skip = 0;
    sels[S_VAULT] = -1;
    sels[S_LOOK] = 3;                       /* (lists of settings: the cursor on */
    sels[S_DAILY] = 2;                      /*  Next, so Enter keeps them) */
    sels[S_FEATURES] = FEAT_COUNT;
    char stepname[32];
    while (step <= S_DONE) {
        if (step > S_WELCOME && step < S_DONE)
            snprintf(stepname, sizeof stepname, "step %d of 6", step);
        else
            stepname[0] = '\0';
        int go = GO_NEXT;
        if (skip && step < S_SOFTWARE) {    /* Esc: the defaults from here */
            step++;
            continue;
        }
        switch (step) {
        case S_WELCOME: {
            Choice c[3] = { { "Set up cnotes", "a few questions, about two minutes" },
                            { "Not now", "ask again the next time cnotes starts" },
                            { "Never ask again", "cnotes setup runs it any time" } };
            go = ask("Welcome to cnotes", "",
                     "cnotes keeps your notes as plain Markdown files in a folder (a vault), "
                     "the same files Obsidian uses, and works in the terminal: reading, "
                     "writing, linking and finding notes, tasks and reminders, and SSH, serial "
                     "and remote desktop sessions with notes beside them.\n\n"
                     "Setup asks where your notes are, which editor to use and which features "
                     "you want, checks that the programs they need are installed, and can "
                     "install the missing ones. Each question has an answer chosen already: "
                     "Enter takes it.", c, 3, &sels[step], 1);
            if (go == GO_NEXT && sels[step] != 0) {
                res->skipped = 1;
                if (sels[step] == 2) {
                    char *m = setup_state_file("setup-skipped");
                    if (m) {
                        cn_mkdir_parents(m);
                        if (write_file_atomic(m, "skipped\n", 8) != 0) {
                            /* (asked again next time: no harm) */
                        }
                    }
                    free(m);
                }
                go = GO_QUIT;
            }
            break;
        }
        case S_VAULT: {
            Choice c[12];
            const char *paths[12];
            char *owned[8] = { NULL };
            int n = 0;
            for (size_t i = 0; i < vaults.len && n < 8; i++) {
                char t[600];
                tilde(vaults.items[i], t, sizeof t);
                c[n].label = owned[n] = xstrdup(t);
                snprintf(c[n].detail, sizeof c[n].detail, "%s", set->vault[0] && i == 0 &&
                         !strcmp(vaults.items[0], set->vault) ? "your vault now"
                         : "your Obsidian vault");
                paths[n++] = vaults.items[i];
            }
            char tn[600], tc[600];
            tilde(notes, tn, sizeof tn);
            int notes_there = stat(notes, &st) == 0;
            c[n].label = tn;
            snprintf(c[n].detail, sizeof c[n].detail, "%s", notes_there
                     ? "already there: use it" : "a new folder for your notes");
            paths[n++] = notes;
            if (cwd[0] && strcmp(cwd, notes) && (!home || strcmp(cwd, home))) {
                tilde(cwd, tc, sizeof tc);
                c[n].label = tc;
                snprintf(c[n].detail, sizeof c[n].detail, "the folder you started cnotes in");
                paths[n++] = cwd;
            }
            c[n].label = "Somewhere else...";
            snprintf(c[n].detail, sizeof c[n].detail, "type the folder");
            paths[n++] = NULL;
            if (sels[step] < 0 || sels[step] >= n)
                sels[step] = 0;
            go = ask("cnotes setup: your notes", stepname,
                     "Where should your notes live? A vault is just a folder of Markdown "
                     "files: cnotes and Obsidian can share one. Pick one, or make a new one.",
                     c, n, &sels[step], 0);
            for (int i = 0; i < 8; i++)
                free(owned[i]);
            if (go == GO_NEXT && !paths[sels[step]]) {
                if (!typed[0])
                    snprintf(typed, sizeof typed, "~/");
                if (type_in("cnotes setup: your notes", stepname,
                            "The folder for your notes (~ is your home folder; it is made if "
                            "it is not there):", typed, sizeof typed) != GO_NEXT || !typed[0])
                    continue;
                untilde(typed, vault, sizeof vault);
            } else if (go == GO_NEXT) {
                snprintf(vault, sizeof vault, "%s", paths[sels[step]]);
            }
            break;
        }
        case S_EDITOR: {
            Choice c[12];
            int n = 0;
            static const struct { const char *name, *what; } about[] = {
                { "nano", "the easiest: the keys are on screen (Ctrl-O saves, Ctrl-X leaves)" },
                { "micro", "easy, with the usual keys (Ctrl-S saves, Ctrl-Q leaves)" },
                { "vim", "powerful, with modes: i types, Esc then :wq saves and leaves" },
                { "nvim", "Neovim: Vim, modernised" },
                { "vi", "the classic: i types, Esc then :wq saves and leaves" },
                { "emacs", "powerful; Ctrl-X Ctrl-S saves, Ctrl-X Ctrl-C leaves" },
                { "hx", "Helix: modal, with help on screen" },
                { "kak", "Kakoune: modal" },
            };
            for (size_t i = 0; i < editors.len && n < 11; i++) {
                c[n].label = editors.items[i];
                c[n].detail[0] = '\0';
                for (size_t k = 0; k < sizeof about / sizeof *about; k++)
                    if (!strcmp(editors.items[i], about[k].name))
                        snprintf(c[n].detail, sizeof c[n].detail, "%s", about[k].what);
                if (i == 0 && set->editor[0])
                    snprintf(c[n].detail + strlen(c[n].detail),
                             sizeof c[n].detail - strlen(c[n].detail), "%s(your editor now)",
                             c[n].detail[0] ? " " : "");
                else if (envedit && !strcmp(editors.items[i], envedit))
                    snprintf(c[n].detail + strlen(c[n].detail),
                             sizeof c[n].detail - strlen(c[n].detail), "%s(your $EDITOR)",
                             c[n].detail[0] ? " " : "");
                n++;
            }
            if (!n) {
                c[n].label = "vi";
                snprintf(c[n++].detail, sizeof c[0].detail, "no editor found: install nano, "
                         "the easiest (sudo dnf install nano, or apt install nano)");
            }
            go = ask("cnotes setup: your editor", stepname,
                     "cnotes shows notes itself; to write them it opens your editor in the "
                     "terminal, and comes back when you save and leave it. Which one?",
                     c, n, &sels[step], 0);
            if (go == GO_NEXT)
                snprintf(editor, sizeof editor, "%s", c[sels[step]].label);
            break;
        }
        case S_LOOK: {
            static const char *const themes[] = { "default", "colorblind", "mono" };
            for (;;) {
                Choice c[4];
                c[0].label = mouse ? "Mouse: on" : "Mouse: off";
                snprintf(c[0].detail, sizeof c[0].detail, "%s", mouse
                         ? "click, scroll, drag to copy, right-click for a menu"
                         : "the terminal keeps the mouse (its own selection, its own menu)");
                char tl[64];
                snprintf(tl, sizeof tl, "Colours: %s", themes[theme]);
                c[1].label = tl;
                snprintf(c[1].detail, sizeof c[1].detail, "%s", theme == 0
                         ? "the usual colours" : theme == 1
                         ? "told apart without red and green" : "no colour: bold and underline");
                c[2].label = markdown ? "Links: Markdown, [Title](Title.md)"
                                      : "Links: wiki, [[Title]]";
                snprintf(c[2].detail, sizeof c[2].detail, "%s", markdown
                         ? "how cnotes writes links it makes (as Obsidian's \"use [[Wikilinks]]\" off)"
                         : "how cnotes writes links it makes (Obsidian's default); both are read");
                c[3].label = "Next";
                c[3].detail[0] = '\0';
                go = ask("cnotes setup: how it looks", stepname,
                         "These are set as most people like them. To change one, go up to it "
                         "and press Enter; Next (or Enter where it is) goes on.",
                         c, 4, &sels[step], 0);
                if (go != GO_NEXT || sels[step] == 3)
                    break;
                if (sels[step] == 0)
                    mouse = !mouse;
                else if (sels[step] == 1)
                    theme = (theme + 1) % 3;
                else
                    markdown = !markdown;
            }
            break;
        }
        case S_DAILY: {
            for (;;) {
                Choice c[3];
                char dl[400], wl[64];
                snprintf(dl, sizeof dl, "Daily notes folder: %s", daily);
                c[0].label = dl;
                snprintf(c[0].detail, sizeof c[0].detail, "d opens today's note, made in this "
                         "folder of the vault");
                snprintf(wl, sizeof wl, "Morning task summary: %s", when);
                c[1].label = wl;
                snprintf(c[1].detail, sizeof c[1].detail, "with desktop reminders on (the "
                         "guide's Tasks chapter), the day's tasks at this time");
                c[2].label = "Next";
                c[2].detail[0] = '\0';
                go = ask("cnotes setup: daily notes", stepname,
                         "To change one, go up to it and press Enter; Next goes on.",
                         c, 3, &sels[step], 0);
                if (go != GO_NEXT || sels[step] == 2)
                    break;
                if (sels[step] == 0) {
                    char t[256];
                    snprintf(t, sizeof t, "%s", daily);
                    if (type_in("cnotes setup: daily notes", stepname,
                                "The folder for daily notes, inside the vault:", t, sizeof t)
                        == GO_NEXT && t[0] && !strstr(t, "..") && t[0] != '/')
                        snprintf(daily, sizeof daily, "%s", t);
                } else {
                    char t[16];
                    snprintf(t, sizeof t, "%s", when);
                    if (type_in("cnotes setup: daily notes", stepname,
                                "The morning summary's time, as HH:MM (24 hours):", t, sizeof t)
                        == GO_NEXT && strlen(t) == 5 && t[2] == ':' &&
                        atoi(t) < 24 && atoi(t + 3) < 60)
                        snprintf(when, sizeof when, "%s", t);
                }
            }
            break;
        }
        case S_FEATURES: {
            for (;;) {
                Choice c[FEAT_COUNT + 1];
                char lab[FEAT_COUNT][120];
                for (int f = 0; f < FEAT_COUNT; f++) {
                    snprintf(lab[f], sizeof lab[f], "[%s] %s", want[f] ? "x" : " ",
                             setup_feature_name(f));
                    c[f].label = lab[f];
                    snprintf(c[f].detail, sizeof c[f].detail, "%s", setup_feature_why(f));
                }
                c[FEAT_COUNT].label = "Next";
                c[FEAT_COUNT].detail[0] = '\0';
                go = ask("cnotes setup: what you will use", stepname,
                         "Which of these will you use? Go up to one and press Enter to tick or "
                         "untick it; the next step checks that what they need is installed. "
                         "Notes, links, search, tags and tasks need nothing more.",
                         c, FEAT_COUNT + 1, &sels[step], 0);
                if (go != GO_NEXT || sels[step] == FEAT_COUNT)
                    break;
                want[sels[step]] = !want[sels[step]];
            }
            break;
        }
        case S_SOFTWARE:
            go = software(set, stepname, want);
            break;
        case S_DONE: {
            char tv[1100];
            tilde(vault[0] ? vault : notes, tv, sizeof tv);
            Buf text = {0};
            buf_adds(&text, "Your notes: ");
            buf_adds(&text, tv);
            buf_adds(&text, "\nEditor: ");
            buf_adds(&text, editor[0] ? editor : "(as before)");
            char cfg[1024] = "";
            settings_user_path(cfg, sizeof cfg);
            char tcfg[1100];
            tilde(cfg, tcfg, sizeof tcfg);
            buf_adds(&text, "\nSettings: ");
            buf_adds(&text, tcfg);
            buf_adds(&text, " (a text file: change it any time, or run cnotes setup again)\n\n"
                            "The tutorial teaches all of cnotes on practice notes of its own, "
                            "a lesson per chapter of the guide; skip any lesson, stop and come "
                            "back. When it is done, those practice notes are the whole guide, "
                            "to look things up in.");
            Choice c[2] = { { "Start the tutorial",
                              "the basics in 30 minutes; then the admin tools" },
                            { "Open my notes", "cnotes tutorial starts it any time" } };
            go = ask("cnotes setup: done", "", text.s, c, 2, &sels[step], 0);
            buf_free(&text);
            if (go == GO_NEXT)
                res->tutorial = sels[step] == 0;
            break;
        }
        }
        if (go == GO_QUIT) {
            res->quit = !res->skipped;
            break;
        }
        if (go == GO_BACK) {
            step = step > S_VAULT ? step - 1 : step;
            skip = 0;
            continue;
        }
        if (go == GO_SKIP) {
            skip = 1;
            if (!vault[0])
                snprintf(vault, sizeof vault, "%s", vaults.len ? vaults.items[0] : notes);
            if (!editor[0] && editors.len)
                snprintf(editor, sizeof editor, "%s", editors.items[0]);
            step = S_SOFTWARE;
            continue;
        }
        if (step == S_VAULT && !vault[0])
            continue;
        if (step == S_SOFTWARE) {           /* answers in: write them */
            if (!vault[0])
                snprintf(vault, sizeof vault, "%s", vaults.len ? vaults.items[0] : notes);
            if (!editor[0] && editors.len)
                snprintf(editor, sizeof editor, "%s", editors.items[0]);
            char err[300] = "";
            if (setup_save(vault, editor, mouse, theme, markdown, daily, when, err,
                           sizeof err) != 0) {
                Choice c[1] = { { "Back", "" } };
                int s0 = 0;
                ask("cnotes setup: could not save", "", err, c, 1, &s0, 0);
                step = S_VAULT;
                continue;
            }
            snprintf(res->vault, sizeof res->vault, "%.1023s", vault);
        }
        step++;
    }
    endwin();
    sv_free(&vaults);
    sv_free(&editors);
    return res->quit || res->skipped ? 1 : 0;
}

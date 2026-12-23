/*
 * The tutorial (cnotes tutorial): lessons in a practice vault, one step at
 * a time, in a box under the screen. Each step says what to press and
 * moves on by itself once it sees that done: some by the key itself
 * (checked before the key is handled, since a few, like $ and C, may hand
 * the terminal to tmux and never come back), the rest by what the screen
 * shows after it. Steps with nothing to do wait for Enter. Ctrl-T opens
 * the lesson menu. Where you are is kept (tutorial.c), so leaving and
 * coming back, or a new cnotes inside tmux, picks up at the same step.
 */
#define _XOPEN_SOURCE 700
#include "ui.h"
#include "ui_app.h"
#include "setup.h"
#include "tutorial.h"
#include "hosts.h"
#include "course.h"
#include "sync.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

typedef int (*Done)(const App *a, int ch);

typedef struct {
    const char *say;        /* what to do */
    Done done;              /* NULL: Enter goes on */
    int before;             /* done is asked before the key is handled (1); after it (0);
                               or after it and every second too (2: what changes on disk,
                               or in another window) */
    const char *mark;       /* the list item it is about (a ▶ on it), or NULL */
    int pane;               /* the pane it is about, 1 + FOCUS_*, or 0 */
    const char *keys;       /* the keys that belong to it (NULL: any) */
} Step;

typedef struct {
    const char *title;
    const char *chapter;    /* the guide's note for it */
    const char *needs;      /* a program the lesson needs ("tmux"), or NULL */
    const char *const *reset;  /* notes put back as they were when it starts */
    int guide;              /* the Guide's notes in the list too */
    const char *learn;      /* what it practises, for its cards */
    const char *section;    /* a section starts with it: its name */
    int env;                /* ENV_*: what runs on this computer for it */
    void (*prep)(App *a);   /* notes it needs, made if they are not there */
    const Step *steps;
    int nsteps;
} Lesson;

enum { ENV_NONE, ENV_SCAN, ENV_TLS };
#define SCAN_PORT 5905                      /* the practice listener (VNC's range) */
#define TLS_PORT 47443                      /* the practice TLS server */

/* --- what the steps look for --------------------------------------------- */

static int is_key(int ch, const char *keys)
{
    return ch > 0 && ch < 128 && strchr(keys, ch) != NULL;
}

static int on_note(const App *a, const char *rel)
{
    const Note *n = current(a);
    size_t len = strlen(rel) - 3;           /* (rel: "Groceries.md"; a note's: "Groceries") */
    return n && !a->trashview && strlen(n->rel) == len && !strncmp(n->rel, rel, len);
}

static int has_file(const App *a, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, a->root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    struct stat st;
    int ok = stat(b.s, &st) == 0;
    buf_free(&b);
    return ok;
}

static int file_has(const App *a, const char *rel, const char *text)
{
    Buf b = {0};
    buf_adds(&b, a->root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    char *s = read_file(b.s);
    int ok = s && strstr(s, text);
    free(s);
    buf_free(&b);
    return ok;
}

static int normal(const App *a)
{
    return a->mode == MODE_NORMAL;
}

static int in_list(const App *a)
{
    return normal(a) && a->focus == FOCUS_LIST && !a->zoom;
}

/* a note in the vault has this text (the vault as cnotes last loaded it) */
static int vault_has(const App *a, const char *text)
{
    for (size_t i = 0; i < a->vault.count; i++)
        if (a->vault.notes[i].text && strstr(a->vault.notes[i].text, text))
            return 1;
    return 0;
}

/* a note outside the guide's chapters has this text */
static int notes_have(const App *a, const char *text)
{
    for (size_t i = 0; i < a->vault.count; i++)
        if (strncmp(a->vault.notes[i].rel, "Guide/", 6) && a->vault.notes[i].text &&
            strstr(a->vault.notes[i].text, text))
            return 1;
    return 0;
}

#define KEY_STEP(name, cond)                                        \
    static int name(const App *a, int ch) { (void)a; (void)ch; return cond; }

/* 1. Moving around */
KEY_STEP(k_down,     in_list(a) && (is_key(ch, "j") || ch == KEY_DOWN))
KEY_STEP(k_up,       in_list(a) && (is_key(ch, "k") || ch == KEY_UP))
KEY_STEP(k_end,      in_list(a) && (is_key(ch, "G") || ch == KEY_END))
KEY_STEP(k_home,     in_list(a) && (is_key(ch, "g") || ch == KEY_HOME))
KEY_STEP(f_preview,  normal(a) && a->focus == FOCUS_PREVIEW)
KEY_STEP(f_list,     normal(a) && a->focus == FOCUS_LIST && !a->zoom)
KEY_STEP(m_help,     a->mode == MODE_HELPWIN)
KEY_STEP(m_normal,   normal(a))

/* 2. Reading a note */
KEY_STEP(in_reading, normal(a) && a->focus == FOCUS_PREVIEW &&
                     on_note(a, "Reading practice.md"))
KEY_STEP(r_down,     a->focus == FOCUS_PREVIEW && (is_key(ch, "j") || ch == KEY_DOWN))
KEY_STEP(r_select,   a->selecting && a->cur >= a->sel_anchor + 2)
KEY_STEP(r_copy,     a->focus == FOCUS_PREVIEW && a->selecting && is_key(ch, "y"))
KEY_STEP(r_zoom,     a->zoom)
KEY_STEP(r_unzoom,   !a->zoom && normal(a))

/* 3. Your first note */
KEY_STEP(n_made,     normal(a) && has_file(a, "My first note.md"))
KEY_STEP(n_edit,     normal(a) && is_key(ch, "e") && on_note(a, "My first note.md"))
KEY_STEP(n_renamed,  normal(a) && has_file(a, "My notes.md") && !has_file(a, "My first note.md"))
KEY_STEP(n_deleted,  normal(a) && !has_file(a, "My notes.md"))
KEY_STEP(n_back,     normal(a) && has_file(a, "My notes.md"))

/* 4. Links */
KEY_STEP(l_on,       normal(a) && on_note(a, "Links practice.md"))
KEY_STEP(l_pane,     normal(a) && a->focus == FOCUS_LINKS)
KEY_STEP(l_follow,   normal(a) && on_note(a, "Groceries.md"))
KEY_STEP(l_back,     normal(a) && on_note(a, "Links practice.md"))
KEY_STEP(l_backs,    normal(a) && a->focus == FOCUS_BACK && on_note(a, "Groceries.md"))
KEY_STEP(l_copy,     normal(a) && is_key(ch, "Y"))

/* 5. Finding things */
KEY_STEP(s_soup,     normal(a) && on_note(a, "Recipes/Soup.md"))
KEY_STEP(s_garlic,   normal(a) && str_istr(a->query, "garlic") != NULL)
KEY_STEP(s_clear,    normal(a) && !a->query[0])
KEY_STEP(s_tag,      normal(a) && str_istr(a->query, "#recipe") != NULL)
KEY_STEP(s_tags,     normal(a) && a->tagview)
KEY_STEP(s_untags,   normal(a) && !a->tagview)

/* 6. Tags and properties */
KEY_STEP(p_groc,     normal(a) && on_note(a, "Groceries.md"))
KEY_STEP(p_props,    normal(a) && a->propview)
KEY_STEP(p_unprops,  normal(a) && !a->propview)
KEY_STEP(p_errands,  normal(a) && str_istr(a->query, "#errands") != NULL)

/* 7. A web of notes */
#define KB "Kitchen and bedroom/"
KEY_STEP(w_kitchen,  normal(a) && on_note(a, KB "Kitchen remodel.md"))
KEY_STEP(w_paint,    normal(a) && on_note(a, KB "Paint.md"))
KEY_STEP(w_pbacks,   normal(a) && a->focus == FOCUS_BACK && on_note(a, KB "Paint.md"))
KEY_STEP(w_marta,    normal(a) && on_note(a, KB "Marta.md"))
KEY_STEP(w_linked,   file_has(a, KB "Bedroom refresh.md", "[[Marta]]"))
KEY_STEP(w_tile,     normal(a) && (has_file(a, "Tile shop.md") || has_file(a, KB "Tile shop.md")))

/* 8. Tags and searches together */
KEY_STEP(g_proj,     normal(a) && str_istr(a->query, "#project") != NULL)
KEY_STEP(g_active,   normal(a) && str_istr(a->query, "[status:active]") != NULL)
KEY_STEP(g_todo,     normal(a) && str_istr(a->query, "task-todo:") != NULL &&
                     str_istr(a->query, "#project") != NULL)

/* 7. Daily notes */
KEY_STEP(d_daily,    normal(a) && is_key(ch, "d"))

/* 8. Tasks */
KEY_STEP(t_agenda,   a->mode == MODE_AGENDA)
KEY_STEP(t_ticked,   file_has(a, "Groceries.md", "- [x] garlic"))
KEY_STEP(t_routine,  normal(a) && notes_have(a, "[remind:: 22:30] [repeat:: every day]"))
KEY_STEP(t_added,    a->mode == MODE_AGENDA && vault_has(a, "- [ ] Call the plumber [due:: "))

/* 9. Templates */
KEY_STEP(tp_pick,    a->mode == MODE_PICK)
KEY_STEP(tp_made,    normal(a) && has_file(a, "Today's plan.md"))

/* 10. Folders and the trash */
KEY_STEP(f_made,     normal(a) && has_file(a, "Inbox/Idea.md"))
KEY_STEP(f_gone,     normal(a) && !has_file(a, "Inbox/Idea.md"))
KEY_STEP(f_trash,    normal(a) && a->trashview)
KEY_STEP(f_restored, normal(a) && has_file(a, "Inbox/Idea.md"))
KEY_STEP(f_untrash,  normal(a) && !a->trashview)

/* 11. Settings */
KEY_STEP(c_numbers,  normal(a) && is_key(ch, "#"))

/* 12. A terminal beside your notes */
KEY_STEP(x_shell,    normal(a) && is_key(ch, "$"))

/* 13. Scripts and Obsidian */
KEY_STEP(o_output,   a->mode == MODE_HELP && a->out.len > 0)
KEY_STEP(o_cheat,    normal(a) && on_note(a, "Guide/17 Cheat sheet.md"))

/* 14. Sessions */
KEY_STEP(h_sess,     normal(a) && a->sessview)
static int h_made(const App *a, int ch)
{
    (void)ch;
    for (size_t i = 0; normal(a) && a->sessview && i < a->nsess; i++)
        if (!strcmp(a->sess[i].name, "practice"))
            return 1;
    return 0;
}
KEY_STEP(h_connect,  normal(a) && a->sessview && is_key(ch, "C\n") &&
                     a->sesssel < a->nsess && !strcmp(a->sess[a->sesssel].name, "practice"))

/* 15. The guide is yours */
KEY_STEP(g_start,    normal(a) && on_note(a, "Start here.md"))

/* the admin sections */
static int out_has(const App *a, const char *what)
{
    if (a->mode != MODE_HELP)
        return 0;
    for (size_t i = 0; i < a->out.len; i++)
        if (a->out.items[i] && strstr(a->out.items[i], what))
            return 1;
    return 0;
}

KEY_STEP(s_mail,     normal(a) && has_file(a, "hosts/mail01.md"))
KEY_STEP(s_switch,   normal(a) && has_file(a, "hosts/switch1.md"))
KEY_STEP(s_tty,      normal(a) && has_file(a, "hosts/ttyUSB0.md"))
KEY_STEP(s_desk,     normal(a) && has_file(a, "hosts/desk01.md") &&
                     has_file(a, "hosts/kiosk01.md"))
KEY_STEP(x_captured, file_has(a, "hosts/practice.md", "load average"))
KEY_STEP(c_in_runbook, normal(a) && a->focus == FOCUS_PREVIEW &&
                     on_note(a, "Practice runbook.md"))
KEY_STEP(c_box,      a->mode == MODE_RUN)
KEY_STEP(c_ran,      file_has(a, "Practice runbook.md", "on this computer (exit 0)"))
KEY_STEP(c_stopped,  file_has(a, "Practice runbook.md", "on this computer (stopped)"))
KEY_STEP(b_on,       a->mode == MODE_RUNBOOK)
KEY_STEP(b_ran1,     a->mode == MODE_RUNBOOK && a->rb_at >= 1 && a->rb_done >= 1)
KEY_STEP(b_skipped,  a->mode == MODE_RUNBOOK && a->rb_skipped >= 1)
KEY_STEP(b_done,     normal(a) && file_has(a, "Practice runbook.md", "## Run "))
KEY_STEP(f_imported, has_file(a, "hosts/lab/r1.md"))
KEY_STEP(o_ran,      out_has(a, "ran cleanly"))
KEY_STEP(o_first,    out_has(a, "first backup"))
KEY_STEP(o_changed,  out_has(a, "changed:"))
KEY_STEP(o_ntp,      out_has(a, "ntp server"))
KEY_STEP(o_kept,     out_has(a, "the first"))
KEY_STEP(o_disk,     out_has(a, "disk changed"))
KEY_STEP(o_vda,      out_has(a, "/dev/vda1"))
KEY_STEP(o_split,    out_has(a, "4 subnets"))
KEY_STEP(o_vnc,      out_has(a, "vnc 5905"))
KEY_STEP(f_found,    has_file(a, "hosts/found/127.0.0.1.md"))
KEY_STEP(o_soon,     out_has(a, "soon"))
KEY_STEP(w_logged,   strstr(a->msg, "logged in") != NULL)
KEY_STEP(o_ticket,   out_has(a, "Ticket 4521"))
KEY_STEP(w_on_ticket, normal(a) && on_note(a, "tickets/4521.md"))
KEY_STEP(w_ticket_logged, strstr(a->msg, "logged in tickets/4521") != NULL)
KEY_STEP(w_copied,   strstr(a->msg, "copied") != NULL)
KEY_STEP(w_closed,   file_has(a, "tickets/4521.md", "status: closed"))
KEY_STEP(o_closed,   out_has(a, "closed"))
KEY_STEP(o_snips,    out_has(a, "Password reset"))

/* spreadsheets */
KEY_STEP(x_lab,      has_file(a, "lab.xlsx") && out_has(a, "wrote"))
KEY_STEP(x_blank,    has_file(a, "blank.xlsx") && out_has(a, "How to fill this in"))
KEY_STEP(x_tasks,    has_file(a, "tasks.xlsx") && out_has(a, "wrote"))
KEY_STEP(o_would,    out_has(a, "would update hosts/lab/r2"))
KEY_STEP(f_replaced, file_has(a, "hosts/lab/r2.md", "ISR 4451") &&
                     has_file(a, "hosts/lab/core-sw1.md"))
KEY_STEP(o_folder,   out_has(a, "web01") && out_has(a, "notes"))
KEY_STEP(w_on_vlan,  normal(a) && on_note(a, "VLAN plan.md"))
KEY_STEP(o_vlans,    out_has(a, "management"))
KEY_STEP(x_vlans,    has_file(a, "vlans.xlsx") && out_has(a, "Switch ports"))
KEY_STEP(x_report,   has_file(a, "report.xlsx") && out_has(a, "Summary"))
KEY_STEP(o_timesheet, out_has(a, "log line"))

/* databases */
KEY_STEP(d_on_shop,  normal(a) && on_note(a, "hosts/shop-db.md"))
KEY_STEP(d_rows,     out_has(a, "Ann Lee"))
KEY_STEP(d_saved,    file_has(a, "hosts/shop-db.md", "| status |"))
KEY_STEP(d_refused,  strstr(a->msg, "read-only") != NULL || out_has(a, "read-only"))
KEY_STEP(d_tables,   has_file(a, "databases/shop-db/orders.md"))
KEY_STEP(d_on_cust,  normal(a) && on_note(a, "databases/shop-db/customers.md"))
KEY_STEP(d_backs,    normal(a) && a->focus == FOCUS_BACK &&
                     on_note(a, "databases/shop-db/customers.md"))
KEY_STEP(d_altered,  strstr(a->msg, "0 rows") != NULL || out_has(a, "0 rows"))
KEY_STEP(d_changed,  out_has(a, "schema changed"))
KEY_STEP(d_phone,    out_has(a, "phone"))
KEY_STEP(d_reimport, file_has(a, "databases/shop-db/customers.md", "| phone |"))

/* --- the lessons --------------------------------------------------------- */

/* What each step says. `key` marks what to press or type: drawn
 * highlighted, without the backticks. Then: the check, whether it is
 * made before the key is handled, the list item the step is about (it
 * gets a ▶), the pane (lit), and the keys that belong to the step (any
 * other says so; NULL: the step takes typing, so none is wrong). */
#define PL (1 + FOCUS_LIST)
#define PP (1 + FOCUS_PREVIEW)
#define PB (1 + FOCUS_BACK)
#define PK (1 + FOCUS_LINKS)
#define MOVE "j k \xE2\x86\x93 \xE2\x86\x91 g G"

static const Step L1[] = {
    { "This box is your guide. Each step explains one thing, tells you exactly what to "
      "press, and lights up where to look: the pane gets a \xE2\x96\xB6 and the key is lit "
      "in the bar at the bottom. Once you have done it, the step is ticked and the next "
      "one comes by itself. Stuck? `Ctrl-T` opens the lesson menu, to go on, skip, start "
      "again or leave. This lesson: moving around the screen.",
      NULL, 0, NULL, 0, NULL },
    { "The left pane is the notes list: every note in the vault, one per line. The "
      "highlighted line is the bar; whatever note it is on shows on the right. Press `j` "
      "(or `\xE2\x86\x93`) to move the bar down one note, and watch the preview change.", k_down, 1,
      NULL, PL, "j \xE2\x86\x93" },
    { "`k` (or `\xE2\x86\x91`) moves the bar up one note. These are Vim's keys, so your "
      "hand never leaves the home row; the arrows work just as well. Press `k`.",
      k_up, 1, NULL, PL, "k \xE2\x86\x91" },
    { "In a long list, stepping one note at a time is slow. `G` jumps the bar straight to "
      "the last note. Press `G`.", k_end, 1, NULL, PL, "G End" },
    { "And `g` jumps back to the first note (`Home` and `End` do the same). Press `g`.",
      k_home, 1, NULL, PL, "g Home" },
    { "The screen is split into panes: the list on the left, the preview on the right, and "
      "Backlinks and Links at the bottom right. The keys act on the pane that has the bar, "
      "the one whose title is lit. `Tab` moves the bar to the next pane. Press `Tab` to "
      "move into the preview.", f_preview, 0, NULL, PP, "Tab" },
    { "`Shift-Tab` moves through the panes the other way. Press `Shift-Tab` to bring the "
      "bar back to the notes list.", f_list, 0,
      NULL, PL, "Shift-Tab Tab" },
    { "You do not have to remember every key: `?` opens Help, a topic for each thing cnotes "
      "does, with examples you can use as they are. Press `?`.", m_help, 0, NULL, 0, "?" },
    { "Help looks the same wherever you press `?`: the topics on the left, the examples of "
      "the one under the bar on the right (Keys, the first time). `j` and `k` move, `Tab` "
      "goes into the examples, `/` finds one, and `Enter` uses it. Have a look, then press "
      "`q` to close it.", m_normal, 0, NULL, 0, "q Esc" },
};

static const Step L2[] = {
    { "Most of the time you only want to read a note, or copy a few lines out of it into a "
      "ticket, a chat or a terminal. You can do that without opening an editor: go into "
      "the note, move a cursor line through it, select lines and copy them. This lesson "
      "shows how.", NULL, 0, NULL, 0, NULL },
    { "First, the note. Move the bar to Reading practice in the list (`j` and `k`; it has "
      "a \xE2\x96\xB6), then press `\xE2\x86\x92` (or `l`) to go into it. The bar moves "
      "into the preview, onto the note's first line.", in_reading, 0, "Reading practice",
      PL, MOVE " o \xE2\x86\x92 l" },
    { "You are inside the note now. `\xE2\x86\x93` and `\xE2\x86\x91` (or `j` and `k`) "
      "move the cursor line through its text, one line at a time. Press `\xE2\x86\x93`.",
      r_down, 1, NULL, PP, "\xE2\x86\x93 j" },
    { "To copy, first select. `v` starts a selection at the cursor line; then each "
      "`\xE2\x86\x93` stretches it one line further, and the selected lines are lit. Press "
      "`v`, then `\xE2\x86\x93` twice.", r_select, 0, NULL, PP,
      "v \xE2\x86\x93 j" },
    { "`y` copies the selected lines to the clipboard (when this computer has one: "
      "wl-clipboard on Wayland, xclip on X11), ready to paste anywhere. The bottom line "
      "says how much was copied. Press `y`.",
      r_copy, 1, NULL, PP, "y" },
    { "A long note is easier to read with the whole window. `z` hides the other panes and "
      "fills the window with the note. Press `z`.", r_zoom, 0, NULL, PP, "z" },
    { "`z` again puts the panes back as they were. Press `z`.", r_unzoom, 0, NULL, PP, "z" },
    { "`\xE2\x86\x90` (or `h`, or `Esc`) leaves the note and puts the bar back on the "
      "notes list. Press `\xE2\x86\x90`.",
      f_list, 0, NULL, PL, "\xE2\x86\x90 h Esc" },
};

static const char *const R3[] = { "My first note.md", "My notes.md", NULL };
static const Step L3[] = {
    { "Every note is a Markdown file in the vault's folder: plain text, readable by "
      "anything. cnotes does not write the text for you: it opens the note in your own "
      "editor (Vim, nano, whatever you chose at setup), and when you save and quit you are "
      "back in cnotes. This lesson: make a note, edit it, rename it, delete it, and bring "
      "it back.", NULL, 0, NULL, 0, NULL },
    { "`n` makes a new note. Press `n`, type the name `My first note` and press `Enter`. "
      "Your editor opens on the new file: write any line, then save and quit (Vim: `Esc`, "
      "then `:wq` and `Enter`; nano: `Ctrl-O`, `Enter`, then `Ctrl-X`). You come back here "
      "with the note in the list.", n_made, 0,
      NULL, PL, "n" },
    { "`e` opens the note the bar is on in your editor again, to change it. With My first "
      "note selected (it has a \xE2\x96\xB6), press `e`, add a second line, then save and "
      "quit as before. The preview shows both lines.", n_edit, 1, "My first note", PL, MOVE " e" },
    { "`R` renames a note. The file is renamed, and every link to it in other notes is "
      "changed to match, so nothing breaks. Press `R`, change the name to `My notes` (the "
      "cursor keys and `Backspace` edit it), and press `Enter`.", n_renamed, 0, "My first note",
      PL, MOVE " R" },
    { "`D` deletes the note the bar is on. It asks first, so a stray key cannot lose "
      "anything: press `D`, read the question at the bottom, then press `y` for yes.",
      n_deleted, 0, "My notes",
      PL,
      MOVE " D" },
    { "Deleted notes are not gone: they go to the vault's trash. `u` undoes the last "
      "delete and puts the note back where it was. Press `u`, and My notes is in the list "
      "again.", n_back, 0,
      NULL, PL, "u" },
};

static const Step L4[] = {
    { "Notes connect through links. Writing [[Groceries]] in a note links it to the note "
      "called Groceries. Each note shows both directions: Links (bottom right) lists the "
      "notes it points to, and Backlinks lists the notes that point to it, with no work on "
      "your part. This lesson: follow links, go back and forward, and copy a link.",
      NULL, 0, NULL, 0, NULL },
    { "Move the bar to Links practice in the list (`j` and `k`, or `o` and its name). Look "
      "at its preview: the words in [[double brackets]] are its links, and the Links pane "
      "(bottom right) lists them.", l_on, 0, "Links practice", PL,
      MOVE " o" },
    { "To follow a link, the bar goes to the Links pane. `Shift-Tab` moves it there from "
      "the list. Press `Shift-Tab`.", l_pane, 0, NULL, PK,
      "Shift-Tab Tab" },
    { "The Links pane lists every note Links practice points to. Put the bar on Groceries "
      "(`j` and `k`) and press `Enter`: cnotes follows the link and opens Groceries, as a "
      "browser follows a link to a page.", l_follow, 0,
      "Groceries", PK, MOVE " Enter" },
    { "Like a browser, cnotes remembers where you have been. `Backspace` (or `[`) goes "
      "back to the note you came from. Press `Backspace`, and you are on Links practice "
      "again.", l_back, 0, NULL,
      0, "Backspace [" },
    { "And `]` goes forward again, to the note you just came back from. Press `]`, and you "
      "are on Groceries again.", l_follow, 0, NULL, 0, "]" },
    { "Now the other direction: which notes link to Groceries? Press `Tab` until the "
      "Backlinks pane has the bar (its title is lit). It lists them, and Links practice is "
      "among them, though nobody wrote that down in Groceries.",
      l_backs, 0, NULL, PB, "Tab Shift-Tab" },
    { "To link to this note from another one, you need its link. `Y` copies [[Groceries]] "
      "to the clipboard, ready to paste into any note. Press `Y`.",
      l_copy, 1, NULL, 0, "Y" },
};

static const Step L5[] = {
    { "Three ways to find a note: by its name, when you know roughly what it is called; by "
      "the words inside it, when you only remember what it said; and by tag, for every "
      "note of one kind. This lesson tries each.", NULL, 0, NULL, 0,
      NULL },
    { "`o` (or `Ctrl-P`) jumps to a note by its name. You need not type all of it: a few "
      "letters from anywhere in the name will do, and the closest matches are listed as "
      "you type. Press `o`, type `soup`, and press `Enter` to go to the first match.",
      s_soup, 0, NULL, 0, "o Ctrl-P" },
    { "`/` searches the text inside every note, not just the names. Press `/`, type "
      "`garlic`, and press `Enter`.", s_garlic,
      0, NULL, PL, "/" },
    { "The list now holds only the notes with garlic in them. The search stays until you "
      "clear it: `Esc` clears it and brings back every note. Press `Esc`.", s_clear,
      0, NULL, PL, "Esc " MOVE },
    { "A tag like #recipe marks a note as one of a kind. The same `/` finds every note "
      "with a tag: press `/`, type `#recipe` (with the #), and press `Enter`.", s_tag,
      0, NULL, PL, "/" },
    { "Those are the notes tagged #recipe. Press `Esc` to clear the search and see every "
      "note again.", s_clear, 0, NULL, PL, "Esc " MOVE },
    { "To see what tags the vault uses at all, `t` lists every tag with how many notes "
      "have it. Press `t`.", s_tags, 0, NULL, PL,
      "t" },
    { "`Enter` on a tag would list its notes, as the search did. For now, press `Esc` to "
      "go back to all the notes.",
      s_untags, 0, NULL, PL, "Esc Enter " MOVE },
};

static const Step L6[] = {
    { "Two ways to say what a note is: tags (#errands), written anywhere in it, and "
      "properties, a block at the very top of the note between two --- lines, with a name "
      "and a value on each line (status: active). Properties are what Obsidian uses too. "
      "This lesson looks at both.", NULL, 0, NULL, 0, NULL },
    { "Go to Groceries: press `o`, type `groceries`, press `Enter`. At the top of its "
      "preview, its properties are shown as a small table, one row for each.",
      p_groc, 0, "Groceries", PL, MOVE " o Ctrl-P" },
    { "`p` lists every property used anywhere in the vault, with the kind of value each "
      "holds (text, a date, a list). It is the quickest way to see what you can search and "
      "sort by. Press `p`.", p_props, 0,
      NULL, 0, "p" },
    { "Press `Esc` to close the list of properties and go back to the notes.", p_unprops, 0, NULL, PL, "Esc " MOVE },
    { "A tag written in the properties (tags: [errands]) counts just like one written in "
      "the text. Press `/`, type `#errands`, press `Enter`: Groceries is found by the tag "
      "in its properties.",
      p_errands, 0, NULL, PL, "/" },
    { "Press `Esc` to clear the search.", s_clear, 0, NULL, PL, "Esc " MOVE },
};

static const char *const RW[] = { KB "Bedroom refresh.md", "Tile shop.md", KB "Tile shop.md",
                                   NULL };
static const Step LW[] = {
    { "Six notes about two home projects, in the folder Kitchen and bedroom. They show "
      "what links are really for: a link is written in one note only, and the note it "
      "points to lists it under Backlinks by itself. A link can point to a whole note, a "
      "heading in it, or one line of it. This lesson follows each kind.", NULL, 0, NULL, 0,
      NULL },
    { "Go to Kitchen remodel: press `o`, type `kitchen`, press `Enter`. Its Links pane "
      "(bottom right) lists what it points to: a person, two headings in other notes, and "
      "a shop that has no note yet.", w_kitchen, 0,
      "Kitchen remodel", PL, MOVE " o Ctrl-P" },
    { "A link can point to a heading inside a note: [[Paint#Colours]]. `Shift-Tab` to the "
      "Links pane, put the bar on Paint#Colours (it has a \xE2\x96\xB6) and press `Enter`: "
      "Paint opens with its Colours heading at the top, not at the start of the note.",
      w_paint, 0, "Paint#Colours",
      PK, MOVE " Enter Shift-Tab Tab" },
    { "`Shift-Tab` again, to Backlinks: both projects link to Paint. Bedroom refresh "
      "points at one line of it with [[Paint#^sage]]: the ^sage at the end of a line in "
      "Paint names that line, so a link can reach it. Have a look, then go on.", w_pbacks, 0, NULL,
      PB, "Shift-Tab Tab" },
    { "Press `Backspace` to go back to Kitchen remodel, where you came from.",
      w_kitchen, 0, NULL, 0, "Backspace [" },
    { "Go to Marta: press `o`, type `marta`, press `Enter`. Her Backlinks lists the notes "
      "that link to her. Below them, + unlinked lists the notes that mention Marta by name "
      "but have no link to her yet.", w_marta, 0, "Marta", PL,
      MOVE " o Ctrl-P" },
    { "An unlinked mention is a link waiting to be made. Press `Tab` until Backlinks has "
      "the bar, put it on Bedroom refresh (it says Marta, without a link) and press `L`: "
      "the word becomes [[Marta]] in that note, and it moves up into her backlinks.",
      w_linked, 0, "Bedroom refresh",
      PB,
      MOVE " L Tab Shift-Tab" },
    { "A link can be written before its note exists. Go to Kitchen remodel (`o`, "
      "`kitchen`, `Enter`), `Shift-Tab` to Links, and follow Tile shop with `Enter`: there "
      "is no such note, so cnotes makes it and opens it in your editor. Write a line, then "
      "save and quit.", w_tile, 2,
      NULL, 0, NULL },
    { "So: write a link once, in either note, and both ends know it, whatever folders the "
      "notes are in; rename a note and its links follow. Press `Enter` to finish.", NULL,
      0, NULL, 0, NULL },
};

static const Step LG[] = {
    { "Tags gather notes from anywhere in the vault, whatever folder they are in. A / in a "
      "tag nests it: #project/kitchen and #project/bedroom are both also #project. A "
      "search can combine tags with properties and tasks, to ask questions like: which "
      "projects are active and still have work to do?", NULL, 0, NULL, 0, NULL },
    { "Press `/`, type `#project`, press `Enter`. Every project note is listed, both "
      "kinds, and Paint too: it has both tags, so it belongs to both projects.",
      g_proj, 0, NULL, PL, "/" },
    { "A property in [square brackets] narrows the search to the notes where it has that "
      "value. Press `Esc`, then `/`, type `#project [status:active]` and press `Enter`: "
      "only the projects under way, not the someday ones.",
      g_active, 0, NULL, PL, "/ Esc" },
    { "task-todo: finds notes with an open task in them. Press `Esc`, then `/`, type "
      "`#project task-todo:` and press `Enter`: the project notes that still have "
      "something to do.", g_todo, 0, NULL, PL, "/ Esc" },
    { "Press `Esc` to clear the search.", s_clear, 0, NULL, PL, "Esc " MOVE },
    { "`t` lists every tag with its count; nested tags are listed under their parent: "
      "#project, then #project/kitchen and #project/bedroom. Press `t`.",
      s_tags, 0, NULL, PL, "t" },
    { "`Enter` on a tag lists its notes. Press `Esc` to go back to the notes.",
      s_untags, 0, NULL, PL, "Esc Enter " MOVE },
    { "Links say how notes connect, tags what they are, properties where they stand; and "
      "one search can ask about all three at once. Press `Enter` to finish.",
      NULL, 0, NULL, 0, NULL },
};

static const Step L7[] = {
    { "A daily note is a page for one day, named by its date (2026-12-02) and kept in the "
      "daily folder: somewhere to put a diary, a work log, or the scratch notes of the "
      "day. One key makes today's, or opens it if it is already there.",
      NULL, 0, NULL, 0, NULL },
    { "Press `d`: today's note opens in your editor (made first, if there is none yet). "
      "Write a line about today, then save and quit.", d_daily, 1, NULL, 0, "d" },
    { "Every day gets its own note, and since a note's name is its date, a link like "
      "[[2026-12-02]] points at that day. The Daily notes chapter of the guide shows how "
      "to start each one from a template. Press `Enter` to finish.", NULL, 0, NULL, 0,
      NULL },
};

static const char *const R8[] = { "Groceries.md", NULL };
static const Step L8[] = {
    { "A task is any line written as - [ ] followed by what to do: - [ ] buy garlic. It "
      "can be in any note. Add a date after it (\xF0\x9F\x93\x85 2026-12-24) and it is due "
      "that day: cnotes lists it with the others and can remind you. This lesson lists the "
      "tasks and ticks one off.", NULL, 0, NULL, 0, NULL },
    { "`a` lists every open task in the vault in one place, from every note, sorted by due "
      "date. Press `a`.", t_agenda, 0, NULL, 0, "a" },
    { "Each line is a task and the note it is in. Put the bar on garlic (it is from "
      "Groceries) and press `x`: it is ticked, the line in Groceries becomes - [x], and it "
      "drops off the list of open ones.", t_ticked, 0, NULL,
      0, NULL },
    { "`n` adds a task from the list, without opening a note. Press `n`: a new line opens "
      "at the top of the list, the cursor in it. Type `Call the plumber`, press `Tab` to move "
      "to its due date, type `tomorrow` and press `Enter`. It goes into today's daily note, "
      "under ## Tasks.", t_added, 0, NULL, 0, "n" },
    { "There it is, with tomorrow's date. With the bar on a task, `e` edits it right there "
      "in its line: its words, and after `Tab` its due date (`d` starts at the date: `+3`, "
      "`fri`, `12-24`, or nothing for none). A double-click does the same. `Del` deletes it "
      "after asking. Press `Esc` (or `q`) to close the list.", m_normal, 0, NULL, 0, NULL },
    { "Help has an example of every way to write a task. Press `?`, then `/`, type "
      "`routine` and press `Enter`: the first example is a reminder every evening. Press "
      "`A` to put it into the note on screen (`Enter` would ask which note).", t_routine, 0, NULL, 0, "?" },
    { "It is at the end of the note, selected. A routine has a time and a schedule but no "
      "date, so it is never ticked off: it reminds you on every day it hits. Press `Enter` "
      "to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R9[] = { "Today's plan.md", "templates/Today's plan.md",
                                   "templates/Meeting.md", NULL };
static const Step L9[] = {
    { "A template is a note that new notes start from: a meeting's headings, a ticket's "
      "sections, anything you write the same way again and again. Every note in the "
      "templates folder is one. Its {{date}} and {{title}} are filled in when a note is "
      "made from it.", NULL, 0, NULL, 0, NULL },
    { "`N` (capital) makes a note from a template; `n` makes a blank one. Press `N`.",
      tp_pick, 0, NULL, 0, "N" },
    { "The Template box lists the templates, with Meeting chosen. Press `Enter` to take "
      "it, type the name `Today's plan`, and press `Enter`. The new note opens in your "
      "editor with the Meeting template's headings in it: save and quit. (Box gone? Press "
      "`N` again. Do not pick the Meeting note in the list itself: that is the template.)",
      tp_made, 2, NULL, 0, NULL },
};

static const char *const R10[] = { "Inbox/Idea.md", NULL };
static const Step L10[] = {
    { "Folders are part of a note's name: Inbox/Idea is the note Idea in the folder Inbox, "
      "and making it makes the folder too. Deleted notes go to the vault's trash, where "
      "they wait until you empty it, so a mistake can always be undone.", NULL, 0, NULL, 0,
      NULL },
    { "Press `n`, type `Inbox/Idea` (with the /) and press `Enter`; when your editor "
      "opens, save and quit. The list shows Idea, in Inbox.", f_made, 0,
      NULL, PL, "n" },
    { "Now delete it. With Idea selected (it has a \xE2\x96\xB6), press `D`, then `y` to "
      "say yes.", f_gone, 0, "Inbox/Idea", PL, MOVE " D" },
    { "`T` opens the trash: every deleted note, newest first, with when it was deleted. "
      "Press `T`.", f_trash, 0, NULL, 0,
      "T" },
    { "To bring a note back: put the bar on Idea and press `Enter`, then `Enter` again to "
      "put it back in its folder, as it was.",
      f_restored, 0, "Inbox/Idea", PL, MOVE " Enter" },
    { "Press `Esc` to leave the trash. Idea is back in Inbox.", f_untrash, 0, NULL, PL, "Esc" },
};

static const Step L11[] = {
    { "Your settings are a plain text file, ~/.config/cnotes/config, one setting = value "
      "per line. `cnotes config` lists every setting, its value, and where the value came "
      "from; `cnotes setup` asks the first-run questions again. This lesson changes one "
      "for now, with a key.", NULL, 0, NULL, 0, NULL },
    { "Some settings have a key, to change them for now without the file. `#` turns line "
      "numbers on and off in the preview. Press `#`, and numbers appear down the note's "
      "left side.",
      c_numbers, 1, NULL, PP, "#" },
    { "Press `#` again to turn them off.", c_numbers, 1, NULL, PP, "#" },
    { "Keys can be changed too: a line key = FROM TO in the config file makes one key do "
      "another's job, for instance to fit another keyboard. The guide's Settings chapter "
      "lists them all. Press `Enter` to finish.", NULL, 0,
      NULL, 0, NULL },
};

static const Step L12[] = {
    { "With tmux installed, cnotes can keep a terminal open beside your notes, for git, a "
      "build, or anything else you want to run while you read. tmux is what splits the "
      "window into two sides.",
      NULL, 0, NULL, 0, NULL },
    { "`$` opens a shell on the right side of the window. If cnotes is not already inside "
      "tmux it moves into tmux first, to make room; your notes stay where they were. Press "
      "`$`.",
      x_shell, 1, NULL, 0, "$" },
    { "The window is split: notes on the left, a shell on the right. `Ctrl-b`, then "
      "`\xE2\x86\x90` or `\xE2\x86\x92`, moves between the sides (press `Ctrl-b`, let go, "
      "then the arrow). Typing `exit` in the shell closes it. To copy from the shell side "
      "with the mouse, tmux needs the mouse: the guide's Reading and copying section has "
      "the lines for ~/.tmux.conf (until then, `Ctrl-b` then `z` makes a side fill the "
      "window). Come back to the notes side and press `Enter`.", NULL, 0, NULL, 0, NULL },
};

static const Step L13[] = {
    { "Everything cnotes does can also be typed as a command in a terminal: cnotes list, "
      "cnotes search garlic, cnotes new, cnotes tasks. That is how scripts and cron use "
      "it; add --json to any of them for output a program can read.", NULL, 0, NULL, 0, NULL },
    { "The same commands run inside cnotes too, after `:`. Press `:`, type `tasks`, and "
      "press `Enter`. (`Tab` completes a command's name when you have typed a few letters.)",
      o_output, 0, NULL, 0, ":" },
    { "What the command printed opens in a box. `j` and `k` scroll it; `q` closes it. Read "
      "it, then press `q`.", m_normal, 0, NULL,
      0, NULL },
    { "There are network tools too. The subnet calculator: press `:`, type `subnet "
      "192.168.1.0/24` and press `Enter`. It shows the network's mask, its broadcast "
      "address and the range of addresses its hosts can use.", o_output, 0, NULL, 0, ":" },
    { "In a terminal the same is cnotes subnet 192.168.1.0/24, and --split 26 would cut "
      "the network into four smaller ones. Press `q` to close the box.",
      m_normal, 0, NULL, 0, NULL },
    { "Your vault is a folder of Markdown files, so Obsidian can open the same folder and "
      "you can use both; cnotes reads Obsidian's own settings for it, such as where new "
      "notes go. Press `Enter`.", NULL, 0, NULL, 0, NULL },
    { "Every key is on one page in the guide. Go to it: press `o`, type `cheat`, press "
      "`Enter` to open Guide/17 Cheat sheet. Its tables are drawn as tables.",
      o_cheat, 0, NULL, 0, "o Ctrl-P " MOVE },
};

static const char *const R14[] = { "hosts/practice.md", NULL };
static const Step L14[] = {
    { "cnotes keeps a note for each computer you connect to (a session), opens the "
      "connection beside the note, and writes each visit into it: when, how long, and what "
      "you captured. This lesson uses a pretend computer called practice, running on this "
      "one: nothing leaves this computer.", NULL, 0,
      NULL, 0, NULL },
    { "`S` lists your saved sessions, the computers cnotes knows how to reach. Press `S`.",
      h_sess, 0, NULL, 0, "S" },
    { "`n` adds one: press `n`, type `practice` (a name is all ssh needs), and press "
      "`Enter`. A session note is made for it, in hosts/.", h_made, 0, NULL, PL, "n" },
    { "To connect, put the bar on practice (it has a \xE2\x96\xB6) and press `C`. Its "
      "terminal opens beside your notes, in tmux.", h_connect, 1,
      "practice", PL, MOVE " C Enter" },
    { "You are connected. In practice's window, type `hostname` and `Enter`, then `exit` "
      "to end the session: you come back here (if not, `Ctrl-b` then `0`). Then press "
      "`Enter`. The visit is now written at the end of practice's note.", NULL, 0, NULL, 0,
      NULL },
};

static const Step L15[] = {
    { "That is the tour of the basics. The guide covers all of it again in more depth, and "
      "it is here as notes: one per chapter. `cnotes guide` opens it any time, outside the "
      "tutorial too.", NULL, 0, NULL, 0, NULL },
    { "Go to Start here: press `o`, type `start`, press `Enter`. It is the guide's table "
      "of contents: follow any chapter's link with `Shift-Tab` and `Enter`.", g_start, 0,
      "Start here", PL, MOVE " o Ctrl-P" },
};


/* --- the admin sections: sessions, commands, the fleet, the network, the
 * help desk. Everything happens on this computer: the pretend computer
 * answers ssh, practice listeners answer the sweep and the certificate
 * check, and they stop when the lesson does. */

static const char *const R16[] = { "hosts/mail01.md", "hosts/switch1.md", "hosts/ttyUSB0.md",
                                   "hosts/desk01.md", "hosts/kiosk01.md", NULL };
static const Step L16[] = {
    { "A session note says how to reach a computer: over ssh, telnet, a serial console "
      "cable, RDP (Windows desktops) or VNC (remote screens). How you write the name when "
      "you add it tells cnotes which. This lesson adds one of each and shows what cnotes "
      "would run; nothing actually connects.",
      NULL, 0, NULL, 0, NULL },
    { "`S` lists the saved sessions. Press `S`.", h_sess, 0, NULL, 0, "S" },
    { "`n` adds a session, and the way you write it says what kind it is. A plain name, or "
      "user@host, is ssh: press `n`, type `ann@mail01:2222` (ssh to mail01, as ann, on "
      "port 2222) and press `Enter`.", s_mail, 0, NULL, PL, "n " MOVE },
    { "telnet:// is for an old switch or a console server that only speaks telnet: press "
      "`n`, type `telnet://switch1`, press `Enter`.", s_switch, 0, NULL, PL, "n " MOVE },
    { "serial: is a console cable plugged into this computer: the device, then @ and its "
      "speed. Press `n`, type `serial:/dev/ttyUSB0@9600`, press `Enter`.", s_tty, 0,
      NULL, PL, "n " MOVE },
    { "rdp:// is a Windows desktop and vnc:// a VNC screen; both open in a window of their "
      "own. Press `n`, type `rdp://desk01`, `Enter`; then `n`, type `vnc://kiosk01`, "
      "`Enter`.", s_desk, 0, NULL, PL, "n " MOVE },
    { "Before connecting for real, you can see exactly what cnotes would run: --dry-run "
      "shows the command and runs nothing. Press `:`, type `connect --dry-run switch1` and "
      "press `Enter`.", o_output, 0, NULL, 0, ":" },
    { "The program and its arguments, built from switch1's note: what `C` would run. Press "
      "`q` to close it.", m_normal, 0, NULL, 0,
      NULL },
    { "The same for the Windows desktop: press `:`, type `connect --dry-run desk01` and "
      "press `Enter`. RDP opens in a window of its own, not beside the notes.", o_output, 0,
      NULL, 0, ":" },
    { "Press `q` to close it.", m_normal, 0, NULL, 0, NULL },
    { "Each session is a note in hosts/, and its properties say how to connect: `Enter` on "
      "one in `S` edits them. `C` connects for real once the program is installed (ssh, "
      "telnet, picocom, xfreerdp, a VNC viewer), and `F` opens sftp beside an ssh session, "
      "to copy files. Press `Enter` to finish.", NULL, 0, NULL,
      0, NULL },
};

static const char *const R17[] = { "hosts/practice.md", NULL };
static const Step L17[] = {
    { "With a session open beside its note, the two work together: `c` captures the "
      "session's screen into the note, so what you saw is kept; and `!` sends a command "
      "written in the note to the session, so you need not retype it. This lesson uses the "
      "pretend computer, practice.", NULL, 0,
      NULL, 0, NULL },
    { "Open practice: press `S`, put the bar on practice and press `C`. Its window opens "
      "beside your notes.", h_connect, 1, "practice", PL,
      "S C Enter " MOVE },
    { "In practice's window, type `uptime` and press `Enter`. Then press `Ctrl-b` and "
      "`\xE2\x86\x90` to move to the notes beside it, and press `c`: what practice's "
      "screen shows goes into its note. Then come back to this window with `Ctrl-b` then "
      "`0`.", x_captured, 2, NULL, 0, NULL },
    { "Captured. Over there, practice's note has a ```sh block, a command written down in "
      "it. Put the bar on it (`\xE2\x86\x92` into the note, then `\xE2\x86\x93`), press "
      "`!` and then `y`: the command is typed into the session, and you watch it run. Then "
      "come back here and press `Enter`.", NULL, 0, NULL, 0, NULL },
    { "To finish, type `exit` in practice's window: the session ends and its visit is "
      "written in the note. Then press `Enter` here.", NULL, 0, NULL, 0, NULL },
};

static const char *const R18[] = { "Practice runbook.md", NULL };
static const Step L18[] = {
    { "A note can hold commands, in ```sh blocks: the steps of a fix, written down once. "
      "With no session open, `!` runs a block on this computer in the terminal: you watch "
      "it run, `Ctrl-C` stops it, and what it prints is added to the note, as a record of "
      "what was done.", NULL,
      0, NULL, 0, NULL },
    { "Go to Practice runbook: press `o`, type `runbook`, press `Enter`. Then press "
      "`\xE2\x86\x92` to go into its text.", c_in_runbook, 0, "Practice runbook",
      PL, MOVE " o Ctrl-P \xE2\x86\x92 l" },
    { "Put the bar on the first ```sh block (`\xE2\x86\x93` until it is lit) and press `!`.",
      c_box, 0, NULL, PP,
      "\xE2\x86\x93 \xE2\x86\x91 j k ! g G PgDn PgUp" },
    { "Nothing has run yet: the box shows the commands that will run, and where (this "
      "computer). Press `y` to run them; when they are done, press `Enter` to come back.",
      c_ran, 0, NULL, 0, NULL },
    { "What it printed is at the end of the note now. Now the second block: put the bar on "
      "it, press `!`, then `y`. It waits 30 seconds, so press `Ctrl-C` to stop it, then "
      "`Enter` to come back.", c_stopped, 0, NULL, PP,
      "\xE2\x86\x93 \xE2\x86\x91 j k ! y g G PgDn PgUp" },
    { "The rest of that block did not run, and the note says it was stopped. On a computer "
      "where you would rather notes never run anything, local_run = off in the settings "
      "turns this off. Press `Enter` to finish.", NULL, 0, NULL, 0,
      NULL },
};

static const Step L19[] = {
    { "A runbook is a note of steps for a job, each a ```sh block. `:runbook` goes through "
      "them one at a time: you read each, then run it, skip it, or stop there. Each run is "
      "written at the end of the note: when, where, and which steps ran.", NULL, 0, NULL, 0, NULL },
    { "Go to Practice runbook (`o`, `runbook`, `Enter`). Then press `:`, type `runbook` "
      "and press `Enter`.", b_on, 0, "Practice runbook", PL, MOVE " o Ctrl-P :" },
    { "Step 1 of 3 is shown, with the commands it will run. Press `y` to run it; when it "
      "is done, press `Enter` to come back for the next.", b_ran1, 0, NULL, 0, NULL },
    { "Step 2 waits 30 seconds, nothing you need now: press `s` to skip it.",
      b_skipped, 0, NULL, 0, NULL },
    { "Step 3 is the last. Press `y` to run it; the run ends after it.", b_done, 0, NULL, 0, NULL },
    { "Look at the end of the note: when the run was, where, and each step, ticked with "
      "the time it ran, or marked as skipped. Next time, you know what was done. Press "
      "`Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R20[] = { "hosts/lab/", NULL };
static const Step L20[] = {
    { "Making host notes one by one is slow when you look after many. cnotes can make them "
      "in bulk from a CSV asset list, your ~/.ssh/config, an Ansible inventory or an nmap "
      "scan. The practice vault has a CSV of four devices: files/devices.csv.", NULL, 0,
      NULL, 0, NULL },
    { "Press `:`, type `import csv files/devices.csv --folder lab` and press `Enter`. "
      "--folder puts the new notes in hosts/lab/.", f_imported,
      2, NULL, 0, ":" },
    { "A note is made for each row, its columns as the note's properties: address, model, "
      "serial, OS, site, rack, warranty. The box says what was made. Press `q` to close it.",
      m_normal, 0, NULL, 0,
      NULL },
    { "Press `S`: the sessions, the lab/ ones among them. Each shows \xE2\x96\xB2 up, "
      "\xE2\x96\xBC DOWN, or ? if its name does not resolve, checked every minute, with "
      "its model and site.", h_sess, 0, NULL,
      0, "S" },
    { "`:inventory` lists every host with every detail (and --csv makes a sheet of it "
      "again). Press `:`, type `inventory` and press `Enter`.", o_output, 0, NULL, 0, ":" },
    { "Press `q` to close it.", m_normal, 0, NULL, 0, NULL },
    { "r2's warranty ends soon, so the import added a task to renew it. Press `Esc` to go "
      "back to the notes, then `a` to list the tasks.", t_agenda, 0, NULL, 0, "a Esc" },
    { "There it is, due before the warranty ends. Press `Esc` to close the list.",
      m_normal, 0, NULL, 0, NULL },
};

static const char *const R21[] = { "hosts/configs/", NULL };
static const Step L21[] = {
    { "`fanout` runs one command on every host in a folder or with a #tag, all at once, "
      "and writes each host's answer into its own note. `backup` keeps a copy of a "
      "device's configuration, but only when it has changed, so you can see what changed "
      "and when. The lab's hosts are played by the pretend computer.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `fanout lab -- uptime` and press `Enter`. Everything after -- is "
      "the command each host runs.", o_ran, 0, NULL, 0, ":" },
    { "Each host's answer, one after the other; each is in that host's note too. Press `q` "
      "to close it.", m_normal, 0,
      NULL, 0, NULL },
    { "r1 and r2 are routers, and their notes say backup: ios, which tells cnotes how to "
      "fetch their configurations. Press `:`, type `backup lab` and press `Enter`.", o_first, 0,
      NULL, 0, ":" },
    { "Their configurations are kept. Press `q`, then run `:backup lab` again: the "
      "routers' configurations have changed since, so new copies are kept.",
      o_changed, 0, NULL, 0, ":" },
    { "Press `q`, then `:backup-diff lab/r1` (`:`, type it, `Enter`): what changed in r1's "
      "configuration between the two copies.", o_ntp, 0, NULL, 0, ":" },
    { "The lines that change on every fetch (a clock, a counter) are left out, so the diff "
      "shows real changes only; and the SNMP community was hidden before the copy was "
      "kept. Press `q` to close it.", m_normal, 0, NULL, 0, NULL },
};

static const char *const R22[] = { "hosts/snapshots/", NULL };
static const Step L22[] = {
    { "A snapshot keeps any command's output, but only when it has changed: disk space, "
      "routes, what is listening. Over weeks, that tells you what changed and when. "
      "web01's note says snapshot: disk, routes: the two it keeps.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `snapshot lab` and press `Enter`: each host's snapshots are taken.",
      o_kept, 0, NULL, 0, ":" },
    { "Press `q`, then run `:snapshot lab` again: web01's disk has filled up since, so a "
      "new disk snapshot is kept.", o_disk, 0, NULL,
      0, ":" },
    { "Press `q`, then `:snapshot-diff lab/web01 disk`: the difference between the last "
      "two.", o_vda, 0, NULL, 0, ":" },
    { "Run from cron every night, this tells you what changed and when, before anyone "
      "asks. Press `q` to close it.", m_normal, 0,
      NULL, 0, NULL },
};

static const char *const R23[] = { "hosts/found/", NULL };
static const Step L23[] = {
    { "Two network tools: the subnet calculator, and a sweep, which asks every address of "
      "a network which ports answer. A practice listener is running on this computer "
      "(127.0.0.1, port 5905, as a VNC server would) for the sweep to find.",
      NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `subnet 10.20.0.0/22 --split 24` and press `Enter`. --split 24 also "
      "cuts the /22 into /24s.", o_split, 0, NULL, 0,
      ":" },
    { "The network's mask, broadcast and host range, then the four /24 networks it holds. "
      "Press `q` to close it.", m_normal, 0, NULL,
      0, NULL },
    { "Now the sweep: press `:`, type `scan 127.0.0.0/30 --ports 5905,5906` and press "
      "`Enter`. It tries both ports on each address of that small network.", o_vnc, 0, NULL,
      0, ":" },
    { "127.0.0.1 has 5905 open. --add makes a host note for each one found: press `q`, "
      "then `:scan 127.0.0.1/32 --ports 5905 --add --folder found`.", f_found, 2, NULL, 0, ":" },
    { "Its session is VNC on port 5905, worked out from the port it answered on. Press `q` "
      "to close it.",
      m_normal, 0, NULL, 0, NULL },
    { "Sweep only networks you look after: to whoever watches a network, a sweep looks "
      "like the start of an attack. Press `Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R24[] = { "hosts/tls-practice.md", NULL };
static const Step L24[] = {
    { "An expired TLS certificate takes a site down without warning. `certs` asks each "
      "host's TLS ports for its certificate and says when it ends. A practice server is "
      "running on this computer, with one that ends in 20 days.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `certs tls-practice` and press `Enter`.", o_soon, 0, NULL, 0, ":" },
    { "It says soon: it ends within 30 days. It also added a task to renew it, due a month "
      "before it ends. Press `q`, then `a` to see the task.", t_agenda, 0, NULL, 0, "a q" },
    { "Press `Esc` to close the list.", m_normal, 0, NULL, 0, NULL },
    { "A line cert: 443 in a host's note is all it takes, and `cnotes certs all` run from "
      "cron warns you in time. Press `Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R25[] = { "tickets/", NULL };
static const Step L25[] = {
    { "A work log is a line with the time in today's note for each thing you do, so at the "
      "end of the day you know where it went. A ticket gets a note of its own, with its "
      "own log and the time spent on it.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `log called Ann: printer offline` and press `Enter`. The line goes "
      "into today's note, with the time.", w_logged, 0, NULL, 0,
      ":" },
    { "Now a ticket: press `:`, type `ticket 4521 Printer in B12` and press `Enter`.",
      o_ticket, 0, NULL, 0,
      ":" },
    { "Its note is made, and the box shows its summary. Press `q` to close it.",
      m_normal, 0, NULL, 0, NULL },
    { "Go to the ticket's note: press `o`, type `4521`, press `Enter`.",
      w_on_ticket, 0, NULL, 0, "o Ctrl-P " MOVE },
    { "On a ticket's note, `:log` writes to the ticket (and to today's note too). --spent "
      "records the time: press `:`, type `log --spent 20m replaced the toner`, press "
      "`Enter`.", w_ticket_logged, 0, NULL, 0, ":" },
    { "To paste the ticket's summary into the ticketing system: press `:`, type `ticket "
      "4521 --copy`, press `Enter`. It goes on the clipboard.", w_copied, 0, NULL, 0, ":" },
    { "When the work is done, close the ticket with a last line: press `:`, type `log "
      "--close Ann says it prints`, press `Enter`.", w_closed, 2, NULL, 0, ":" },
    { "`:tickets` lists the open tickets; --all lists the closed ones too. Press `:`, type "
      "`tickets --all`, press `Enter`.",
      o_closed, 0, NULL, 0, ":" },
    { "Press `q` to close it.", m_normal, 0, NULL, 0, NULL },
};

static const Step L26[] = {
    { "A snippet is a reply you send again and again (how to reset a password, where the "
      "VPN guide is) with {{blanks}} for what changes each time. Each is a note in "
      "snippets/.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `snip` and press `Enter`: every snippet, and the blanks each one "
      "has.", o_snips, 0,
      NULL, 0, ":" },
    { "Press `q`. Then fill one in, giving each blank as name=value: press `:`, type `snip "
      "password reset user=ann ticket=4521`, press `Enter`.", w_copied, 0, NULL, 0, ":" },
    { "Filled in, today's date too, and put on the clipboard to paste. In a terminal, "
      "cnotes snip asks for any blank you leave out. Press `Enter` to finish.",
      NULL, 0, NULL, 0, NULL },
};

static const Step L27[] = {
    { "Backups, snapshots and certificate checks are only useful if they run every day, "
      "and cron, the system's scheduler, does that for you. These steps show the lines to "
      "add; nothing is changed here.", NULL, 0, NULL, 0, NULL },
    { "`crontab -e` (in a terminal) opens your schedule in your editor. A line 0 2 * * * "
      "cnotes backup all backs up every device at 2:00 each night: minute 0, hour 2, every "
      "day. Press `Enter`.", NULL, 0, NULL, 0, NULL },
    { "Add cnotes snapshot all and cnotes certs all the same way. certs exits with 1 when "
      "a certificate needs you, and cron mails you what a job printed when it failed. "
      "Press `Enter`.", NULL, 0, NULL, 0, NULL },
    { "*/15 * * * * cnotes status all checks every 15 minutes that every host answers. "
      "Press `Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R28[] = { "lab.xlsx", "blank.xlsx", "tasks.xlsx", NULL };
static const Step L28[] = {
    { "Any list cnotes makes can also be an Excel workbook, with --xlsx FILE: a bold "
      "header that stays in view, a filter on every column, dates as dates, and what needs "
      "attention in red or amber. The file goes in the vault's folder, to open in Excel or "
      "LibreOffice.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `inventory --xlsx lab.xlsx` and press `Enter`.", x_lab, 2, NULL, 0, ":" },
    { "One sheet, a row per host, each name a link back to its note (in Obsidian). r2's "
      "warranty is amber because it ends soon. Press `q` to close it.",
      m_normal, 0, NULL, 0, NULL },
    { "The same works for tasks, tickets, status, certs, scan, backups and search. Press "
      "`:`, type `tasks --xlsx tasks.xlsx`, press `Enter`.", x_tasks, 2, NULL, 0, ":" },
    { "Press `q`. Now a blank sheet for someone else to fill in with their devices: press "
      "`:`, type `inventory --template blank.xlsx`, press `Enter`.",
      x_blank, 2, NULL, 0, ":" },
    { "It has the columns import reads, drop-down lists for protocol and backup, and a "
      "second sheet saying what goes in each column. Press `q` to close it.",
      m_normal, 0, NULL, 0, NULL },
    { "The files are in the vault's folder: open them with Excel or LibreOffice. Press "
      "`Enter` to finish.", NULL, 0,
      NULL, 0, NULL },
};

static const char *const R29[] = { "hosts/lab/", NULL };
static const Step L29[] = {
    { "The inventory sheet has come back edited: r2 has a new model and a renewed "
      "warranty, and a switch, core-sw1, was added. files/devices-from-excel.csv is that "
      "sheet as Excel saves it, with semicolons and its own way of writing dates; cnotes "
      "reads either.", NULL, 0, NULL, 0, NULL },
    { "First see what an import would change, without changing anything: press `:`, type "
      "`import csv files/devices-from-excel.csv --folder lab --replace --dry-run`, press "
      "`Enter`.", o_would, 0, NULL, 0, ":" },
    { "Each change is named. --update would only fill in what a note lacks; --replace also "
      "changes what differs. Press `q`, then run the same command again without --dry-run.",
      f_replaced, 2, NULL, 0, ":" },
    { "r2 is an ISR 4451 now, its warranty task has moved to the new date, and core-sw1 "
      "has a note. Press `q` to close it.", m_normal, 0, NULL, 0, NULL },
    { "So the round trip is: :inventory --xlsx, edit the sheet, save it as CSV (File, Save "
      "As), then import csv --replace. Press `Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R30[] = { "vlans.xlsx", "report.xlsx", NULL };
static const Step L30[] = {
    { "`table` makes a table of any folder, a row per note and a column per property, or "
      "of the Markdown tables in a note. `report` puts the fleet and the help desk in one "
      "workbook, a sheet for each.",
      NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `table hosts/lab` and press `Enter`.", o_folder, 0, NULL, 0, ":" },
    { "Every property the notes have becomes a column. It works for any folder, recipes as "
      "well as hosts. Press `q`, then go to VLAN plan: `o`, type `vlan`, `Enter`.",
      w_on_vlan, 0, "VLAN plan",
      PL,
      "q o Ctrl-P " MOVE },
    { "`:table` with no folder shows the tables written in the note you are on. Press `:`, "
      "type `table`, press `Enter`.", o_vlans,
      0, NULL, 0, ":" },
    { "Press `q`. To make each of the note's tables a sheet: press `:`, type `table \"VLAN "
      "plan\" --xlsx vlans.xlsx`, press `Enter`.", x_vlans, 2,
      NULL, 0, ":" },
    { "Press `q`, then everything at once: press `:`, type `report --xlsx report.xlsx`, "
      "press `Enter`.", x_report, 2, NULL, 0, ":" },
    { "Summary, Inventory, Warranty, Status, Backups, Tickets and this week's Timesheet, "
      "each on its own sheet. Press `q` to close it.", m_normal, 0, NULL, 0, NULL },
    { "`:timesheet` is this week's work log, added up by day and by ticket (--from and "
      "--to for other weeks; --xlsx with totals that add up in Excel). Press `:`, type "
      "`timesheet`, press `Enter`.", o_timesheet, 0, NULL, 0, ":" },
    { "Press `q`, then `Enter` to finish. From cron, 0 7 * * 1 cnotes report --xlsx "
      "~/reports/week.xlsx makes it every Monday at 7:00.", NULL, 0, NULL, 0, NULL },
};

static const char *const R31[] = { "hosts/shop-db.md", "hosts/shop-db-admin.md",
                                   "files/shop.db", NULL };
static const Step L31[] = {
    { "A database gets a host note too, with protocol: postgres, mysql, mssql, mongo, "
      "redis or sqlite, and its host, port and database. The password stays where the "
      "database's own client keeps it (~/.pgpass, ~/.my.cnf), never in a note. This "
      "lesson's database is a SQLite file.", NULL, 0,
      NULL, 0, NULL },
    { "Go to shop-db: press `o`, type `shop-db`, press `Enter`. Its properties say "
      "protocol: sqlite and file: files/shop.db.",
      d_on_shop, 0, "shop-db", PL, MOVE " o Ctrl-P" },
    { "`C` would open sqlite3 beside the note, as it opens ssh, and `!` would send the "
      "note's ```sql blocks there. For one query, use `:sql`: press `:`, type `sql shop-db "
      "-- select name, city from customers`, press `Enter`.", d_rows, 0, NULL, 0, ":" },
    { "The rows the query returned. Press `q`. To keep a result in the note, add --save: "
      "press `:`, type `sql shop-db --save -- select status, count(*) from orders group by "
      "status`, press `Enter`.", d_saved, 2, NULL, 0, ":" },
    { "The query and its rows are at the end of shop-db's note, with the time. Press `q`, "
      "then try to change something: press `:`, type `sql shop-db -- delete from orders`, "
      "press `Enter`.", d_refused, 2, NULL, 0,
      ":" },
    { "Refused. A database's note is read-only unless it says readonly: off, and the "
      "database client is told to be read-only too. shop-db-admin is the same file with "
      "readonly: off, and even there a change needs --write. Press `Enter` to finish.",
      NULL, 0, NULL, 0, NULL },
};

static const char *const R32[] = { "databases/", NULL };
static const Step L32[] = {
    { "`import schema` makes a note for each table of a database: its columns, and each "
      "foreign key as a link to the table it points to. So a table's Backlinks are the "
      "tables that point to it.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `import schema shop-db` and press `Enter`.", d_tables, 2, NULL, 0, ":" },
    { "Four tables, now notes in databases/shop-db/. Press `q`, then go to customers: `o`, "
      "type `customers`, `Enter`.", d_on_cust, 0, "customers", PL, "q o Ctrl-P " MOVE },
    { "The note lists the table's columns. Press `Tab` until the Backlinks pane has the "
      "bar.", d_backs, 0, NULL, PB,
      "Tab Shift-Tab" },
    { "orders points to customers, through its customer_id column. Write your own notes "
      "under ## Notes: importing again rewrites only what is between the import's marks, "
      "never yours. Press `Enter` to finish.", NULL, 0, NULL,
      0, NULL },
};

static const char *const R33[] = { "files/shop.db", "hosts/snapshots/shop-db/", NULL };
static const Step L33[] = {
    { "A schema snapshot keeps a database's schema whenever it changes, so you know what a "
      "migration did and when; --with compares two databases' schemas, production's with "
      "staging's. shop-db's note says snapshot: schema.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `snapshot shop-db` and press `Enter`.", o_kept, 0, NULL, 0, ":" },
    { "Kept. Press `q`, then make a migration, through the admin note: press `:`, type "
      "`sql shop-db-admin --write -- alter table customers add column phone text`, press "
      "`Enter`.", d_altered, 2, NULL, 0, ":" },
    { "Done (no rows: it changed the schema, not the data). Now press `:`, type `snapshot "
      "shop-db` again, press `Enter`.", d_changed, 0,
      NULL, 0, ":" },
    { "Press `q`, then see what changed: press `:`, type `snapshot-diff shop-db schema`, "
      "press `Enter`.", d_phone, 0, NULL, 0, ":" },
    { "The new column. Press `q`, then press `:`, type `import schema shop-db`, `Enter`: "
      "the customers note gets the column, and your own notes in it stay.",
      d_reimport, 2, NULL, 0, ":" },
    { "From cron, cnotes snapshot all each night tells you whenever a schema changed. "
      "Press `q`, then `Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

/* 36-39: shift tools */
KEY_STEP(p_on_locked, normal(a) && on_note(a, "hosts/locked.md"))
KEY_STEP(p_checked,  out_has(a, "has its password"))
KEY_STEP(h_shown,    out_has(a, "## Handoff"))
KEY_STEP(h_logged,   strstr(a->msg, "logged in") != NULL)
KEY_STEP(h_saved,    strstr(a->msg, "the handoff is in") != NULL)
KEY_STEP(c_opened,   out_has(a, "opened CHG1"))
KEY_STEP(c_on,       normal(a) && on_note(a, "changes/CHG1.md"))
KEY_STEP(c_closed,   strstr(a->msg, "closed CHG1") != NULL || out_has(a, "closed CHG1"))
KEY_STEP(u_site,     out_has(a, "published") && has_file(a, "site/index.html"))
KEY_STEP(u_gone,     out_has(a, "removed") && !has_file(a, "site/Budget.html"))

static const char *const R36[] = { "hosts/locked.md", NULL };
static const Step L36[] = {
    { "A host note can say where its password is kept, but never the password itself: "
      "secret: pass:practice/locked means \"ask pass for practice/locked\". For this "
      "lesson, cnotes has made a practice password store with pass, with one password in "
      "it.", NULL, 0, NULL, 0, NULL },
    { "Go to locked: press `o`, type `locked`, press `Enter`. Its secret: line names the "
      "place, not the password.", p_on_locked,
      0, "locked", PL, MOVE " o Ctrl-P" },
    { "Check that pass has it, copying nothing: press `:`, type `secret --check locked`, "
      "press `Enter`.",
      p_checked, 0, NULL, 0, ":" },
    { "pass has it. With a real host, `C` now logs in by itself: ssh asks cnotes, cnotes "
      "asks pass, and the password goes to ssh alone, never through tmux or the screen. "
      "`:secret locked` would put it on the clipboard for 30 seconds. Press `q`, then "
      "`Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

static const char *const R37[] = { "tickets/", "daily/", NULL };
static const Step L37[] = {
    { "At the end of a shift, the next person needs to know what is going on. `:handoff` "
      "puts it on one page: what is down, open tickets, tasks due, what ends soon, what "
      "changed, and the day's log.", NULL, 0,
      NULL, 0, NULL },
    { "Press `:`, type `handoff` and press `Enter`.", h_shown, 0, NULL, 0, ":" },
    { "ghost's name does not resolve, and r2's warranty ends soon. Press `q`, then log "
      "something: press `:`, type `log --spent 15m checked the lab`, press `Enter`.",
      h_logged, 0, NULL, 0, ":" },
    { "Now keep the handoff: press `:`, type `handoff --save`, press `Enter`. It goes into "
      "today's note, links and all.", h_saved, 2,
      NULL, 0, ":" },
    { "Press `d` to look: today's note has the log, then ## Handoff. From cron at the end "
      "of each shift: 45 16 * * 1-5 cnotes handoff --save. Press `Enter` to finish.",
      NULL, 0, NULL, 0, NULL },
};

static const char *const R38[] = { "changes/", "hosts/configs/", "daily/", NULL };
static const Step L38[] = {
    { "A change to the network gets a change note, and cnotes keeps each host's "
      "configuration from just before and just after it: the evidence a change board asks "
      "for, and the way back if it goes wrong.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `change CHG1 r1 --title \"New NTP server\"` and press `Enter`.", c_opened,
      0, NULL, 0, ":" },
    { "r1's configuration has been kept, before the change. Press `q`, then go to the "
      "change: `o`, type `CHG1`, `Enter`.", c_on, 0,
      "CHG1", PL, "q o Ctrl-P " MOVE },
    { "The note has sections for the Plan, Steps, Rollback and Checks, and Before: the "
      "configuration kept. Now the work happens (here, the pretend router changes its NTP "
      "server by itself). Then close the change: press `:`, type `change --close`, press "
      "`Enter`.", c_closed,
      0, NULL, 0, ":" },
    { "What changed, as a diff, is at the end of the note; the change is closed, and both "
      "its start and end are in today's log. `cnotes changes` lists the open ones. Press "
      "`q`, then `Enter` to finish.", NULL, 0, NULL,
      0, NULL },
};

static const char *const R39[] = { "site/", "Kitchen and bedroom/Budget.md", NULL };
static const Step L39[] = {
    { "Runbooks help nobody locked away in your vault. `:publish` makes a folder of notes "
      "into a website anyone can read in a browser, without cnotes: plain HTML files, to "
      "put on any web server or share.", NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `publish \"Kitchen and bedroom\" --to site --title \"Home "
      "projects\"` and press `Enter`.", u_site, 2, NULL, 0, ":" },
    { "The box gives the path of site/index.html: open it in a browser to see a page per "
      "note, the links working, \"Linked from\" on each, and a filter. Press `q`, then go "
      "to Budget: `o`, type `budget`, `Enter`.", m_normal, 0, "Budget", PL, "q o Ctrl-P " MOVE },
    { "A note with publish: false in its properties is kept out. Press `e` to edit Budget, "
      "and at its very top add three lines: ---, then publish: false, then ---. Save and "
      "quit, then publish again: `:publish \"Kitchen and bedroom\" --to site`.",
      u_gone, 2, NULL, 0, NULL },
    { "Budget's page is gone from the site. Copy the folder to any web server or file "
      "share to publish it. Press `Enter` to finish.", NULL, 0,
      NULL, 0, NULL },
};

/* 40. Your notes on every computer: a practice GitHub (a bare repository in the
 * state folder, reached as practice:) and a second computer, a laptop (a
 * vault of its own there), which the steps work for the learner. */
#define SYNC_URL "practice:notes.git"
#define LAPTOP_MARK "We went with warm white everywhere"

static char *sync_dir(void)                 /* $XDG_STATE_HOME/cnotes/tutorial-sync */
{
    return setup_state_file("tutorial-sync");
}

static int run_git(const char *dir, const char *a1, const char *a2, const char *a3,
                   const char *a4, Buf *out)
{
    const char *words[] = { "git", "-C", dir, a1, a2, a3, a4 };
    StrVec argv = {0};
    for (size_t i = 0; i < sizeof words / sizeof words[0] && words[i]; i++)
        sv_push(&argv, xstrdup(words[i]));
    sv_push(&argv, NULL);
    int rc = hosts_run(argv.items, out);
    argv.len--;
    sv_free(&argv);
    return rc;
}

static char *in_dir(const char *dir, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, dir);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

/* The laptop: set up from the practice GitHub the first time, then synced
 * after `change` (a note's path and its new text, or NULL). As the laptop:
 * its commits and conflict copies say "laptop". */
static void laptop_sync(const char *rel, const char *text)
{
    char *sd = sync_dir();
    if (!sd)
        return;
    char *lap = in_dir(sd, "laptop"), *bare = in_dir(sd, "notes.git");
    char *gitdir = in_dir(lap, ".git");
    struct stat st;
    char msg[800];
    setenv("CNOTES_SYNC_HOST", "laptop", 1);
    if (stat(gitdir, &st) != 0) {
        cn_mkdir_parents(gitdir);
        sync_setup(lap, bare, msg, sizeof msg);
    }
    if (rel && text) {
        char *path = in_dir(lap, rel);
        char *had = read_file(path);
        if (!had || strcmp(had, text)) {
            cn_mkdir_parents(path);
            write_file_atomic(path, text, strlen(text));
        }
        free(had);
        free(path);
    }
    SyncResult r;
    sync_run(lap, &r);
    unsetenv("CNOTES_SYNC_HOST");
    free(gitdir);
    free(bare);
    free(lap);
    free(sd);
}

static void act_groceries(App *a)
{
    (void)a;
    char *sd = sync_dir();
    char *path = sd ? in_dir(sd, "laptop/Groceries.md") : NULL;
    laptop_sync(NULL, NULL);                /* (set up, and the notes it has now) */
    char *g = path ? read_file(path) : NULL;
    if (g && !strstr(g, "coffee beans")) {
        Buf b = {0};
        buf_adds(&b, g);
        if (b.len && b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, "- [ ] coffee beans (added on the laptop)\n");
        laptop_sync("Groceries.md", b.s);
        buf_free(&b);
    }
    free(g);
    free(path);
    free(sd);
}

static char *paint_here;                    /* Paint here when the laptop rewrote it */

static void act_paint(App *a)
{
    laptop_sync("Kitchen and bedroom/Paint.md",
                "---\ntags: [project/kitchen, project/bedroom]\n---\n# Paint\n\n"
                LAPTOP_MARK ": the kitchen, the bedroom and the hall.\n"
                "One 10-litre tin, and the 4-inch brush for all of it.\n");
    free(paint_here);
    char *p = in_dir(a->root, "Kitchen and bedroom/Paint.md");
    paint_here = read_file(p);
    free(p);
}

static int conflict_copy(const App *a)      /* Paint (conflict laptop ...) here */
{
    Buf d = {0};
    buf_adds(&d, a->root);
    buf_adds(&d, "/Kitchen and bedroom");
    DIR *dir = opendir(d.s);
    buf_free(&d);
    int found = 0;
    for (struct dirent *e; dir && !found && (e = readdir(dir));)
        found = !strncmp(e->d_name, "Paint (conflict laptop", 22);
    if (dir)
        closedir(dir);
    return found;
}

static int s_setup(const App *a, int ch)    /* the practice GitHub has the notes */
{
    (void)a, (void)ch;
    char *sd = sync_dir();
    char *ref = sd ? in_dir(sd, "notes.git/refs/heads/main") : NULL;
    struct stat st;
    int ok = ref && stat(ref, &st) == 0;
    free(ref);
    free(sd);
    return ok;
}

static int s_got(const App *a, int ch)
{
    (void)ch;
    return file_has(a, "Groceries.md", "coffee beans");
}

static int s_edited(const App *a, int ch)
{
    (void)ch;
    if (!paint_here || a->mode != MODE_NORMAL)
        return 0;
    char *p = in_dir(a->root, "Kitchen and bedroom/Paint.md");
    char *now = read_file(p);
    int ok = now && strcmp(now, paint_here) && !strstr(now, LAPTOP_MARK);
    free(now);
    free(p);
    return ok;
}

static int s_conflict(const App *a, int ch)
{
    (void)ch;
    return conflict_copy(a);
}

static int s_on_copy(const App *a, int ch)
{
    (void)ch;
    const Note *n = current(a);
    return normal(a) && n && !a->trashview && strstr(n->rel, "(conflict laptop") != NULL;
}

static int s_copy_gone(const App *a, int ch)
{
    (void)ch;
    return normal(a) && !conflict_copy(a);
}

static int s_sent(const App *a, int ch)     /* nothing waiting, and the remote has it all */
{
    (void)ch;
    Buf st = {0}, here = {0}, there = {0};
    int ok = run_git(a->root, "status", "--porcelain", NULL, NULL, &st) == 0 && st.len == 0 &&
             run_git(a->root, "rev-parse", "HEAD", NULL, NULL, &here) == 0 &&
             run_git(a->root, "rev-parse", "origin/main", NULL, NULL, &there) == 0 &&
             here.len && here.len == there.len && !memcmp(here.s, there.s, here.len);
    buf_free(&st);
    buf_free(&here);
    buf_free(&there);
    return ok && !conflict_copy(a);
}

static const char *const R40[] = { ".git/", ".gitignore", "Groceries.md",
                                   "Kitchen and bedroom/Paint.md", NULL };
static const Step L40[] = {
    { "`cnotes sync` keeps your vault the same on every computer, through a private git "
      "repository (on GitHub, say): it sends what changed here and brings in what changed "
      "elsewhere. This lesson brings its own: a practice GitHub on this computer, called "
      "practice:, and a second computer, a laptop, that the tutorial works for you.",
      NULL, 0, NULL, 0, NULL },
    { "Press `:`, type `sync setup " SYNC_URL "` and press `Enter`. It makes this vault a git "
      "repository and sends every note. (On your own computers: `:sync create notes` makes a "
      "private GitHub repository, or `:sync setup git@github.com:YOU/notes.git` uses one.)",
      s_setup, 2, NULL, 0, ":" },
    { "Set up, the status line says. The laptop is set up from the same repository, and "
      "someone there just added coffee beans to Groceries and synced. Bring that in here: "
      "press `:`, type `sync` and press `Enter`.", s_got, 2, NULL, 0, ":" },
    { "Received 1, it says. Go and look: press `o`, type `groceries` and press `Enter`; the "
      "laptop's line is at the bottom.", l_follow, 0, NULL, 0, "o Ctrl-P " MOVE },
    { "Now both computers change one note. The laptop just rewrote Paint and synced. Before "
      "you sync, change Paint here too: press `o`, type `paint`, `Enter`, then `e`, change "
      "any line, save and quit.", s_edited, 2, NULL, 0, "o Ctrl-P e " MOVE },
    { "Press `:`, type `sync` and press `Enter`.", s_conflict, 2, NULL, 0, ":" },
    { "Paint was changed on both computers. Your text stays in Paint; the laptop's is a note "
      "beside it, Paint (conflict laptop DATE): nothing is lost. Open it: press `o`, type "
      "`conflict` and press `Enter`.", s_on_copy, 0, NULL, 0, "o Ctrl-P " MOVE },
    { "Compare the two, and put in Paint what you want of the laptop's (`e` on Paint). Then "
      "delete the copy: with it on screen, press `D`, then `y`.", s_copy_gone, 2, NULL, 0,
      NULL },
    { "Press `:`, type `sync` and press `Enter`: what you kept, and the copy gone, go to the "
      "laptop too.", s_sent, 2, NULL, 0, ":" },
    { "That is sync. With `sync = on` in the settings, cnotes does it by itself: when it "
      "starts, after each edit, every ten minutes, and as you quit. `:sync status` says what "
      "waits to go. Press `Enter` to finish.", NULL, 0, NULL, 0, NULL },
};

/* What a step does when it comes up (the laptop's side, here): step_acts. */
static const struct {
    const Step *steps;
    int step;
    void (*act)(App *a);
} ACTS[] = {
    { L40, 2, act_groceries },
    { L40, 4, act_paint },
};

/* --- what the lessons need made, or running ------------------------------- */

static void write_if_missing(App *a, const char *rel, const char *text)
{
    if (has_file(a, rel))
        return;
    Buf b = {0};
    buf_adds(&b, a->root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    cn_mkdir_parents(b.s);
    write_file_atomic(b.s, text, strlen(text));
    buf_free(&b);
}

static void prep_practice(App *a)
{
    write_if_missing(a, "hosts/practice.md",
                     "---\nhost: practice\n---\n# practice\n\nThe pretend computer. Its "
                     "commands, for `!`:\n\n```sh\nuptime\nhostname\n```\n");
}

/* The lab's hosts (lesson 22 imports them; later lessons need them). */
static void prep_lab(App *a)
{
    if (has_file(a, "hosts/lab/r1.md"))
        return;
    char *exe = cn_self_exe();
    char *argv[] = { exe ? exe : (char[]){ "cnotes" }, (char[]){ "--vault" }, a->root,
                     (char[]){ "import" }, (char[]){ "csv" }, (char[]){ "files/devices.csv" },
                     (char[]){ "--folder" }, (char[]){ "lab" }, NULL };
    Buf out = {0};
    hosts_run_all(argv, &out);
    buf_free(&out);
    free(exe);
}

static pid_t env_spawn(char *const argv[], int in, int wait);

/* Writes `data` to a new pipe's write end and gives the read end. */
static int pipe_of(const char *data)
{
    int p[2];
    if (pipe(p) != 0)
        return -1;
    ssize_t w = write(p[1], data, strlen(data));    /* (small: fits the pipe) */
    (void)w;
    close(p[1]);
    return p[0];
}

/* A practice pass store, in the tutorial's own state: its own gpg key (no
 * passphrase), one password. This process (and what it runs) uses it. */
static void prep_pass(App *a)
{
    char *dir = setup_state_file("tutorial-pass");
    if (!dir)
        return;
    Buf g = {0}, st = {0};
    buf_adds(&g, dir);
    buf_adds(&g, "/gnupg");
    buf_adds(&st, dir);
    buf_adds(&st, "/store");
    cn_mkdir_parents(g.s);
    mkdir(dir, 0700);
    mkdir(g.s, 0700);
    setenv("GNUPGHOME", g.s, 1);
    setenv("PASSWORD_STORE_DIR", st.s, 1);
    Buf entry = {0};
    buf_adds(&entry, st.s);
    buf_adds(&entry, "/practice/locked.gpg");
    struct stat sb;
    if (stat(entry.s, &sb) != 0) {
        char *gen[] = { (char[]){ "gpg" }, (char[]){ "--batch" }, (char[]){ "--quiet" },
                        (char[]){ "--pinentry-mode" }, (char[]){ "loopback" },
                        (char[]){ "--passphrase" }, (char[]){ "" },
                        (char[]){ "--quick-gen-key" },
                        (char[]){ "cnotes tutorial <tutorial@cnotes.invalid>" },
                        (char[]){ "default" }, (char[]){ "default" }, (char[]){ "never" },
                        NULL };
        env_spawn(gen, -1, 1);
        char *init[] = { (char[]){ "pass" }, (char[]){ "init" },
                         (char[]){ "cnotes tutorial <tutorial@cnotes.invalid>" }, NULL };
        env_spawn(init, -1, 1);
        int in = pipe_of("practice-password-42\n");
        char *ins[] = { (char[]){ "pass" }, (char[]){ "insert" }, (char[]){ "-m" },
                        (char[]){ "practice/locked" }, NULL };
        env_spawn(ins, in, 1);
        if (in >= 0)
            close(in);
    }
    write_if_missing(a, "hosts/locked.md",
                     "---\nhost: practice\nsecret: pass:practice/locked\n---\n# locked\n\n"
                     "A host whose password is in a password manager. This note says where; "
                     "the password itself is never here.\n");
    buf_free(&entry);
    buf_free(&g);
    buf_free(&st);
    free(dir);
}

/* The practice shop: its notes, and its database made from files/shop.sql. */
static void prep_shop(App *a)
{
    write_if_missing(a, "hosts/shop-db.md",
                     "---\nprotocol: sqlite\nfile: files/shop.db\nsnapshot: schema\n---\n"
                     "# shop-db\n\nThe practice shop's database. Read-only: a database's note "
                     "is, unless it says readonly: off.\n\n```sql\nselect count(*) from "
                     "orders;\n```\n");
    write_if_missing(a, "hosts/shop-db-admin.md",
                     "---\nprotocol: sqlite\nfile: files/shop.db\nreadonly: off\n---\n"
                     "# shop-db-admin\n\nThe same database, for changes (--write).\n");
    if (has_file(a, "files/shop.db"))
        return;
    Buf sql = {0}, db = {0};
    buf_adds(&sql, a->root);
    buf_adds(&sql, "/files/shop.sql");
    buf_adds(&db, a->root);
    buf_adds(&db, "/files/shop.db");
    int in = open(sql.s, O_RDONLY);
    if (in >= 0) {
        char *argv[] = { (char[]){ "sqlite3" }, db.s, NULL };
        env_spawn(argv, in, 1);
        close(in);
    }
    buf_free(&sql);
    buf_free(&db);
}

/* The practice GitHub, and this vault ready for it: practice: is its address
 * (git's url.insteadOf, in this vault's repository only). A vault that is not
 * a repository yet (the lesson from its start) starts both afresh. */
static void prep_sync(App *a)
{
    char *sd = sync_dir();
    if (!sd)
        return;
    char *gitdir = in_dir(a->root, ".git"), *bare = in_dir(sd, "notes.git");
    struct stat st;
    if (stat(gitdir, &st) != 0) {
        char *rm[] = { "rm", "-rf", sd, NULL };
        hosts_run(rm, NULL);
        run_git(a->root, "init", "-q", NULL, NULL, NULL);
        run_git(a->root, "symbolic-ref", "HEAD", "refs/heads/main", NULL, NULL);
    }
    char *head = in_dir(bare, "HEAD");
    if (stat(head, &st) != 0) {
        cn_mkdir_parents(head);
        char *init[] = { "git", "init", "-q", "--bare", bare, NULL };
        hosts_run(init, NULL);
        run_git(bare, "symbolic-ref", "HEAD", "refs/heads/main", NULL, NULL);
    }
    Buf base = {0};
    buf_adds(&base, sd);
    buf_adds(&base, "/");
    Buf key = {0};
    buf_adds(&key, "url.");
    buf_adds(&key, base.s);
    buf_adds(&key, ".insteadOf");
    run_git(a->root, "config", key.s, "practice:", NULL, NULL);
    buf_free(&key);
    buf_free(&base);
    free(head);
    free(bare);
    free(gitdir);
    free(sd);
}

static void prep_tls(App *a)
{
    write_if_missing(a, "hosts/tls-practice.md",
                     "---\nhost: 127.0.0.1\ncert: 47443\n---\n# tls-practice\n\nA practice "
                     "web server on this computer, for cnotes certs.\n");
}

#define LESSON(t, ch, needs, reset, guide, learn, s) \
    { t, ch, needs, reset, guide, learn, NULL, ENV_NONE, NULL, s, sizeof s / sizeof s[0] }
#define ADMIN(sec, t, ch, needs, reset, env, prep, learn, s) \
    { t, ch, needs, reset, 0, learn, sec, env, prep, s, sizeof s / sizeof s[0] }
static const Lesson LESSONS[] = {
    LESSON("Moving around", "Guide/00 Welcome.md", NULL, NULL, 0,
           "`j` `k` `g` `G` to move, `Tab` between panes, `?` every key", L1),
    LESSON("Reading a note", "Guide/04 Your first note.md", NULL, NULL, 0,
           "`\xE2\x86\x92` into a note, `v` select, `y` copy, `z` full screen, `\xE2\x86\x90` back",
           L2),
    LESSON("Your first note", "Guide/04 Your first note.md", NULL, R3, 0,
           "`n` new, `e` edit, `R` rename, `D` delete, `u` undo", L3),
    LESSON("Links", "Guide/05 Link two notes.md", NULL, NULL, 0,
           "the Links and Backlinks panes, `Backspace` back, `]` forward, `Y` copy a link", L4),
    LESSON("Finding things", "Guide/07 Finding things.md", NULL, NULL, 0,
           "`o` by name, `/` by the words inside, `#tag`, `t` every tag", L5),
    LESSON("Tags and properties", "Guide/06 Tags and properties.md", NULL, NULL, 0,
           "properties, `p` every property, tags in properties", L6),
    LESSON("A web of notes", "Guide/05 Link two notes.md", NULL, RW, 0,
           "links to headings and lines, Backlinks, `L` link a mention, a link before its note",
           LW),
    LESSON("Tags and searches together", "Guide/07 Finding things.md", NULL, NULL, 0,
           "nested #tags, a search of tags, properties and tasks at once", LG),
    LESSON("Daily notes", "Guide/08 Daily notes.md", NULL, NULL, 0, "`d` today's note", L7),
    LESSON("Tasks", "Guide/09 Tasks and reminders.md", NULL, R8, 0,
           "`a` every open task, `x` tick one off", L8),
    LESSON("Templates", "Guide/10 Templates.md", NULL, R9, 0, "`N` a note from a template", L9),
    LESSON("Folders and the trash", "Guide/11 Folders, renaming and deleting.md", NULL, R10, 0,
           "folders, `D` delete, `T` the trash, putting a note back", L10),
    LESSON("Settings", "Guide/12 Settings.md", NULL, NULL, 0,
           "the config file, `#` line numbers", L11),
    LESSON("A terminal beside your notes", "Guide/15 Notes while you SSH.md", "tmux", NULL, 0,
           "`$` a shell beside your notes", L12),
    LESSON("Scripts and Obsidian", "Guide/13 Using cnotes from scripts.md", NULL, NULL, 1,
           "the commands, `:` inside cnotes, `:subnet`, the cheat sheet", L13),
    LESSON("Sessions", "Guide/15 Notes while you SSH.md", "tmux", R14, 0,
           "`S` sessions, `n` a new one, `C` connect", L14),
    LESSON("The guide is yours", "Start here.md", NULL, NULL, 1,
           "Start here: the guide, a note per chapter", L15),
    ADMIN("Sessions and protocols", "Every kind of session", "Guide/15 Notes while you SSH.md",
          NULL, R16, ENV_NONE, NULL,
          "session notes for ssh, telnet, serial, RDP and VNC, `:connect --dry-run`", L16),
    ADMIN(NULL, "Inside a session", "Guide/15 Notes while you SSH.md", "tmux", R17, ENV_NONE,
          prep_practice, "`C` connect, `c` capture the screen, `!` send a note's commands",
          L17),
    ADMIN("Running commands", "Commands on this computer", "Guide/15 Notes while you SSH.md",
          NULL, R18, ENV_NONE, NULL, "`!` with no session, `Ctrl-C` to stop, the output kept",
          L18),
    ADMIN(NULL, "Runbooks, step by step", "Guide/15 Notes while you SSH.md", NULL, R18,
          ENV_NONE, NULL, "`:runbook`: `y` run, `s` skip, `Esc` stop, the run recorded", L19),
    ADMIN("Your fleet", "Your inventory", "Guide/15 Notes while you SSH.md", NULL, R20,
          ENV_NONE, NULL, "`:import csv`, \xE2\x96\xB2 up in `S`, `:inventory`, warranty tasks",
          L20),
    ADMIN(NULL, "Many hosts at once", "Guide/15 Notes while you SSH.md", NULL, R21, ENV_NONE,
          prep_lab, "`:fanout`, `:backup`, `:backup-diff`", L21),
    ADMIN(NULL, "Snapshots", "Guide/15 Notes while you SSH.md", NULL, R22, ENV_NONE, prep_lab,
          "`:snapshot`, `:snapshot-diff`", L22),
    ADMIN("Network tools", "Subnets and sweeps", "Guide/15 Notes while you SSH.md", NULL, R23,
          ENV_SCAN, NULL, "`:subnet --split`, `:scan`, `--add`", L23),
    ADMIN(NULL, "Certificates", "Guide/15 Notes while you SSH.md", "openssl", R24, ENV_TLS,
          prep_tls, "`:certs`, renewal tasks", L24),
    ADMIN("The help desk", "A work log and tickets", "Guide/08 Daily notes.md", NULL, R25,
          ENV_NONE, NULL, "`:log`, `:ticket`, `--spent`, `--copy`, `--close`, `:tickets`", L25),
    ADMIN(NULL, "Snippets", "Guide/10 Templates.md", NULL, NULL, ENV_NONE, NULL,
          "`:snip`: canned replies with blanks", L26),
    ADMIN("On a schedule", "Every night, by itself", "Guide/15 Notes while you SSH.md", NULL,
          NULL, ENV_NONE, NULL, "cron lines for backups, snapshots, certs and status", L27),
    ADMIN("Spreadsheets and reports", "Your inventory as a spreadsheet",
          "Guide/15 Notes while you SSH.md", NULL, R28, ENV_NONE, prep_lab,
          "`--xlsx` on any list, `:inventory --template`", L28),
    ADMIN(NULL, "From Excel back to notes", "Guide/15 Notes while you SSH.md", NULL, R29,
          ENV_NONE, prep_lab, "`:import csv --replace`, `--dry-run`, the round trip", L29),
    ADMIN(NULL, "Tables, reports, timesheets", "Guide/15 Notes while you SSH.md", NULL, R30,
          ENV_NONE, prep_lab, "`:table`, `:report --xlsx`, `:timesheet`", L30),
    ADMIN("Databases", "A database's note", "Guide/15 Notes while you SSH.md", "sqlite3", R31,
          ENV_NONE, prep_shop, "database notes, `:sql`, `--save`, read-only", L31),
    ADMIN(NULL, "Tables as notes", "Guide/15 Notes while you SSH.md", "sqlite3", R32, ENV_NONE,
          prep_shop, "`:import schema`, foreign keys as links", L32),
    ADMIN(NULL, "When the schema changes", "Guide/15 Notes while you SSH.md", "sqlite3", R33,
          ENV_NONE, prep_shop, "`:snapshot` of a schema, `--write`, `:snapshot-diff`", L33),
    ADMIN("Shift tools", "Passwords stay in your manager", "Guide/15 Notes while you SSH.md",
          "pass", R36, ENV_NONE, prep_pass, "`secret:`, `:secret --check`, logins by askpass",
          L36),
    ADMIN(NULL, "The handoff", "Guide/08 Daily notes.md", NULL, R37, ENV_NONE, prep_lab,
          "`:handoff`, `--save`", L37),
    ADMIN(NULL, "A change, recorded", "Guide/15 Notes while you SSH.md", NULL, R38, ENV_NONE,
          prep_lab, "`:change ID HOSTS`, `--close`, the diff", L38),
    ADMIN(NULL, "Publish a folder", "Guide/05 Link two notes.md", NULL, R39, ENV_NONE, NULL,
          "`:publish FOLDER --to DIR`, `publish: false`", L39),
    ADMIN("Everywhere", "Your notes on every computer", "Guide/14 Using it with Obsidian.md",
          "git", R40, ENV_NONE, prep_sync,
          "`:sync setup`, `:sync`, a second computer, a conflict and its copy", L40),
};
#define NLESSONS ((int)(sizeof LESSONS / sizeof LESSONS[0]))
_Static_assert(sizeof LESSONS / sizeof LESSONS[0] <= 64, "the done mask is 64 bits");

/* The lessons on now: the tutorial's, or a course's (course_build). */
static const Lesson *LS = LESSONS;
static int NL = NLESSONS;

/* --- the tutorial's state ------------------------------------------------ */

static struct {
    int on;                 /* the box is showing */
    TutorialProgress p;     /* lesson, step (== nsteps: the lesson is done), done */
    int menu, msel;         /* Ctrl-T's menu */
    int missing;            /* the lesson's program is not installed */
    char said[160];         /* a word from the tutorial itself */
    int tick;               /* a step was just done: a check mark, till the next key */
    int misses;             /* keys since the step began that did not belong to it */
    char oops[200];         /* what the last key that did not belong did, till the next */
    int leaving;            /* q: "leave the tutorial?" asked */
    int mode_was;           /* the mode before this key (tut_before) */
    int moved;              /* this key already moved the step on (tut_before) */
} T;
static App *TA;             /* the App the box is about (tut_text_rows) */

/* --- a course (cnotes course): a pack's lessons in this box ----------------
 * Its steps are checked on its lab: the check runs apart (course.c) about
 * every few seconds while the step is up, at the idle ticks, and the step
 * goes on when it passes. What each check saw goes in records/. */

static int course_done(const App *a, int ch);

static struct {
    int on;
    Course c;
    Lesson *ls;
    Step *steps;
    StrVec own;             /* strings the lessons point at */
    char env[PATH_MAX + 40];
    char boot[40];          /* the host's boot id when a rebooted step began */
    CourseRun run;
    int running, reading_boot;
    int for_l, for_s;       /* the step the rest is about */
    int passed;
    time_t next;            /* when to check again */
    char last[260];         /* what the last check said, if it did not pass */
    unsigned help;          /* help shown for this step: 1 its hint, 3 its solution too */
    int up;                 /* its host answered the last check: 1, did not: 0, not known: -1 */
    int dirty;              /* the course's notes to write again (a lesson done) */
} K = { .for_l = -1, .up = -1, .run = { .pid = -1, .fd = -1 } };

static const char *own(char *s)
{
    sv_push(&K.own, s);
    return s;
}

/* The course's lessons as the box's: a card (the lesson's intro), then a
 * step each, checked by course_done. */
static void course_build(void)
{
    size_t total = 0;
    for (size_t i = 0; i < K.c.nlessons; i++)
        total += K.c.lessons[i].nsteps + 1;
    K.ls = xmalloc(K.c.nlessons * sizeof *K.ls);
    K.steps = xmalloc(total * sizeof *K.steps);
    Step *st = K.steps;
    for (size_t i = 0; i < K.c.nlessons; i++) {
        const CourseLesson *cl = &K.c.lessons[i];
        Step *first = st;
        *st++ = (Step){ cl->intro, NULL, 0, NULL, 0, NULL };
        for (size_t k = 0; k < cl->nsteps; k++) {
            int checked = cl->steps[k].kind != CHECK_NONE;
            *st++ = (Step){ cl->steps[k].say, checked ? course_done : NULL, checked ? 2 : 0,
                            NULL, 0, NULL };
        }
        K.ls[i] = (Lesson){ cl->title, own(course_note_rel(&K.c, i, "Lessons")), cl->needs,
                            NULL, 1, cl->learn, cl->section, ENV_NONE, NULL, first,
                            (int)cl->nsteps + 1 };
    }
}

/* --- the lab's drawing (M) ------------------------------------------------
 * A course with diagram: shows what that script prints over the screen,
 * run again every two seconds while it is up, so links going up and down
 * show as they happen. The script's colours (SGR 31 red, 32 green, 33
 * yellow, 1 bold) become the screen's; anything else in it is dropped. */

static struct {
    int on;
    CourseRun run;
    int running;
    char *text;             /* what it printed last (with its colours) */
    time_t next;
    int top;                /* the first line shown */
} DG = { .run = { .pid = -1, .fd = -1 } };

static void diagram_close(void)
{
    if (DG.running)
        course_run_stop(&DG.run);
    DG.running = 0;
    DG.on = 0;
    free(DG.text);
    DG.text = NULL;
}

static int diagram_tick(void)
{
    if (!DG.on || !K.on || !K.c.diagram)
        return 0;
    int changed = 0;
    if (DG.running) {
        int st = -1;
        if (course_run_poll(&DG.run, 0, &st)) {
            DG.running = 0;
            free(DG.text);
            if (st == 0) {
                DG.text = buf_take(&DG.run.out);
            } else {
                char m[200];
                snprintf(m, sizeof m, "(%s %s)\n", K.c.diagram,
                         st == -2 ? "took too long" : "did not work: is the lab running?");
                DG.text = xstrdup(m);
            }
            buf_free(&DG.run.out);
            DG.next = time(NULL) + 2;
            changed = 1;
        }
    } else if (time(NULL) >= DG.next) {
        char *argv[] = { K.c.diagram, NULL };
        if (course_run_start(&DG.run, argv, K.c.dir, NULL, 10) == 0)
            DG.running = 1;
        else
            DG.next = time(NULL) + 2;
    }
    return changed;
}

static int diagram_key(int ch)
{
    if (ch == ERR || ch == KEY_RESIZE || ch == KEY_MOUSE)
        return 1;
    if (ch == 'q' || ch == 27 || ch == 'M') {
        diagram_close();
    } else if (ch == 'j' || ch == KEY_DOWN) {
        DG.top++;
    } else if ((ch == 'k' || ch == KEY_UP) && DG.top > 0) {
        DG.top--;
    } else if (ch == 'g' || ch == KEY_HOME) {
        DG.top = 0;
    }
    return 1;
}

/* An SGR sequence's parameters to an attribute. */
static attr_t sgr_attr(const char *p, size_t n, attr_t cur)
{
    char tmp[64];
    snprintf(tmp, sizeof tmp, "%.*s", (int)(n < 63 ? n : 63), p);
    if (!*tmp)
        return A_NORMAL;
    for (char *t = strtok(tmp, ";"); t; t = strtok(NULL, ";")) {
        int v = atoi(t);
        if (v == 0)
            cur = A_NORMAL;
        else if (v == 1)
            cur |= A_BOLD;
        else if (v == 2)
            cur |= A_DIM;
        else if (v == 31)
            cur = (cur & ~A_COLOR) | (g_color ? COLOR_PAIR(CP_MISSING) : A_REVERSE);
        else if (v == 32)
            cur = (cur & ~A_COLOR) | (g_color ? COLOR_PAIR(CP_CODE) : 0);
        else if (v == 33)
            cur = (cur & ~A_COLOR) | (g_color ? COLOR_PAIR(CP_HEAD) : A_UNDERLINE);
        else if (v == 39 || v == 22)
            cur &= v == 39 ? ~(attr_t)A_COLOR : ~(attr_t)(A_BOLD | A_DIM);
    }
    return cur;
}

static void diagram_draw(int rows, int cols)
{
    if (rows < 4 || cols < 20)
        return;
    attron(A_BOLD);
    mvhline(0, 0, ' ', cols);
    mvaddstr(0, 1, "The lab, now");
    attroff(A_BOLD);
    const char *keys = g_color ? "green: up \xC2\xB7 red: down \xC2\xB7 j k scroll \xC2\xB7 q closes "
                               : "reverse: down \xC2\xB7 j k scroll \xC2\xB7 q closes ";
    attron(A_DIM);
    if ((int)strlen(keys) < cols - 16)
        mvaddstr(0, cols - (int)strlen(keys) - 1, keys);
    attroff(A_DIM);
    const char *p = DG.text ? DG.text : "(drawing it...)\n";
    int line = 0, y = 1;
    for (int k = 1; k < rows; k++) {
        move(k, 0);
        clrtoeol();
    }
    while (*p && y < rows) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (line >= DG.top) {
            attr_t at = A_NORMAL;
            int x = 1;
            move(y, x);
            for (size_t i = 0; i < len && x < cols - 1; ) {
                if (p[i] == 27 && i + 1 < len && p[i + 1] == '[') {
                    size_t j = i + 2;
                    while (j < len && (isdigit((unsigned char)p[j]) || p[j] == ';'))
                        j++;
                    if (j < len && p[j] == 'm')
                        at = sgr_attr(p + i + 2, j - i - 2, at);
                    i = j < len ? j + 1 : len;
                    continue;
                }
                if ((unsigned char)p[i] < 32) {
                    i++;
                    continue;
                }
                size_t cl = 1;                  /* (a whole UTF-8 character) */
                while (i + cl < len && ((unsigned char)p[i + cl] & 0xC0) == 0x80)
                    cl++;
                attrset(at);
                addnstr(p + i, (int)cl);
                attrset(A_NORMAL);
                i += cl;
                x++;
            }
            y++;
        }
        line++;
        p = e ? e + 1 : p + len;
    }
    if (DG.top > 0 && DG.top >= line)
        DG.top = line > 0 ? line - 1 : 0;
}

static void course_drop(void)
{
    diagram_close();
    course_run_stop(&K.run);
    K.running = 0;
    free(K.ls);
    free(K.steps);
    sv_free(&K.own);
    course_free(&K.c);
    K.ls = NULL;
    K.steps = NULL;
    K.on = 0;
}

/* --- what runs on this computer for a lesson ------------------------------
 * A child that lives as long as the lesson: it reads a pipe from cnotes, and
 * when that closes (the lesson changed, cnotes ended or crashed) it stops what
 * it started and ends. */

static struct {
    int kind;
    pid_t pid;
    int fd;                 /* the pipe's end cnotes keeps; closing it stops it */
} E = { ENV_NONE, -1, -1 };

static void env_stop(void)
{
    if (E.fd >= 0)
        close(E.fd);
    if (E.pid > 0)
        while (waitpid(E.pid, NULL, 0) < 0 && errno == EINTR)
            ;
    E.fd = E.pid = -1;
    E.kind = ENV_NONE;
}

static int listen_on(int port)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0)
        return -1;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)port);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(s, 8) != 0) {
        close(s);
        return -1;
    }
    return s;
}

/* Runs argv with stdin from `in` (-1: /dev/null), stdout and stderr to
 * /dev/null; returns its pid (wait: its exit status, -1 if it failed). */
static pid_t env_spawn(char *const argv[], int in, int wait)
{
    pid_t pid = fork();
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul < 0)
            _exit(127);
        if (dup2(in >= 0 ? in : nul, 0) < 0 || dup2(nul, 1) < 0 || dup2(nul, 2) < 0)
            _exit(127);
        execvp(argv[0], argv);
        _exit(127);
    }
    if (pid < 0 || !wait)
        return pid;
    int st = 0;
    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            return -1;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0 ? 0 : -1;
}

/* The practice TLS server: a certificate that ends in 20 days, made now. */
static pid_t env_tls(int *hold)
{
    char *crt = setup_state_file("tls-practice.crt"), *key = setup_state_file("tls-practice.key");
    pid_t pid = -1;
    if (crt && key) {
        char *req[] = { (char[]){ "openssl" }, (char[]){ "req" }, (char[]){ "-x509" },
                        (char[]){ "-newkey" }, (char[]){ "rsa:2048" }, (char[]){ "-nodes" },
                        (char[]){ "-days" }, (char[]){ "20" }, (char[]){ "-subj" },
                        (char[]){ "/CN=tls-practice" }, (char[]){ "-keyout" }, key,
                        (char[]){ "-out" }, crt, NULL };
        int p[2];
        if (env_spawn(req, -1, 1) == 0 && pipe(p) == 0) {
            char port[16];
            snprintf(port, sizeof port, "%d", TLS_PORT);
            char *srv[] = { (char[]){ "openssl" }, (char[]){ "s_server" }, (char[]){ "-quiet" },
                            (char[]){ "-accept" }, port, (char[]){ "-cert" }, crt,
                            (char[]){ "-key" }, key, NULL };
            pid = env_spawn(srv, p[0], 0);  /* (its stdin stays open: it would end at EOF) */
            close(p[0]);
            *hold = p[1];
        }
    }
    free(crt);
    free(key);
    return pid;
}

static void env_child(int kind, int rd)
{
    signal(SIGINT, SIG_IGN);                /* (Ctrl-C in a `!` run is not for it) */
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTERM, SIG_DFL);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_DFL);
    setpgid(0, 0);
    int lis = -1, hold = -1;
    pid_t srv = -1;
    if (kind == ENV_SCAN)
        lis = listen_on(SCAN_PORT);
    else if (kind == ENV_TLS)
        srv = env_tls(&hold);
    for (;;) {
        struct pollfd pf[2] = { { rd, POLLIN, 0 }, { lis, POLLIN, 0 } };
        int n = poll(pf, lis >= 0 ? 2 : 1, -1);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 || pf[0].revents)
            break;                          /* cnotes closed its end */
        if (lis >= 0 && (pf[1].revents & POLLIN)) {
            int c = accept(lis, NULL, NULL);
            if (c >= 0)
                close(c);
        }
    }
    if (srv > 0) {
        kill(srv, SIGTERM);
        waitpid(srv, NULL, 0);
    }
    if (hold >= 0)
        close(hold);
    if (lis >= 0)
        close(lis);
    _exit(0);
}

static void env_start(int kind)
{
    if (kind == E.kind && E.pid > 0)
        return;
    env_stop();
    if (kind == ENV_NONE)
        return;
    int p[2];
    if (pipe(p) != 0)
        return;
    pid_t pid = fork();
    if (pid == 0) {
        close(p[1]);
        env_child(kind, p[0]);
    }
    close(p[0]);
    if (pid < 0) {
        close(p[1]);
        return;
    }
    fcntl(p[1], F_SETFD, FD_CLOEXEC);       /* (not for what cnotes starts) */
    E.kind = kind;
    E.pid = pid;
    E.fd = p[1];
}

void tut_end(void)
{
    env_stop();
    if (K.on)
        course_drop();
}

/* What the lesson needs: its notes made, its listeners running. */
static void lesson_ready(App *a)
{
    const Lesson *l = T.p.lesson < NL ? &LS[T.p.lesson] : NULL;
    int made = 0;
    if (l && l->prep && !T.missing) {
        l->prep(a);
        made = 1;
    }
    env_start(T.on && l && !T.missing ? l->env : ENV_NONE);
    if (made)
        reload(a, NULL);
}

#define STUCK 3             /* keys that did not belong: the box offers a way on */
#define GUIDE_DIR "Guide/"  /* left out of the list, except in lessons about it */

static const char *const course_finished =
    "That is the course, every lesson of it. What each check saw is in records/: your notes of "
    "it. `Enter` closes this box.";

static const char *const tut_finished =
    "That is the tutorial, every lesson of it. The guide's chapters are notes here (Start "
    "here lists them); cnotes guide opens them any time. `Enter` closes this box.";

static void tut_rows(void)
{
    g_tut_rows = T.on;
}

static void save(void)
{
    if (K.on) {
        CourseProgress p = { T.p.lesson, T.p.step, T.p.done, "" };
        snprintf(p.boot, sizeof p.boot, "%s", K.boot);
        course_progress_save(&K.c, &p);
        return;
    }
    tutorial_save(&T.p);
}

static void load(void)
{
    if (K.on) {
        CourseProgress p;
        course_progress_load(&K.c, &p);
        T.p.lesson = p.lesson;
        T.p.step = p.step;
        T.p.done = p.done;
        snprintf(K.boot, sizeof K.boot, "%s", p.boot);
        return;
    }
    tutorial_load(&T.p);
}

/* The course's step now, or NULL. */
static const CourseStep *cstep(void)
{
    if (!K.on || T.p.lesson < 0 || T.p.lesson >= NL || T.p.step < 1 ||
        T.p.step > (int)K.c.lessons[T.p.lesson].nsteps)
        return NULL;
    return &K.c.lessons[T.p.lesson].steps[T.p.step - 1];
}

static int course_done(const App *a, int ch)
{
    (void)a;
    (void)ch;
    return K.on && K.passed && K.for_l == T.p.lesson && K.for_s == T.p.step;
}

/* Runs argv with the terminal (its output shown), its input `input` (or
 * none), in the pack's folder: its exit status. */
static int run_shown(StrVec *argv, const char *input)
{
    sv_push(argv, NULL);
    int rc = -1;
    if (input) {                            /* (a script: through a pipe) */
        CourseRun r;
        if (course_run_start(&r, argv->items, K.c.dir, input, 600) == 0) {
            int st;
            course_run_poll(&r, 1, &st);
            fwrite(r.out.s ? r.out.s : "", 1, r.out.len, stdout);
            buf_free(&r.out);
            rc = st;
        }
    } else {
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0) {
            if (chdir(K.c.dir) != 0)
                _exit(126);
            execvp(argv->items[0], argv->items);
            _exit(127);
        }
        int status = 0;
        if (pid > 0 && cn_waitpid(pid, &status) == pid && WIFEXITED(status))
            rc = WEXITSTATUS(status);
    }
    argv->len--;
    return rc;
}

/* A lesson's starting point: its lab reset here, then its setup on its
 * host, with the terminal (they may take a while, and say what they do). */
static void course_prepare(App *a, const CourseLesson *cl)
{
    StrVec reset = {0}, setup = {0};
    int has_reset = course_reset_argv(&K.c, cl, &reset) == 0;
    int has_setup = course_setup_argv(&K.c, cl, a->set->ssh_command, &setup) == 0;
    if (!has_reset && !has_setup)
        return;
    if (has_reset && !a->set->local_run) {
        snprintf(T.said, sizeof T.said, "This lesson starts from a clean lab (`%s %s`), and "
                 "local_run is off here: reset it yourself, then `Enter`.", K.c.reset, cl->lab);
        has_reset = 0;
    }
    if (has_setup && !(a->set->protocols & (1 << PROTO_SSH))) {
        snprintf(T.said, sizeof T.said, "This lesson sets %s up over ssh, which is turned off "
                 "here.", cl->setup_host);
        has_setup = 0;
    }
    if (has_reset || has_setup) {
        def_prog_mode();
        endwin();
        int ok = 1;
        if (has_reset) {
            printf("\nThe lab, back to the start of this lesson:  %s %s\n\n", K.c.reset, cl->lab);
            ok = run_shown(&reset, NULL) == 0;
            if (!ok)
                printf("\nThe reset did not work: the lab may not be as the lesson expects.\n");
        }
        if (has_setup && ok) {
            printf("\nSetting %s up for this lesson...\n", cl->setup_host);
            int st = run_shown(&setup, cl->setup);
            ok = st == 0;
            if (!ok)
                printf("\nThe setup did not work (%s): is %s up? `r` in the lesson menu "
                       "tries again.\n", st == 255 ? "ssh could not connect" : "it failed",
                       cl->setup_host);
        }
        printf("\n%sPress Enter to go back to the lesson.", ok ? "Done. " : "");
        fflush(stdout);
        int ch;
        while ((ch = getchar()) != EOF && ch != '\n')
            ;
        reset_prog_mode();
        clearok(stdscr, TRUE);
        refresh();
    }
    sv_free(&reset);
    sv_free(&setup);
}

/* The course's notes written again (solutions as far as they are shown),
 * the list reloaded, `sel` (a note's rel, without .md) selected if given. */
static void course_notes(App *a, const char *sel)
{
    course_write_vault(&K.c, a->root, 0);
    const Note *n = current(a);
    char keep[600];
    snprintf(keep, sizeof keep, "%s", n ? n->rel : "");
    reload(a, keep[0] ? keep : NULL);
    long idx;
    if (sel && (idx = vault_find_rel(&a->vault, sel)) >= 0)
        select_note(a, (size_t)idx);
}

/* `h`: the step's hint, then its solution, in the lesson's Solutions note
 * (opened); kept in the history, so the record says it. */
static void course_help(App *a)
{
    const CourseStep *cs = cstep();
    if (!cs)
        return;
    if (K.for_l != T.p.lesson || K.for_s != T.p.step) {    /* (a step just begun: its help) */
        CourseHistory h;
        course_history_load(&K.c, &h);
        char *key = course_lesson_key(&K.c.lessons[T.p.lesson]);
        K.help = course_step_help(&h, key, cs->heading);
        free(key);
        course_history_free(&h);
    }
    const char *hint = course_step_hint(cs);
    unsigned want = !(K.help & 1u) && hint ? 1u : 3u;
    if (want == 3u && !cs->solution) {
        snprintf(T.oops, sizeof T.oops, "This step has %s.", hint ? "no solution to show: "
                 "only its hint" : "no hint or solution to show");
        return;
    }
    if ((K.help & want) == want)
        return;
    K.help |= want;
    char *key = course_lesson_key(&K.c.lessons[T.p.lesson]);
    course_history_add(&K.c, "help", key, cs->heading, want == 3u ? "solution" : "hint");
    free(key);
    char *rel = course_note_rel(&K.c, (size_t)T.p.lesson, "Solutions");
    rel[strlen(rel) - 3] = '\0';
    course_notes(a, rel);
    free(rel);
}

/* What a check printed, kept in the lesson's record. */
static void course_record(App *a, const CourseStep *cs, const char *out)
{
    char *rel = course_note_rel(&K.c, (size_t)T.p.lesson, "records");
    Buf path = {0};
    buf_adds(&path, a->root);
    buf_adds(&path, "/");
    buf_adds(&path, rel);
    char *had = read_file(path.s);
    Buf b = {0};
    if (had) {
        buf_adds(&b, had);
    } else {
        buf_adds(&b, "# Record: ");
        buf_adds(&b, K.c.lessons[T.p.lesson].title);
        buf_adds(&b, "\n\nEach step as its check saw it, when it passed.\n");
    }
    char when[40];
    time_t now = cn_now();
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime(&now));
    buf_adds(&b, "\n## ");
    buf_adds(&b, when);
    buf_adds(&b, " \xC2\xB7 ");
    buf_adds(&b, cs->heading);
    buf_adds(&b, (K.help & 2u) ? " (from the solution)" : K.help ? " (with a hint)" : "");
    buf_adds(&b, "\n\n");
    if (out && *out) {
        buf_adds(&b, "```\n");
        int lines = 0;
        for (const char *p = out; *p && lines < 30; p++) {
            unsigned char ch = (unsigned char)*p;
            if (ch == '\n')
                lines++;
            if (ch == '`')
                ch = '\'';                  /* (no fence ends early) */
            if (ch >= 32 || ch == '\n' || ch == '\t')
                buf_add(&b, (const char *)&ch, 1);
        }
        if (b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, "```\n");
    } else {
        buf_adds(&b, "Passed.\n");
    }
    cn_mkdir_parents(path.s);
    write_file_atomic(path.s, b.s, b.len);
    const Note *n = current(a);
    char keep[600];
    snprintf(keep, sizeof keep, "%s", n ? n->rel : "");
    reload(a, keep[0] ? keep : NULL);
    free(had);
    buf_free(&b);
    buf_free(&path);
    free(rel);
}

/* A folder for ssh's kept connection: $XDG_RUNTIME_DIR, if there is one. */
static const char *control_dir(void)
{
    const char *d = getenv("XDG_RUNTIME_DIR");
    struct stat st;
    return d && *d && stat(d, &st) == 0 && S_ISDIR(st.st_mode) ? d : NULL;
}

/* At an idle tick: the step's check, run again if it is time, or its
 * answer if it has one. 1: the box changed. */
static int course_tick(App *a)
{
    const CourseStep *cs = cstep();
    if (!cs || cs->kind == CHECK_NONE || T.missing) {
        if (K.running) {
            course_run_stop(&K.run);
            K.running = 0;
        }
        return 0;
    }
    if (K.for_l != T.p.lesson || K.for_s != T.p.step) {    /* a new step */
        course_run_stop(&K.run);
        K.running = K.passed = 0;
        K.next = 0;
        K.last[0] = '\0';
        K.for_l = T.p.lesson;
        K.for_s = T.p.step;
        K.up = -1;                          /* (its check may run elsewhere) */
        CourseHistory h;
        course_history_load(&K.c, &h);
        char *key = course_lesson_key(&K.c.lessons[T.p.lesson]);
        K.help = course_step_help(&h, key, cs->heading);
        free(key);
        course_history_free(&h);
    }
    if (K.passed)
        return 0;
    time_t now = time(NULL);
    if (K.running) {
        int st;
        if (!course_run_poll(&K.run, 0, &st))
            return 0;
        K.running = 0;
        char first[160];
        const char *o = K.run.out.s ? K.run.out.s : "";
        snprintf(first, sizeof first, "%.*s", (int)strcspn(o, "\r\n"), o);
        for (char *p = first; *p; p++)
            if (*p == '`' || (unsigned char)*p < 32)
                *p = '\'';
        if (K.reading_boot) {
            K.reading_boot = 0;
            if (st == 0 && course_is_boot_id(first)) {
                snprintf(K.boot, sizeof K.boot, "%.36s", first);   /* (checked: <= 36) */
                save();
                K.next = now;
                K.up = 1;
            } else {
                K.up = 0;
                snprintf(K.last, sizeof K.last, "%s does not answer yet%s%s", cs->host,
                         first[0] ? ": " : "", first);
                K.next = now + 5;
            }
        } else if (st == 0) {
            K.passed = 1;
            K.up = 1;
            char *shown = course_untraced(o);
            course_record(a, cs, shown);
            free(shown);
            char *key = course_lesson_key(&K.c.lessons[T.p.lesson]);
            course_history_add(&K.c, "step", key, cs->heading,
                               (K.help & 2u) ? "solution" : K.help ? "hint" : "alone");
            free(key);
            if (cs->kind == CHECK_REBOOTED)
                K.boot[0] = '\0';
        } else if (st == 255 && cs->kind != CHECK_LOCAL) {
            snprintf(K.last, sizeof K.last, "%s does not answer%s%s", cs->host,
                     first[0] ? ": " : "", first);
            K.up = 0;
            K.next = now + 5;
        } else if (st == -2) {
            snprintf(K.last, sizeof K.last, "the check took too long");
            K.next = now + 5;
        } else {
            char why[200];
            course_check_reason(o, cs->check, why, sizeof why);
            snprintf(K.last, sizeof K.last, "not yet%s%s", why[0] ? ": " : "", why);
            K.up = cs->kind == CHECK_LOCAL ? K.up : 1;
            K.next = now + 3;
        }
        buf_free(&K.run.out);
        return 1;
    }
    if (now < K.next)
        return 0;
    int local = cs->kind == CHECK_LOCAL;
    if (local && !a->set->local_run) {
        snprintf(K.last, sizeof K.last, "its check runs on this computer, and local_run is off");
        K.next = now + 3600;
        return 1;
    }
    if (!local && !(a->set->protocols & (1 << PROTO_SSH))) {
        snprintf(K.last, sizeof K.last, "its check needs ssh, which is turned off here");
        K.next = now + 3600;
        return 1;
    }
    char *script = NULL;
    if (cs->kind == CHECK_REBOOTED && !K.boot[0]) {
        script = xstrdup(COURSE_BOOT_ID);
        K.reading_boot = 1;
    } else if (cs->kind == CHECK_REBOOTED) {
        char *r = course_rebooted_script(K.boot, cs->check);
        script = r ? course_traced(r) : NULL;
        free(r);
    } else {
        script = course_traced(cs->check);
    }
    StrVec argv = {0};
    if (local)
        course_local_argv(&argv);
    else
        course_check_argv(&K.c, a->set->ssh_command, cs->host, control_dir(), &argv);
    sv_push(&argv, NULL);
    if (script && course_run_start(&K.run, argv.items, K.c.dir, script, 30) == 0) {
        K.running = 1;
    } else {
        K.reading_boot = 0;
        snprintf(K.last, sizeof K.last, "the check could not start");
        K.next = now + 10;
    }
    argv.len--;
    sv_free(&argv);
    free(script);
    return 0;
}

/* A course of devices: the line that opens the lesson's device's console. */
char *tut_lab_console(void)
{
    const char *h = tut_lab_host();
    return h ? course_console_line(&K.c, h) : NULL;
}

/* The lesson's host, for `$` (a shell there, beside the notes), or NULL. */
const char *tut_lab_host(void)
{
    if (!K.on || !T.on || T.p.lesson < 0 || T.p.lesson >= NL)
        return NULL;
    return K.c.lessons[T.p.lesson].host;
}

static void look_for_needs(void)
{
    const Lesson *l = T.p.lesson < NL ? &LS[T.p.lesson] : NULL;
    T.missing = l && l->needs && !setup_have_any(l->needs);
}

/* The list as the lesson wants it: the practice notes, or the guide's too. */
static void set_hidden(App *a)
{
    const char *want = T.on && T.p.lesson < NL && !LS[T.p.lesson].guide
                       ? GUIDE_DIR : NULL;
    if (want == a->hide_prefix)
        return;
    const Note *n = current(a);
    long keep = n ? (long)a->view.items[a->sel] : -1;
    a->hide_prefix = want;
    refilter(a);
    if (keep >= 0 && find_in_view(a, (size_t)keep) >= 0)
        select_note(a, (size_t)keep);
    else {
        a->sel = 0;
        recompute(a);
    }
}

/* A lesson starts from a known place: no box, view, search or selection
 * left over, the bar in the notes list, on its first note. */
static void tidy(App *a)
{
    a->mode = MODE_NORMAL;
    a->zoom = 0;
    a->selecting = 0;
    a->kept.len = 0;
    a->msel = 0;
    a->trashview = a->sessview = a->propview = a->tagview = 0;
    a->sessq[0] = '\0';
    a->query[0] = '\0';
    a->focus = FOCUS_LIST;
    a->hide_prefix = NULL;                  /* (set_hidden sets it as the lesson wants) */
    refilter(a);
    a->sel = 0;
    recompute(a);
    set_hidden(a);
}

/* Starts lesson n at its first step: the notes it changes are put back. */
static void start_lesson(App *a, int n)
{
    T.p.lesson = n;
    T.p.step = 0;
    T.said[0] = T.oops[0] = '\0';
    T.misses = T.leaving = 0;
    if (n < NL && LS[n].reset) {
        for (const char *const *r = LS[n].reset; *r; r++)
            tutorial_reset(a->root, *r);
        reload(a, NULL);
    }
    tidy(a);
    look_for_needs();
    lesson_ready(a);
    if (K.on && n < NL) {
        K.boot[0] = '\0';
        K.for_l = -1;
        long idx;
        char rel[300];
        snprintf(rel, sizeof rel, "%.*s", (int)strlen(LS[n].chapter) - 3, LS[n].chapter);
        if (!T.missing)
            course_prepare(a, &K.c.lessons[n]);
        if ((idx = vault_find_rel(&a->vault, rel)) >= 0)
            select_note(a, (size_t)idx);
    }
    save();
}

/* The next step, or the end of the lesson. */
static void advance(void)
{
    const Lesson *l = &LS[T.p.lesson];
    T.said[0] = T.oops[0] = '\0';
    T.misses = 0;
    if (T.p.step < l->nsteps)
        T.p.step++;
    K.boot[0] = '\0';
    if (T.p.step >= l->nsteps) {
        T.p.done |= 1ull << T.p.lesson;
        K.dirty = K.on;
    }
    save();
}

static const char PLAYGROUND_NOTE[] =
    "---\ntags: [playground]\n---\n# Playground\n\n"
    "The tutorial's vault, with everything its lessons use made and ready, and no lessons: "
    "try anything here, break it, and `cnotes playground --reset` puts it back as new "
    "(your own notes in it are kept; what lessons make is not). Your real vault is never "
    "touched.\n\n"
    "## What is here\n\n"
    "- **Notes to link, tag and search:** [[Links practice]], [[Kitchen remodel]] and the rest of "
    "Kitchen and bedroom, [[Groceries]], [[VLAN plan]].\n"
    "- **A pretend computer:** [[practice]] (`C` connects; `!` runs a block from its note). "
    "It knows hostname, uptime, df -hP, ip route, show running-config.\n"
    "- **A lab:** the hosts in hosts/lab (r1, r2, web01, ghost): `:status`, `:backup r1`, "
    "`:snapshot web01`, `:fanout #core -- uptime`, `:inventory --xlsx lab.xlsx`, "
    "`:handoff`, `:change CHG1 r1`.\n"
    "- **A database** (with sqlite3): [[shop-db]]: `:sql shop-db -- select * from customers`, "
    "`:import schema shop-db`.\n"
    "- **A password manager** (with pass): [[locked]]: `:secret --check locked`.\n"
    "- **The help desk:** `:ticket 100 A test`, `:log something`, `:snip`, `:timesheet`.\n"
    "- **Publishing:** `:publish \"Kitchen and bedroom\" --to site`.\n"
    "- **Spelling** (with hunspell or aspell): `:spell` on any note.\n\n"
    "## Ideas\n\n"
    "Write what you would like cnotes to do here, as you try things: this note is yours.\n";

/* The playground: every lesson's notes and stores made, no box. */
static void playground_ready(App *a)
{
    prep_practice(a);
    prep_lab(a);
    if (hosts_installed("sqlite3"))
        prep_shop(a);
    if (hosts_installed("pass") && hosts_installed("gpg"))
        prep_pass(a);
    write_if_missing(a, "Playground.md", PLAYGROUND_NOTE);
    reload(a, NULL);
    long idx = vault_find_rel(&a->vault, "Playground");
    if (idx >= 0)
        select_note(a, (size_t)idx);
    snprintf(a->msg, sizeof a->msg, "the playground: every lab ready, nothing checked; "
             "cnotes playground --reset puts it back as new");
}

/* The guide's chapter called `at`: its note's name ("Guide/09 Tasks and
 * reminders"), its number (9, 09), or a word starting its title ("tasks"). */
static long guide_chapter(const Vault *v, const char *at)
{
    long idx = vault_find_rel(v, at);
    if (idx >= 0)
        return idx;
    char *end;
    long num = strtol(at, &end, 10);
    int number = end != at && !*end && num >= 0 && num < 100;
    for (size_t i = 0; i < v->count; i++) {
        const char *rel = v->notes[i].rel;
        if (strncmp(rel, "Guide/", 6))
            continue;
        const char *t = rel + 6;
        if (number) {
            if (isdigit((unsigned char)t[0]) && isdigit((unsigned char)t[1]) && t[2] == ' ' &&
                (t[0] - '0') * 10 + (t[1] - '0') == num)
                return (long)i;
            continue;
        }
        size_t len;
        if (str_istarts(t + strspn(t, "0123456789 "), at, &len))
            return (long)i;
    }
    return -1;
}

void tut_begin(App *a)
{
    const char *e = getenv("CNOTES_TUTORIAL");
    if (!e || !*e)
        return;
    if (!strcmp(e, "playground")) {
        unsetenv("CNOTES_TUTORIAL");
        playground_ready(a);
        return;
    }
    int guide = !strcmp(e, "guide");
    if (!strncmp(e, "course:", 7)) {
        char err[600];
        if (course_load(e + 7, &K.c, err, sizeof err) != 0) {
            snprintf(a->msg, sizeof a->msg, "the course: %s", err);
            unsetenv("CNOTES_TUTORIAL");
            return;
        }
        if (!course_trusted(&K.c)) {        /* (it changed since cnotes course asked) */
            snprintf(a->msg, sizeof a->msg, "the course changed: cnotes course %s asks again "
                     "before it runs", K.c.dir);
            course_free(&K.c);
            unsetenv("CNOTES_TUTORIAL");
            return;
        }
        snprintf(K.env, sizeof K.env, "CNOTES_TUTORIAL=%s", e);
        K.on = 1;
        course_build();
        LS = K.ls;
        NL = (int)K.c.nlessons;
    }
    unsetenv("CNOTES_TUTORIAL");            /* (not for what this cnotes starts) */
    if (guide) {
        long idx = vault_find_rel(&a->vault, "Start here");
        const char *at = getenv("CNOTES_GUIDE_AT");
        if (at && *at) {                    /* cnotes guide 9, guide tasks: that chapter */
            long hit = guide_chapter(&a->vault, at);
            if (hit >= 0)
                idx = hit;
            else
                snprintf(a->msg, sizeof a->msg, "no chapter of the guide called '%.100s': "
                         "Start here lists them", at);
        }
        unsetenv("CNOTES_GUIDE_AT");
        if (idx >= 0)
            select_note(a, (size_t)idx);
        return;
    }
    T.on = 1;
    TA = a;
    load();
    if (T.p.lesson >= NL) {           /* all done: from the top */
        T.p.lesson = 0;
        T.p.step = 0;
    }
    if (T.p.step == 0) {
        start_lesson(a, T.p.lesson);
    } else {                                /* (back mid-lesson: where it was) */
        look_for_needs();
        lesson_ready(a);
        set_hidden(a);
    }
    a->focus = FOCUS_LIST;
    a->mode = MODE_NORMAL;
    tut_rows();
}

int tutorial_lessons(void)
{
    return NL;
}

const char *tut_env(void)
{
    return !T.on ? NULL : K.on ? K.env : "CNOTES_TUTORIAL=1";
}

/* i: install the lesson's program (as setup would). */
static void install_needs(void)
{
    const Lesson *l = &LS[T.p.lesson];
    int pm = setup_pkg_manager();
    const char *pkg = NULL;
    for (int f = 0; f < FEAT_COUNT && !pkg; f++) {
        const SetupNeed *needs[4] = { NULL };
        size_t n = setup_needs(f, needs, 4);
        for (size_t i = 0; i < n && !pkg; i++)
            if (strstr(needs[i]->progs, l->needs))
                pkg = needs[i]->pkg[pm];
    }
    if (!pkg && !strcmp(l->needs, "sqlite3"))   /* (Debian's name is the program's) */
        pkg = pm == PM_APT ? "sqlite3" : "sqlite";
    if (!pkg && pm != PM_NONE)
        pkg = l->needs;                     /* (no feature of setup's: openssl is openssl) */
    StrVec argv = {0};
    if (!pkg || setup_install_argv(pm, pkg, geteuid() == 0, &argv) != 0) {
        snprintf(T.said, sizeof T.said, "cnotes does not know how to install %s here: "
                 "install it yourself, or `Ctrl-T` to skip this lesson", l->needs);
        sv_free(&argv);
        return;
    }
    setup_run_here(&argv, "the tutorial", 0);
    sv_free(&argv);
    look_for_needs();
    if (T.missing)
        snprintf(T.said, sizeof T.said, "%s is still not installed", l->needs);
}

/* --- cards: a lesson's start and end, the end of it all ------------------ */

enum { CARD_NONE, CARD_START, CARD_END, CARD_FINISHED };

static int card(void)
{
    if (!T.on || T.menu || T.missing || T.said[0] || T.leaving)
        return CARD_NONE;
    if (T.p.lesson >= NL)
        return CARD_FINISHED;
    const Lesson *l = &LS[T.p.lesson];
    if (T.p.step >= l->nsteps)
        return T.p.lesson + 1 >= NL ? CARD_FINISHED : CARD_END;
    if (T.p.step == 0 && !l->steps[0].done)
        return CARD_START;
    return CARD_NONE;
}

/* What the box says now (the cards say more, over the screen). */
static const char *saying(const App *a, char *buf, size_t n)
{
    if (T.leaving)
        return K.on ? "Leave the course? `y` leaves cnotes (`cnotes course` picks up right here); "
                      "any other key stays."
                    : "Leave the tutorial? `y` leaves cnotes (`cnotes tutorial` picks up right here); "
               "any other key stays.";
    if (T.said[0])
        return T.said;
    int c = card();
    if (c == CARD_FINISHED || T.p.lesson >= NL)
        return K.on ? course_finished : tut_finished;   /* (also under the menu) */
    const Lesson *l = &LS[T.p.lesson];
    if (T.missing) {
        snprintf(buf, n, "This lesson needs %s, which is not installed. %s",
                 l->needs, a->set->install_offers
                 ? "Press `i` to install it (it may ask for your password), or `Ctrl-T` to skip."
                 : "Ask whoever looks after this computer, or `Ctrl-T` to skip.");
        return buf;
    }
    if (c == CARD_END) {
        snprintf(buf, n, "Lesson done. Press `Enter` for lesson %d, %s.", T.p.lesson + 2,
                 LS[T.p.lesson + 1].title);
        return buf;
    }
    if (c == CARD_START)
        return "Press `Enter` to begin.";
    const Step *s = &l->steps[T.p.step];
    const CourseStep *cs = cstep();
    if (cs && cs->kind != CHECK_NONE && !T.oops[0]) {
        const char *where = cs->kind == CHECK_LOCAL ? "this computer" : cs->host;
        const char *lab = tut_lab_host();
        const char *hint = course_step_hint(cs);
        if (K.help) {
            char sol[120];
            snprintf(sol, sizeof sol, "%s", (K.help & 2u) ? "Its solution is in the Solutions "
                     "note, open beside." : cs->solution ? "`h` again: the solution." : "");
            snprintf(buf, n, "%s %s%.500s%s %s (On %s%s%s.)", s->say,
                     (K.help & 2u) || !hint ? "" : "Hint: ", (K.help & 2u) || !hint ? "" : hint,
                     (K.help & 2u) || !hint ? "" : (strlen(hint) > 500 ? "..." : ""), sol, where,
                     K.last[0] ? ": " : "", K.last);
            return buf;
        }
        snprintf(buf, n, "%s (Checked on %s every few seconds%s%s.%s%s%s)", s->say, where,
                 K.last[0] ? ": " : "", K.last,
                 lab ? (K.c.device ? " `$` opens the console of " : " `$` opens a shell on ") : "",
                 lab ? lab : "", lab ? "." : "");
        return buf;
    }
    if (T.oops[0]) {
        snprintf(buf, n, "%s%s %s", T.oops, T.misses >= STUCK && s->done
                 ? " Stuck? `Ctrl-T`, then `n`, goes on to the next step." : "", s->say);
        return buf;
    }
    return s->say;
}

static int waits_for_enter(void)
{
    if (T.p.lesson >= NL || T.said[0])
        return 1;
    const Lesson *l = &LS[T.p.lesson];
    return !T.missing && (T.p.step >= l->nsteps || !l->steps[T.p.step].done);
}

static void close_box(App *a)
{
    T.on = 0;
    T.menu = T.leaving = 0;
    env_stop();
    tut_rows();
    set_hidden(a);                          /* (every note in the list again) */
    clearok(stdscr, TRUE);
}

static int step_acts(App *a);

/* Enter on a step with nothing to do, or at the end of a lesson. */
static void go_on(App *a)
{
    if (T.said[0]) {
        T.said[0] = '\0';
        return;
    }
    if (T.p.lesson >= NL) {
        close_box(a);
        return;
    }
    const Lesson *l = &LS[T.p.lesson];
    if (T.p.step < l->nsteps) {
        advance();
    } else if (T.p.lesson + 1 < NL) {
        start_lesson(a, T.p.lesson + 1);
    } else {
        T.p.lesson = NL;              /* all of them: kept as finished */
        save();
        close_box(a);
    }
}

static void key_menu_t(App *a, int ch)
{
    switch (ch) {
    case 'j': case KEY_DOWN:
        if (T.msel + 1 < NL)
            T.msel++;
        break;
    case 'k': case KEY_UP:
        if (T.msel > 0)
            T.msel--;
        break;
    case '\n': case KEY_ENTER: case '\r':
        T.menu = 0;
        start_lesson(a, T.msel);
        break;
    case 'n':                               /* this step: on to the next */
        T.menu = 0;
        if (K.on && cstep() && !K.passed) {
            char *key = course_lesson_key(&K.c.lessons[T.p.lesson]);
            course_history_add(&K.c, "skip", key, cstep()->heading, NULL);
            free(key);
        }
        if (T.p.lesson < NL && T.p.step < LS[T.p.lesson].nsteps)
            advance();
        else
            go_on(a);
        break;
    case 's':                               /* skip: on to the next */
        T.menu = 0;
        if (T.p.lesson + 1 < NL) {
            start_lesson(a, T.p.lesson + 1);
        } else if (T.p.lesson < NL) {       /* the last: to the end, not done */
            T.p.lesson = NL;
            T.p.step = 0;
            T.missing = 0;
            T.said[0] = '\0';
            env_start(ENV_NONE);            /* its practice servers stop */
            save();
        } else {
            go_on(a);
        }
        break;
    case 'r':
        T.menu = 0;
        start_lesson(a, T.p.lesson < NL ? T.p.lesson : 0);
        break;
    case 'x':                               /* stop: keep the vault, lose the box */
        save();
        close_box(a);
        snprintf(a->msg, sizeof a->msg, K.on ? "course closed: cnotes course picks it up again"
                 : "tutorial closed: cnotes tutorial picks it up again");
        break;
    case 'p':                               /* the playground: no box, every lab ready */
        if (K.on) {
            T.menu = 0;
            break;
        }
        save();
        close_box(a);
        playground_ready(a);
        break;
    default:                                /* Esc, Ctrl-T, anything: close */
        T.menu = 0;
        break;
    }
}

int tut_key(App *a, int ch)
{
    if (!T.on)
        return 0;
    if (ch != KEY_MOUSE && ch != KEY_RESIZE && ch != ERR) {
        T.tick = 0;                         /* (the check mark lasts till a key) */
        T.oops[0] = '\0';
    }
    if (T.menu) {
        if (ch != KEY_MOUSE)
            key_menu_t(a, ch);
        return 1;
    }
    if (DG.on)
        return diagram_key(ch);
    if (K.on && K.c.diagram && ch == 'M' && a->mode == MODE_NORMAL) {
        DG.on = 1;
        DG.top = 0;
        DG.next = 0;
        diagram_tick();
        return 1;
    }
    if (T.leaving) {                        /* q asked: y leaves */
        if (ch == KEY_MOUSE || ch == KEY_RESIZE)
            return 1;
        T.leaving = 0;
        if (ch == 'y' || ch == 'Y') {
            save();
            a->quit_now = 1;
        }
        return 1;
    }
    if (ch == CTRL('t')) {
        T.menu = 1;
        T.msel = T.p.lesson < NL ? T.p.lesson : 0;
        return 1;
    }
    if (ch == 'q' && a->mode == MODE_NORMAL) {
        T.leaving = 1;                      /* (not by accident: it asks) */
        return 1;
    }
    if (T.missing && ch == 'i' && a->set->install_offers && a->mode == MODE_NORMAL) {
        install_needs();
        return 1;
    }
    if (K.on && ch == 'h' && a->mode == MODE_NORMAL && card() == CARD_NONE && cstep() &&
        cstep()->kind != CHECK_NONE && !K.passed) {
        course_help(a);
        return 1;
    }
    if ((ch == '\n' || ch == KEY_ENTER) && a->mode == MODE_NORMAL && waits_for_enter()) {
        go_on(a);
        step_acts(a);
        return 1;
    }
    if (card() != CARD_NONE && a->mode == MODE_NORMAL)
        return 1;                           /* a card is up: Enter goes on, nothing else */
    return 0;
}

static const Step *step_at(void)
{
    if (!T.on || T.missing || T.p.lesson >= NL)
        return NULL;
    const Lesson *l = &LS[T.p.lesson];
    return T.p.step < l->nsteps ? &l->steps[T.p.step] : NULL;
}

static const Step *step_now(void)
{
    const Step *s = step_at();
    return s && s->done ? s : NULL;
}

void tut_before(App *a, int ch)
{
    T.mode_was = a->mode;
    T.moved = 0;
    const Step *s = step_now();
    if (s && s->before == 1 && s->done(a, ch)) {
        advance();                          /* (saved: the key may not come back) */
        T.tick = T.moved = 1;
    }
}

/* The key's name as the steps write it. */
static void step_key_name(int ch, char *out, size_t n)
{
    switch (ch) {
    case KEY_DOWN:  snprintf(out, n, "\xE2\x86\x93"); return;
    case KEY_UP:    snprintf(out, n, "\xE2\x86\x91"); return;
    case KEY_LEFT:  snprintf(out, n, "\xE2\x86\x90"); return;
    case KEY_RIGHT: snprintf(out, n, "\xE2\x86\x92"); return;
    case KEY_HOME:  snprintf(out, n, "Home"); return;
    case KEY_END:   snprintf(out, n, "End"); return;
    case KEY_NPAGE: snprintf(out, n, "PgDn"); return;
    case KEY_PPAGE: snprintf(out, n, "PgUp"); return;
    case KEY_BTAB:  snprintf(out, n, "Shift-Tab"); return;
    case KEY_BACKSPACE: case 127: case 8: snprintf(out, n, "Backspace"); return;
    case KEY_ENTER: case '\n': case '\r': snprintf(out, n, "Enter"); return;
    case '\t':      snprintf(out, n, "Tab"); return;
    case 27:        snprintf(out, n, "Esc"); return;
    case ' ':       snprintf(out, n, "Space"); return;
    }
    if (ch > 0 && ch < 32)
        snprintf(out, n, "Ctrl-%c", ch + 64);
    else if (ch > 32 && ch < 127)
        snprintf(out, n, "%c", ch);
    else
        snprintf(out, n, "that key");
}

static int key_in(const char *keys, const char *name)
{
    size_t nl = strlen(name);
    for (const char *w = keys; *w; ) {
        size_t wl = strcspn(w, " ");
        if (wl == nl && !strncmp(w, name, nl))
            return 1;
        w += wl;
        while (*w == ' ')
            w++;
    }
    return 0;
}

/* "`j` or `↓`": the step's first keys, for saying what it wants. */
static void wanted(const char *keys, char *out, size_t n)
{
    out[0] = '\0';
    int shown = 0;
    for (const char *w = keys; *w && shown < 2; shown++) {
        size_t wl = strcspn(w, " "), at = strlen(out);
        snprintf(out + at, n - at, "%s`%.*s`", shown ? " or " : "", (int)wl, w);
        w += wl;
        while (*w == ' ')
            w++;
    }
}

void tut_after(App *a, int ch)
{
    if (T.moved)
        return;                             /* (it was this step's key) */
    const Step *s = step_now();
    if (s && s->before != 1 && s->done(a, ch)) {
        advance();
        T.tick = 1;
        step_acts(a);
        return;
    }
    const Step *at = step_at();
    if (!at || T.mode_was != MODE_NORMAL || ch == KEY_MOUSE || ch == KEY_RESIZE || ch == ERR ||
        ch == CTRL('t') || card() != CARD_NONE)
        return;                             /* (keys typed into a prompt are not judged) */
    char name[24], want[80];
    step_key_name(ch, name, sizeof name);
    if (!at->done) {                        /* a step that only explains */
        snprintf(T.oops, sizeof T.oops, "This step waits for `Enter`.");
        return;
    }
    if (!at->keys || key_in(at->keys, name))
        return;
    wanted(at->keys, want, sizeof want);
    T.misses++;
    int away = a->trashview || a->sessview || a->tagview || a->propview || a->zoom ||
               a->mode != MODE_NORMAL;
    snprintf(T.oops, sizeof T.oops, "That was `%s`: this step wants %s.%s", name, want,
             away && a->mode != MODE_NORMAL ? " (`Esc` closes what it opened.)"
             : away ? " (`Esc` goes back.)" : "");
}

/* A step that does something when it comes up (the laptop's side of a
 * sync, say): once, the first time it is seen. 1 if it did. */
static int step_acts(App *a)
{
    static int al = -1, as = -1;
    const Step *s = step_at();
    void (*act)(App *) = NULL;
    for (size_t i = 0; s && !K.on && i < sizeof ACTS / sizeof ACTS[0]; i++)
        if (LS[T.p.lesson].steps == ACTS[i].steps && T.p.step == ACTS[i].step)
            act = ACTS[i].act;
    if (!act || card() != CARD_NONE || (al == T.p.lesson && as == T.p.step))
        return 0;
    al = T.p.lesson;
    as = T.p.step;
    act(a);
    reload(a, current(a) ? current(a)->rel : NULL);
    return 1;
}

/* No key for a second: a step done somewhere else (on disk, in another
 * window) goes on by itself. 1: the box changed. */
int tut_idle(App *a)
{
    int changed = step_acts(a);
    if (K.on && K.dirty) {                  /* (a lesson done: its solutions, all) */
        K.dirty = 0;
        course_notes(a, NULL);
        changed = 1;
    }
    if (K.on && T.on && !T.menu && !T.leaving && card() == CARD_NONE)
        changed |= course_tick(a);
    changed |= diagram_tick();
    const Step *s = step_now();
    if (!s || s->before != 2 || card() != CARD_NONE || T.menu || T.leaving)
        return changed;
    if (!s->done(a, ERR))
        return changed;
    advance();
    T.tick = 1;
    return 1;
}

/* --- what the screen lights up ------------------------------------------- */

int tut_spot_pane(void)
{
    const Step *s = card() == CARD_NONE ? step_at() : NULL;
    return s && s->pane ? s->pane - 1 : -1;
}

int tut_spot_is(const char *name)
{
    const Step *s = card() == CARD_NONE ? step_at() : NULL;
    if (!s || !s->mark || !name)
        return 0;
    size_t n = strlen(name);
    if (n > 3 && !strcmp(name + n - 3, ".md"))
        n -= 3;                             /* (a note's path, with .md) */
    return strlen(s->mark) == n && !strncasecmp(name, s->mark, n);
}

const char *tut_spot_keys(void)
{
    const Step *s = card() == CARD_NONE ? step_at() : NULL;
    return s ? s->keys : NULL;
}

/* --- drawing -------------------------------------------------------------- */

/* The box's text as shown: `marks` gone, and which bytes were between
 * them (a key to press, or what to type: drawn highlighted). */
static void unmark(const char *s, char *plain, unsigned char *key, size_t n)
{
    size_t k = 0;
    int in = 0;
    for (; *s && k + 1 < n; s++) {
        if (*s == '`') {
            in = !in;
            continue;
        }
        plain[k] = *s;
        key[k] = (unsigned char)in;
        k++;
    }
    plain[k] = '\0';
}

/* Up to `max` rows of `s`, wrapped at spaces to width w: each row's start
 * and length. Returns how many. */
static int wrap(const char *s, int w, const char **row, int *len, int max)
{
    int n = 0;
    while (*s && n < max) {
        const char *p = s, *brk = NULL;
        int cells = 0;
        while (*p && cells < w) {
            if (*p == ' ')
                brk = p;
            int c;
            size_t k = char_cells(p, &c);
            if (!k)
                break;
            if (cells + c > w)
                break;
            p += k;
            cells += c;
        }
        if (*p && *p != ' ' && brk && brk > s)
            p = brk;
        row[n] = s;
        len[n] = (int)(p - s);
        n++;
        s = p;
        while (*s == ' ')
            s++;
    }
    return n;
}

/* One row of text at (y, x): keys highlighted, the rest in `attr`. */
static void put_marked(int y, int x, const char *row, const unsigned char *key, int len, int attr)
{
    int keyattr = A_BOLD | (g_color ? (int)COLOR_PAIR(CP_CODE) : 0);
    move(y, x);
    for (int i = 0; i < len; ) {
        int j = i;
        while (j < len && key[j] == key[i])
            j++;
        attrset(key[i] ? keyattr : attr);
        addnstr(row + i, j - i);
        i = j;
    }
    attrset(A_NORMAL);
}

/* Text with `marks`, wrapped into rows from (y, x), w wide, at most max
 * rows; returns how many it took. */
static int put_text(int y, int x, int w, int max, const char *text, int attr)
{
    char plain[1600];
    unsigned char key[1600];
    unmark(text, plain, key, sizeof plain);
    const char *row[24];
    int len[24];
    int n = wrap(plain, w, row, len, max < 24 ? max : 24);
    for (int i = 0; i < n; i++)
        put_marked(y + i, x, row[i], key + (row[i] - plain), len[i], attr);
    return n;
}

/* The section lesson i is in ("The basics" before the first named one). */
static const char *section_of(int i)
{
    for (; i >= 0; i--)
        if (LS[i].section)
            return LS[i].section;
    return K.on ? K.c.title : "The basics";
}

static void draw_menu_t(int rows, int cols)
{
    /* its rows: a heading where a section starts, then its lessons */
    int item[COURSE_MAX_LESSONS * 2 + 2], nitems = 0, selrow = 0;     /* lesson, or -1 - lesson: heading */
    for (int i = 0; i < NL; i++) {
        if (i == 0 || LS[i].section)
            item[nitems++] = -1 - i;
        if (i == T.msel)
            selrow = nitems;
        item[nitems++] = i;
    }
    int h = nitems + 4, w = 60;
    if (w > cols - 2)
        w = cols - 2;
    if (h > rows - 2)
        h = rows - 2;
    if (h < 5 || w < 20)
        return;
    int y = (rows - h) / 2, x = (cols - w) / 2, done = 0;
    for (int i = 0; i < NL; i++)
        done += !!(T.p.done & (1ull << i));
    char title[80];
    snprintf(title, sizeof title, " %s: Ctrl-T \xC2\xB7 %d of %d done ",
             K.on ? "Lessons" : "Tutorial", done, NL);
    if (g_color)
        attron(COLOR_PAIR(CP_HEAD));
    draw_box(y, x, h, w, title);
    if (g_color)
        attroff(COLOR_PAIR(CP_HEAD));
    int shown = h - 4;
    int first = selrow >= shown ? selrow - shown + 1 : 0;
    if (first > 0 && item[first - 1] < 0 && selrow - (first - 1) < shown)
        first--;                            /* (its section's heading too, if it fits) */
    for (int k = first, r = 0; k < nitems && r < shown; k++, r++) {
        char line[120];
        int i = item[k];
        if (i < 0) {
            attron(A_BOLD | (g_color ? (int)COLOR_PAIR(CP_CODE) : 0));
            put(y + 1 + r, x + 2, w - 4, section_of(-1 - i));
            attrset(A_NORMAL);
            continue;
        }
        snprintf(line, sizeof line, " %s%s%2d. %s", T.p.done & (1ull << i) ? "\xE2\x9C\x93" : " ",
                 i == T.p.lesson ? "\xE2\x96\xB8" : " ", i + 1, LS[i].title);
        if (i == T.msel)
            attron(A_REVERSE);
        put(y + 1 + r, x + 2, w - 4, line);
        if (i == T.msel)
            attroff(A_REVERSE);
    }
    attron(A_DIM);
    put(y + h - 2, x + 2, w - 4, K.on
        ? "Enter go \xC2\xB7 n next step \xC2\xB7 s skip \xC2\xB7 r reset the lab, again \xC2\xB7 x close"
        : "Enter go \xC2\xB7 n next step \xC2\xB7 s skip \xC2\xB7 r again \xC2\xB7 "
          "p playground \xC2\xB7 x close");
    attroff(A_DIM);
}

/* A card over the middle of the screen: a lesson's start (what it is
 * about, what it practises), its end (what it practised, its chapter,
 * what is next), or the end of the tutorial. Round corners, so it is
 * not taken for one of cnotes's own boxes. */
static void draw_card(int rows, int cols, int c)
{
    int w = cols - 8 < 72 ? cols - 8 : 72, tw = w - 6;
    if (w < 30 || rows < 12)
        return;
    const Lesson *l = T.p.lesson < NL ? &LS[T.p.lesson] : NULL;
    if (!l && c != CARD_FINISHED)
        return;                             /* (card() says no such thing) */
    if (c == CARD_END && T.p.lesson + 1 >= NL)
        c = CARD_FINISHED;
    char head[160], body[600], more[400], next[200], foot[120];
    head[0] = body[0] = more[0] = next[0] = '\0';
    if (c == CARD_START) {
        snprintf(head, sizeof head, "%s", l->title);
        snprintf(body, sizeof body, "%s", l->steps[0].say);
        snprintf(more, sizeof more, "You will practise: %s.", l->learn);
        snprintf(next, sizeof next, "%d steps. The box at the bottom says what to do at each; "
                 "where to do it lights up (\xE2\x96\xB6).", l->nsteps - 1);
        snprintf(foot, sizeof foot, " Enter begin \xC2\xB7 Ctrl-T lessons \xC2\xB7 q leave ");
    } else if (c == CARD_END) {
        snprintf(head, sizeof head, "\xE2\x9C\x93 Lesson done: %s", l->title);
        snprintf(body, sizeof body, "You practised: %s.", l->learn);
        if (K.on)
            snprintf(more, sizeof more, "Its note: %.*s. What the checks saw: records/.",
                     (int)(strlen(l->chapter) - 3), l->chapter);
        else
            snprintf(more, sizeof more, "More in the guide: %.*s.",
                     (int)(strlen(l->chapter) - 3), l->chapter);
        const Lesson *nl = &LS[T.p.lesson + 1];
        if (nl->section)
            snprintf(next, sizeof next, "Next, a new section: %s. Lesson %d, %s.", nl->section,
                     T.p.lesson + 2, nl->title);
        else
            snprintf(next, sizeof next, "Next: lesson %d, %s.", T.p.lesson + 2, nl->title);
        snprintf(foot, sizeof foot, " Enter next lesson \xC2\xB7 Ctrl-T lessons \xC2\xB7 q leave ");
    } else {
        snprintf(head, sizeof head, "\xE2\x9C\x93 All %d lessons done", NL);
        snprintf(body, sizeof body, "%s", K.on ? course_finished : tut_finished);
        snprintf(foot, sizeof foot, " Enter close ");
    }
    /* how tall: count the rows first */
    char plain[800];
    unsigned char key[800];
    const char *row[16];
    int len[16], need = 0;
    const char *parts[] = { body, more, next };
    for (int i = 0; i < 3; i++) {
        if (!parts[i][0])
            continue;
        unmark(parts[i], plain, key, sizeof plain);
        need += wrap(plain, tw, row, len, 16) + 1;
    }
    int h = need + 3;                       /* border, heading, blank; parts; border */
    if (h > rows - 2)
        h = rows - 2;
    int y = (rows - h) / 2, x = (cols - w) / 2;
    for (int r = 0; r < h; r++)             /* a clean slate */
        mvprintw(y + r, x, "%*s", w, "");
    int battr = g_color ? (int)COLOR_PAIR(CP_HEAD) : (int)A_BOLD;
    attrset(battr);
    mvaddstr(y, x, "\xE2\x95\xAD");
    mvaddstr(y, x + w - 1, "\xE2\x95\xAE");
    mvaddstr(y + h - 1, x, "\xE2\x95\xB0");
    mvaddstr(y + h - 1, x + w - 1, "\xE2\x95\xAF");
    for (int i = 1; i < w - 1; i++) {
        mvaddstr(y, x + i, "\xE2\x94\x80");
        mvaddstr(y + h - 1, x + i, "\xE2\x94\x80");
    }
    for (int r = 1; r < h - 1; r++) {
        mvaddstr(y + r, x, "\xE2\x94\x82");
        mvaddstr(y + r, x + w - 1, "\xE2\x94\x82");
    }
    char title[80];
    if (l)
        snprintf(title, sizeof title, " Lesson %d of %d \xC2\xB7 %s ", T.p.lesson + 1, NL,
                 section_of(T.p.lesson));
    else
        snprintf(title, sizeof title, " %s ", K.on ? "Course" : "Tutorial");
    if (l && ulen(title) > w - 6)
        snprintf(title, sizeof title, " Lesson %d of %d ", T.p.lesson + 1, NL);
    mvaddstr(y, x + 2, title);
    attrset(A_NORMAL);
    attron(A_DIM);
    if ((int)strlen(foot) < w - 4)
        mvaddstr(y + h - 1, x + w - 2 - ulen(foot), foot);
    attroff(A_DIM);
    int r = y + 1;
    int hattr = A_BOLD | (c != CARD_START && g_color ? (int)COLOR_PAIR(CP_CODE) : 0);
    r += put_text(r, x + 3, tw, 1, head, hattr) + 1;
    for (int i = 0; i < 3 && r < y + h - 1; i++) {
        if (!parts[i][0])
            continue;
        r += put_text(r, x + 3, tw, y + h - 1 - r, parts[i], i ? (int)A_DIM : (int)A_NORMAL);
        r++;
    }
}

/* What the box says now, with the tick of a step just done. */
static void said_now(const App *a, char *said, size_t n, char *buf, size_t bn)
{
    snprintf(said, n, "%s%s", T.tick ? "`\xE2\x9C\x93` " : "", saying(a, buf, bn));
}

int tut_text_rows(int cols)
{
    if (!T.on || !TA || cols < 8)
        return 0;
    char buf[1200], said[1400], plain[1600];
    unsigned char key[1600];
    const char *row[24];
    int len[24];
    said_now(TA, said, sizeof said, buf, sizeof buf);
    unmark(said, plain, key, sizeof plain);
    return wrap(plain, cols - 4, row, len, 24);
}

void tut_draw(App *a, int *cy, int *cx)
{
    if (!T.on)
        return;
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    int h = tut_box_rows(rows), y = rows - h;
    if (h <= 0 || y < 0 || cols < 20)
        return;
    if (DG.on)
        diagram_draw(y, cols);
    char title[160], buf[1200];
    int c = card();
    if (T.p.lesson < NL) {            /* (the intro is the card, not a step) */
        const Lesson *l = &LS[T.p.lesson];
        int steps = l->nsteps - 1, step = T.p.step < l->nsteps ? T.p.step : steps;
        if (c == CARD_START || step < 1)
            snprintf(title, sizeof title, " Lesson %d/%d: %s ", T.p.lesson + 1, NL,
                     l->title);
        else
            snprintf(title, sizeof title, " Lesson %d/%d: %s \xC2\xB7 step %d/%d ",
                     T.p.lesson + 1, NL, l->title, step, steps);
        if ((int)strlen(title) > cols - 6)  /* (narrow: without the lesson's name) */
            snprintf(title, sizeof title, " Lesson %d/%d \xC2\xB7 step %d/%d ",
                     T.p.lesson + 1, NL, step, steps);
    } else {
        snprintf(title, sizeof title, " %s ", K.on ? "Course" : "Tutorial");
    }
    if (g_color)
        attron(COLOR_PAIR(CP_HEAD));
    draw_box(y, 0, h, cols, title);
    if (g_color)
        attroff(COLOR_PAIR(CP_HEAD));
    char said[1400];
    said_now(a, said, sizeof said, buf, sizeof buf);
    put_text(y + 1, 2, cols - 4, h - 2, said, A_NORMAL);
    if (T.p.lesson < NL && cols >= 40 && c != CARD_START) {  /* steps: done, to do */
        const Lesson *l = &LS[T.p.lesson];
        move(y + h - 1, 2);
        addstr(" ");
        for (int i = 1; i < l->nsteps; i++) {
            int got = i < T.p.step;
            if (got && g_color)
                attron(COLOR_PAIR(CP_CODE));
            addstr(got ? "\xE2\x97\x8F" : i == T.p.step ? "\xE2\x97\x89" : "\xE2\x97\x8B");
            if (got && g_color)
                attroff(COLOR_PAIR(CP_CODE));
        }
        addstr(" ");
    }
    char footb[120];
    const char *foot = " Ctrl-T lessons ";
    if (K.on && T.p.lesson < NL) {
        const char *lab = tut_lab_host();
        const CourseStep *cs = cstep();
        char up[80] = "";
        /* (the machine the check runs on, which may not be the lesson's) */
        const char *on = cs && cs->kind != CHECK_LOCAL && cs->kind != CHECK_NONE ? cs->host : lab;
        if (on && K.up >= 0)
            snprintf(up, sizeof up, "%s %s \xC2\xB7 ", on, K.up ? "up" : "not answering");
        snprintf(footb, sizeof footb, " %s%s%sCtrl-T lessons ",
                 cs && cs->kind != CHECK_NONE && !K.passed ? "h hint \xC2\xB7 " : "",
                 K.c.diagram ? "M the lab \xC2\xB7 " : "", up);
        foot = footb;
    }
    if ((int)strlen(foot) + 4 < cols) {
        attron(A_DIM);
        mvaddstr(y + h - 1, cols - (int)strlen(foot) - 2, foot);
        attroff(A_DIM);
    }
    if (c != CARD_NONE && a->mode == MODE_NORMAL && !DG.on) {
        draw_card(rows - h, cols, c);
        *cy = -1;
        *cx = -1;
    }
    if (T.menu) {
        draw_menu_t(rows - h, cols);
        *cy = -1;
        *cx = -1;
    }
}

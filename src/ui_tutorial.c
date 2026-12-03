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

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef int (*Done)(const App *a, int ch);

typedef struct {
    const char *say;        /* what to do */
    Done done;              /* NULL: Enter goes on */
    int before;             /* done is asked before the key is handled */
} Step;

typedef struct {
    const char *title;
    const char *chapter;    /* the guide's note for it */
    const char *needs;      /* a program the lesson needs ("tmux"), or NULL */
    const char *const *reset;  /* notes put back as they were when it starts */
    const Step *steps;
    int nsteps;
} Lesson;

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

#define KEY_STEP(name, cond)                                        \
    static int name(const App *a, int ch) { (void)a; (void)ch; return cond; }

/* 1. Moving around */
KEY_STEP(k_down,     in_list(a) && (is_key(ch, "j") || ch == KEY_DOWN))
KEY_STEP(k_up,       in_list(a) && (is_key(ch, "k") || ch == KEY_UP))
KEY_STEP(k_end,      in_list(a) && (is_key(ch, "G") || ch == KEY_END))
KEY_STEP(k_home,     in_list(a) && (is_key(ch, "g") || ch == KEY_HOME))
KEY_STEP(f_preview,  normal(a) && a->focus == FOCUS_PREVIEW)
KEY_STEP(f_list,     normal(a) && a->focus == FOCUS_LIST && !a->zoom)
KEY_STEP(m_help,     a->mode == MODE_HELP)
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

/* 7. Daily notes */
KEY_STEP(d_daily,    normal(a) && is_key(ch, "d"))

/* 8. Tasks */
KEY_STEP(t_agenda,   a->mode == MODE_AGENDA)
KEY_STEP(t_ticked,   file_has(a, "Groceries.md", "- [x] garlic"))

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

/* --- the lessons --------------------------------------------------------- */

/* What each step says. `key` marks what to press or type: drawn
 * highlighted, without the backticks. */
static const Step L1[] = {
    { "This box is your guide. Each step says what to press, and moves on by itself once "
      "you have. `Ctrl-T` opens the lesson menu: skip, jump, or leave. Press `Enter` to start.",
      NULL, 0 },
    { "On the left: the notes. Press `j` (or `\xE2\x86\x93`) to move down the list.", k_down, 1 },
    { "`k` (or `\xE2\x86\x91`) moves up. Press `k`.", k_up, 1 },
    { "`G` jumps to the last note. Press `G`.", k_end, 1 },
    { "And `g` to the first. Press `g`.", k_home, 1 },
    { "`Tab` moves between the panes: the list, the preview (right), Backlinks and Links "
      "(bottom right). Press `Tab`.", f_preview, 0 },
    { "`Shift-Tab` goes the other way. Press `Shift-Tab` to come back to the list.", f_list, 0 },
    { "`?` shows every key, in one list. Press `?`.", m_help, 0 },
    { "`j` and `k` scroll it. `q` (or `Esc`) closes it: press `q`.", m_normal, 0 },
};

static const Step L2[] = {
    { "You can read and copy without opening an editor. Press `Enter` to start.", NULL, 0 },
    { "Put the bar on Reading practice (`j` and `k`) and press `\xE2\x86\x92` (or `l`) to go into "
      "the note.", in_reading, 0 },
    { "Now `\xE2\x86\x93` and `\xE2\x86\x91` move a cursor line through the text. Press "
      "`\xE2\x86\x93`.", r_down, 1 },
    { "`v` starts selecting lines. Press `v`, then `\xE2\x86\x93` twice.", r_select, 0 },
    { "`y` copies what is selected (to the clipboard, when there is one). Press `y`.",
      r_copy, 1 },
    { "`z` fills the window with the note. Press `z`.", r_zoom, 0 },
    { "`z` again puts it back. Press `z`.", r_unzoom, 0 },
    { "`\xE2\x86\x90` (or `h`, or `Esc`) leaves the note for the list. Press `\xE2\x86\x90`.",
      f_list, 0 },
};

static const char *const R3[] = { "My first note.md", "My notes.md", NULL };
static const Step L3[] = {
    { "Notes are Markdown files: `n` makes one, `e` edits it, `R` renames it, `D` deletes it, "
      "and `u` undoes that. Your editor opens for writing. Press `Enter` to start.", NULL, 0 },
    { "Press `n`, type `My first note` and press `Enter`. In the editor write a line, then save "
      "and quit (Vim: `Esc`, then `:wq` `Enter`; nano: `Ctrl-O`, `Enter`, `Ctrl-X`).", n_made, 0 },
    { "`e` opens the note in your editor again. With My first note selected, press `e`, add a "
      "line, save and quit.", n_edit, 1 },
    { "`R` renames it, and the links to it follow. Press `R`, make the name `My notes`, press "
      "`Enter`.", n_renamed, 0 },
    { "`D` deletes it, after asking. Press `D`, then `y`.", n_deleted, 0 },
    { "Deleted notes go to the trash, and `u` brings the last one back. Press `u`.", n_back, 0 },
};

static const Step L4[] = {
    { "[[Double brackets]] link one note to another. Links (bottom right) lists where this "
      "note points; Backlinks, what points here. Press `Enter` to start.", NULL, 0 },
    { "Select Links practice in the list (`j` and `k`).", l_on, 0 },
    { "`Shift-Tab` goes to the Links pane. Press `Shift-Tab`.", l_pane, 0 },
    { "Put the bar on Groceries and press `Enter`: you follow the link.", l_follow, 0 },
    { "`Backspace` (or `[`) goes back to where you were. Press `Backspace`.", l_back, 0 },
    { "`]` goes forward again. Press `]`.", l_follow, 0 },
    { "Press `Tab` until the Backlinks pane has the bar: the notes that link to Groceries.",
      l_backs, 0 },
    { "`Y` copies a link to the note you are on, ready to paste into another. Press `Y`.",
      l_copy, 1 },
};

static const Step L5[] = {
    { "Three ways to find things: by name, by the words inside, by tag. Press `Enter` to "
      "start.", NULL, 0 },
    { "`o` (or `Ctrl-P`) jumps to a note by its name. Press `o`, type `soup`, press `Enter`.",
      s_soup, 0 },
    { "`/` searches the text of every note. Press `/`, type `garlic`, press `Enter`.", s_garlic,
      0 },
    { "The list shows only the notes with garlic in them. `Esc` clears the search.", s_clear,
      0 },
    { "A #tag finds the notes with that tag. Press `/`, type `#recipe`, press `Enter`.", s_tag,
      0 },
    { "`Esc` clears it.", s_clear, 0 },
    { "`t` lists every tag, with how many notes have it. Press `t`.", s_tags, 0 },
    { "`Enter` on a tag shows its notes; `Esc` goes back to all of them. Press `Esc`.",
      s_untags, 0 },
};

static const Step L6[] = {
    { "Tags (#errands) and properties (the --- block at a note's top) say what a note is "
      "about. Press `Enter` to start.", NULL, 0 },
    { "Go to Groceries (`o`, `groceries`, `Enter`). Its properties show as a table at the top.",
      p_groc, 0 },
    { "`p` lists every property in the vault, and what kind each is. Press `p`.", p_props, 0 },
    { "`Esc` goes back to the notes.", p_unprops, 0 },
    { "Tags in the properties count too. Press `/`, type `#errands`, press `Enter`.",
      p_errands, 0 },
    { "`Esc` clears it.", s_clear, 0 },
};

static const Step L7[] = {
    { "A daily note is a page for today, in the daily folder. Press `Enter` to start.", NULL,
      0 },
    { "Press `d`: today's note opens in your editor. Write a line about today, save and "
      "quit.", d_daily, 1 },
    { "Every day gets its own, and links like [[2026-12-02]] point at days. The Daily "
      "notes chapter shows how to give them a template. Press `Enter`.", NULL, 0 },
};

static const char *const R8[] = { "Groceries.md", NULL };
static const Step L8[] = {
    { "A line like - [ ] garlic is a task. Add a date (\xF0\x9F\x93\x85 2026-12-24) and "
      "it is due then. Press `Enter` to start.", NULL, 0 },
    { "`a` lists every open task in the vault. Press `a`.", t_agenda, 0 },
    { "Put the bar on garlic and press `x`: it is ticked off in Groceries.", t_ticked, 0 },
    { "`Esc` (or `q`) closes the list.", m_normal, 0 },
};

static const char *const R9[] = { "Today's plan.md", NULL };
static const Step L9[] = {
    { "A template is a note that new notes start from: the notes in the templates "
      "folder. Press `Enter` to start.", NULL, 0 },
    { "`N` makes a note from a template. Press `N`.", tp_pick, 0 },
    { "Pick Meeting, press `Enter`, and name the note `Today's plan`. Save and quit the editor "
      "when it opens.", tp_made, 0 },
};

static const char *const R10[] = { "Inbox/Idea.md", NULL };
static const Step L10[] = {
    { "Folders are part of a note's name: Inbox/Idea is Idea, in Inbox. Press `Enter` to "
      "start.", NULL, 0 },
    { "Press `n`, type `Inbox/Idea`, press `Enter`; then save and quit the editor.", f_made, 0 },
    { "With Idea selected, press `D`, then `y`.", f_gone, 0 },
    { "`T` shows the trash: every deleted note, newest first. Press `T`.", f_trash, 0 },
    { "Put the bar on Idea and press `Enter`, then `Enter` again to put it back where it was.",
      f_restored, 0 },
    { "`Esc` leaves the trash.", f_untrash, 0 },
};

static const Step L11[] = {
    { "Settings are a text file, ~/.config/cnotes/config. cnotes config lists them all and "
      "where each came from; cnotes setup asks the questions again. Press `Enter`.", NULL, 0 },
    { "Some keys change settings for now: `#` turns line numbers on and off. Press `#`.",
      c_numbers, 1 },
    { "And `#` again.", c_numbers, 1 },
    { "Keys can be changed too: key = FROM TO in the config file. Press `Enter`.", NULL, 0 },
};

static const Step L12[] = {
    { "With tmux, cnotes keeps a terminal beside your notes. Press `Enter` to start.", NULL,
      0 },
    { "`$` opens a shell to the right; cnotes moves into tmux to make room. Press `$`.",
      x_shell, 1 },
    { "`Ctrl-b` then `\xE2\x86\x90` or `\xE2\x86\x92` moves between the two sides; `exit` closes "
      "the shell. Come back to this side and press `Enter`.", NULL, 0 },
};

static const Step L13[] = {
    { "Everything here is a command too: cnotes list, cnotes search garlic, cnotes new, "
      "cnotes tasks; --json for scripts. Press `Enter`.", NULL, 0 },
    { "And `:` runs them in here. Press `:`, type `tasks`, press `Enter` (`Tab` completes the "
      "name).", o_output, 0 },
    { "What it printed, in a box: `j` and `k` scroll it, `q` closes it.", m_normal, 0 },
    { "There are network tools too. Press `:`, type `subnet 192.168.1.0/24`, press `Enter`: "
      "the network's mask, broadcast and host range.", o_output, 0 },
    { "On the command line it is cnotes subnet (--split 26 cuts it in four). `q` closes it.",
      m_normal, 0 },
    { "Your vault is a folder of Markdown files, so Obsidian can open the same one; cnotes "
      "reads Obsidian's settings for it. Press `Enter`.", NULL, 0 },
    { "Every key is on one page: go to Guide/17 Cheat sheet (`o`, `cheat`, `Enter`). Its "
      "tables are drawn as tables.", o_cheat, 0 },
};

static const char *const R14[] = { "hosts/practice.md", NULL };
static const Step L14[] = {
    { "cnotes keeps a note for each computer you connect to, and writes each visit into "
      "it. This lesson uses a pretend computer, practice: nothing leaves this one. `Enter`.",
      NULL, 0 },
    { "`S` lists your saved sessions. Press `S`.", h_sess, 0 },
    { "`n` adds one: press `n`, type `practice`, press `Enter`.", h_made, 0 },
    { "With practice selected, press `C`: it opens beside your notes.", h_connect, 1 },
    { "In practice's window, type `hostname`, then `exit`: you come back here (else `Ctrl-b` "
      "`0`). Then press `Enter`. The visit is written in practice's note.", NULL, 0 },
};

static const Step L15[] = {
    { "That is the tour. Every chapter of the guide is a note in this vault: cnotes guide "
      "opens it any time. Press `Enter`.", NULL, 0 },
    { "Go to Start here (`o`, `start`, `Enter`): the guide's table of contents.", g_start, 0 },
};

#define LESSON(t, ch, needs, reset, s) { t, ch, needs, reset, s, sizeof s / sizeof s[0] }
static const Lesson LESSONS[] = {
    LESSON("Moving around", "Guide/00 Welcome.md", NULL, NULL, L1),
    LESSON("Reading a note", "Guide/04 Your first note.md", NULL, NULL, L2),
    LESSON("Your first note", "Guide/04 Your first note.md", NULL, R3, L3),
    LESSON("Links", "Guide/05 Link two notes.md", NULL, NULL, L4),
    LESSON("Finding things", "Guide/07 Finding things.md", NULL, NULL, L5),
    LESSON("Tags and properties", "Guide/06 Tags and properties.md", NULL, NULL, L6),
    LESSON("Daily notes", "Guide/08 Daily notes.md", NULL, NULL, L7),
    LESSON("Tasks", "Guide/09 Tasks and reminders.md", NULL, R8, L8),
    LESSON("Templates", "Guide/10 Templates.md", NULL, R9, L9),
    LESSON("Folders and the trash", "Guide/11 Folders, renaming and deleting.md", NULL, R10,
           L10),
    LESSON("Settings", "Guide/12 Settings.md", NULL, NULL, L11),
    LESSON("A terminal beside your notes", "Guide/15 Notes while you SSH.md", "tmux", NULL,
           L12),
    LESSON("Scripts and Obsidian", "Guide/13 Using cnotes from scripts.md", NULL, NULL, L13),
    LESSON("Sessions", "Guide/15 Notes while you SSH.md", "tmux", R14, L14),
    LESSON("The guide is yours", "Start here.md", NULL, NULL, L15),
};
#define NLESSONS ((int)(sizeof LESSONS / sizeof LESSONS[0]))

/* --- the tutorial's state ------------------------------------------------ */

static struct {
    int on;                 /* the box is showing */
    TutorialProgress p;     /* lesson, step (== nsteps: the lesson is done), done */
    int menu, msel;         /* Ctrl-T's menu */
    int missing;            /* the lesson's program is not installed */
    char said[160];         /* a word from the tutorial itself */
    int tick;               /* a step was just done: a check mark, till the next key */
    int misses;             /* keys since the step began that did not do it */
} T;

#define STUCK 12            /* keys without the step done: the box offers a way on */

static const char *const tut_finished =
    "That is the tutorial: all 15 lessons. The guide's chapters are notes here (Start here "
    "lists them); cnotes guide opens them any time. `Enter` closes this box.";

static void tut_rows(void)
{
    g_tut_rows = T.on;
}

static void save(void)
{
    tutorial_save(&T.p);
}

static void look_for_needs(void)
{
    const Lesson *l = T.p.lesson < NLESSONS ? &LESSONS[T.p.lesson] : NULL;
    T.missing = l && l->needs && !setup_have_any(l->needs);
}

/* Starts lesson n at its first step: the notes it changes are put back. */
static void start_lesson(App *a, int n)
{
    T.p.lesson = n;
    T.p.step = 0;
    T.said[0] = '\0';
    T.misses = 0;
    if (n < NLESSONS && LESSONS[n].reset) {
        for (const char *const *r = LESSONS[n].reset; *r; r++)
            tutorial_reset(a->root, *r);
        const Note *c = current(a);
        char *keep = c ? xstrdup(c->rel) : NULL;
        reload(a, keep);
        free(keep);
    }
    look_for_needs();
    save();
}

/* The next step, or the end of the lesson. */
static void advance(void)
{
    const Lesson *l = &LESSONS[T.p.lesson];
    T.said[0] = '\0';
    T.misses = 0;
    if (T.p.step < l->nsteps)
        T.p.step++;
    if (T.p.step >= l->nsteps)
        T.p.done |= 1u << T.p.lesson;
    save();
}

void tut_begin(App *a)
{
    const char *e = getenv("CNOTES_TUTORIAL");
    if (!e || !*e)
        return;
    int guide = !strcmp(e, "guide");
    unsetenv("CNOTES_TUTORIAL");            /* (not for what this cnotes starts) */
    if (guide) {
        long idx = vault_find_rel(&a->vault, "Start here");
        if (idx >= 0)
            select_note(a, (size_t)idx);
        return;
    }
    T.on = 1;
    tutorial_load(&T.p);
    if (T.p.lesson >= NLESSONS) {           /* all done: from the top */
        T.p.lesson = 0;
        T.p.step = 0;
    }
    if (T.p.step == 0)
        start_lesson(a, T.p.lesson);
    else
        look_for_needs();
    a->focus = FOCUS_LIST;
    a->mode = MODE_NORMAL;
    tut_rows();
}

int tutorial_lessons(void)
{
    return NLESSONS;
}

const char *tut_env(void)
{
    return T.on ? "CNOTES_TUTORIAL=1" : NULL;
}

/* i: install the lesson's program (as setup would). */
static void install_needs(void)
{
    const Lesson *l = &LESSONS[T.p.lesson];
    int pm = setup_pkg_manager();
    const char *pkg = NULL;
    for (int f = 0; f < FEAT_COUNT && !pkg; f++) {
        const SetupNeed *needs[4] = { NULL };
        size_t n = setup_needs(f, needs, 4);
        for (size_t i = 0; i < n && !pkg; i++)
            if (strstr(needs[i]->progs, l->needs))
                pkg = needs[i]->pkg[pm];
    }
    StrVec argv = {0};
    if (!pkg || setup_install_argv(pm, pkg, geteuid() == 0, &argv) != 0) {
        snprintf(T.said, sizeof T.said, "cnotes does not know how to install %s here: "
                 "install it yourself, or Ctrl-T to skip this lesson", l->needs);
        sv_free(&argv);
        return;
    }
    setup_run_here(&argv, "the tutorial");
    sv_free(&argv);
    look_for_needs();
    if (T.missing)
        snprintf(T.said, sizeof T.said, "%s is still not installed", l->needs);
}

/* What the box says now. */
static const char *saying(const App *a, char *buf, size_t n)
{
    if (T.said[0])
        return T.said;
    if (T.p.lesson >= NLESSONS)
        return tut_finished;
    const Lesson *l = &LESSONS[T.p.lesson];
    if (T.missing) {
        snprintf(buf, n, "This lesson needs %s, which is not installed. %s",
                 l->needs, a->set->install_offers
                 ? "Press i to install it (it may ask for your password), or Ctrl-T to skip."
                 : "Ask whoever looks after this computer, or Ctrl-T to skip.");
        return buf;
    }
    if (T.p.step >= l->nsteps) {
        if (T.p.lesson + 1 >= NLESSONS)
            return tut_finished;
        snprintf(buf, n, "Lesson done. More in the guide: %.*s. Press `Enter` for lesson %d, "
                 "%s.", (int)(strlen(l->chapter) - 3), l->chapter, T.p.lesson + 2,
                 LESSONS[T.p.lesson + 1].title);
        return buf;
    }
    if (T.misses >= STUCK && l->steps[T.p.step].done) {
        snprintf(buf, n, "%s (Stuck? `Ctrl-T`, then `n`, goes on to the next step.)",
                 l->steps[T.p.step].say);
        return buf;
    }
    return l->steps[T.p.step].say;
}

static int waits_for_enter(void)
{
    if (T.p.lesson >= NLESSONS || T.said[0])
        return 1;
    const Lesson *l = &LESSONS[T.p.lesson];
    return !T.missing && (T.p.step >= l->nsteps || !l->steps[T.p.step].done);
}

static void close_box(void)
{
    T.on = 0;
    T.menu = 0;
    tut_rows();
    clearok(stdscr, TRUE);
}

/* Enter on a step with nothing to do, or at the end of a lesson. */
static void go_on(App *a)
{
    if (T.said[0]) {
        T.said[0] = '\0';
        return;
    }
    if (T.p.lesson >= NLESSONS) {
        close_box();
        return;
    }
    const Lesson *l = &LESSONS[T.p.lesson];
    if (T.p.step < l->nsteps) {
        advance();
    } else if (T.p.lesson + 1 < NLESSONS) {
        start_lesson(a, T.p.lesson + 1);
    } else {
        T.p.lesson = NLESSONS;              /* all of them: kept as finished */
        save();
        close_box();
    }
}

static void key_menu_t(App *a, int ch)
{
    switch (ch) {
    case 'j': case KEY_DOWN:
        if (T.msel + 1 < NLESSONS)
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
        if (T.p.lesson < NLESSONS && T.p.step < LESSONS[T.p.lesson].nsteps)
            advance();
        else
            go_on(a);
        break;
    case 's':                               /* skip: on to the next */
        T.menu = 0;
        if (T.p.lesson + 1 < NLESSONS)
            start_lesson(a, T.p.lesson + 1);
        else
            go_on(a);
        break;
    case 'r':
        T.menu = 0;
        start_lesson(a, T.p.lesson < NLESSONS ? T.p.lesson : 0);
        break;
    case 'x':                               /* stop: keep the vault, lose the box */
        save();
        close_box();
        snprintf(a->msg, sizeof a->msg, "tutorial closed: cnotes tutorial picks it up again");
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
    if (ch != KEY_MOUSE && ch != KEY_RESIZE)
        T.tick = 0;                         /* (the check mark lasts till a key) */
    if (T.menu) {
        if (ch != KEY_MOUSE)
            key_menu_t(a, ch);
        return 1;
    }
    if (ch == CTRL('t')) {
        T.menu = 1;
        T.msel = T.p.lesson < NLESSONS ? T.p.lesson : 0;
        return 1;
    }
    if (T.missing && ch == 'i' && a->set->install_offers && a->mode == MODE_NORMAL) {
        install_needs();
        return 1;
    }
    if ((ch == '\n' || ch == KEY_ENTER) && a->mode == MODE_NORMAL && waits_for_enter()) {
        go_on(a);
        return 1;
    }
    return 0;
}

static const Step *step_now(void)
{
    if (!T.on || T.missing || T.p.lesson >= NLESSONS)
        return NULL;
    const Lesson *l = &LESSONS[T.p.lesson];
    return T.p.step < l->nsteps && l->steps[T.p.step].done ? &l->steps[T.p.step] : NULL;
}

void tut_before(App *a, int ch)
{
    const Step *s = step_now();
    if (s && s->before && s->done(a, ch)) {
        advance();                          /* (saved: the key may not come back) */
        T.tick = 1;
    }
}

void tut_after(App *a, int ch)
{
    const Step *s = step_now();
    if (s && !s->before && s->done(a, ch)) {
        advance();
        T.tick = 1;
    } else if (s && a->mode == MODE_NORMAL && ch != KEY_MOUSE && ch != KEY_RESIZE &&
               ch != ERR) {
        T.misses++;                         /* (typing in a prompt does not count) */
    }
}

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

/* One row of the box's text at (y, x): keys highlighted. */
static void put_marked(int y, int x, const char *row, const unsigned char *key, int len)
{
    int keyattr = A_BOLD | (g_color ? (int)COLOR_PAIR(CP_CODE) : 0);
    move(y, x);
    for (int i = 0; i < len; ) {
        int j = i;
        while (j < len && key[j] == key[i])
            j++;
        attrset(key[i] ? keyattr : (int)A_NORMAL);
        addnstr(row + i, j - i);
        i = j;
    }
    attrset(A_NORMAL);
}

static void draw_menu_t(int rows, int cols)
{
    int h = NLESSONS + 4, w = 60;
    if (w > cols - 2)
        w = cols - 2;
    if (h > rows - 2)
        h = rows - 2;
    if (h < 5 || w < 20)
        return;
    int y = (rows - h) / 2, x = (cols - w) / 2, done = 0;
    for (int i = 0; i < NLESSONS; i++)
        done += !!(T.p.done & (1u << i));
    char title[80];
    snprintf(title, sizeof title, " Tutorial: Ctrl-T \xC2\xB7 %d of %d done ", done, NLESSONS);
    if (g_color)
        attron(COLOR_PAIR(CP_HEAD));
    draw_box(y, x, h, w, title);
    if (g_color)
        attroff(COLOR_PAIR(CP_HEAD));
    int first = T.msel >= h - 4 ? T.msel - (h - 5) : 0;
    for (int i = first, r = 0; i < NLESSONS && r < h - 4; i++, r++) {
        char line[120];
        snprintf(line, sizeof line, "%s%s%2d. %s", T.p.done & (1u << i) ? "\xE2\x9C\x93" : " ",
                 i == T.p.lesson ? "\xE2\x96\xB8" : " ", i + 1, LESSONS[i].title);
        if (i == T.msel)
            attron(A_REVERSE);
        put(y + 1 + r, x + 2, w - 4, line);
        if (i == T.msel)
            attroff(A_REVERSE);
    }
    attron(A_DIM);
    put(y + h - 2, x + 2, w - 4, "Enter go \xC2\xB7 n next step \xC2\xB7 s skip \xC2\xB7 r again \xC2\xB7 "
        "x close");
    attroff(A_DIM);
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
    char title[160], buf[400];
    if (T.p.lesson < NLESSONS) {
        const Lesson *l = &LESSONS[T.p.lesson];
        int step = T.p.step < l->nsteps ? T.p.step + 1 : l->nsteps;
        snprintf(title, sizeof title, " Lesson %d/%d: %s \xC2\xB7 step %d/%d ",
                 T.p.lesson + 1, NLESSONS, l->title, step, l->nsteps);
        if ((int)strlen(title) > cols - 6)  /* (narrow: without the lesson's name) */
            snprintf(title, sizeof title, " Lesson %d/%d \xC2\xB7 step %d/%d ",
                     T.p.lesson + 1, NLESSONS, step, l->nsteps);
    } else {
        snprintf(title, sizeof title, " Tutorial ");
    }
    if (g_color)
        attron(COLOR_PAIR(CP_HEAD));
    draw_box(y, 0, h, cols, title);
    if (g_color)
        attroff(COLOR_PAIR(CP_HEAD));
    char said[600], plain[600];
    unsigned char key[600];
    snprintf(said, sizeof said, "%s%s", T.tick ? "\xE2\x9C\x93 " : "",
             saying(a, buf, sizeof buf));
    unmark(said, plain, key, sizeof plain);
    if (T.tick)
        key[0] = key[1] = key[2] = 1;       /* (the check mark, as bright as a key) */
    const char *row[3];
    int len[3];
    int n = wrap(plain, cols - 4, row, len, h - 2);
    for (int i = 0; i < n; i++)
        put_marked(y + 1 + i, 2, row[i], key + (row[i] - plain), len[i]);
    if (T.p.lesson < NLESSONS && cols >= 40) {   /* the lesson's steps: done, to do */
        const Lesson *l = &LESSONS[T.p.lesson];
        move(y + h - 1, 2);
        addstr(" ");
        for (int i = 0; i < l->nsteps; i++) {
            int got = i < T.p.step;
            if (got && g_color)
                attron(COLOR_PAIR(CP_CODE));
            addstr(got ? "\xE2\x97\x8F" : i == T.p.step ? "\xE2\x97\x89" : "\xE2\x97\x8B");
            if (got && g_color)
                attroff(COLOR_PAIR(CP_CODE));
        }
        addstr(" ");
    }
    const char *foot = " Ctrl-T lessons ";
    if ((int)strlen(foot) + 4 < cols) {
        attron(A_DIM);
        mvaddstr(y + h - 1, cols - (int)strlen(foot) - 2, foot);
        attroff(A_DIM);
    }
    if (T.menu) {
        draw_menu_t(rows - h, cols);
        *cy = -1;
        *cx = -1;
    }
}

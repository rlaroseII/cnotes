#ifndef UI_APP_H
#define UI_APP_H

/*
 * What the terminal UI's files share: its state (App), the screen layout,
 * and the functions one file calls in another. Only the ui_*.c files use
 * ncurses; everything they need from the notes comes from the core headers.
 *
 *   ui_tui.c      setup and the main loop
 *   ui_state.c    what is listed, selected and previewed; reloading
 *   ui_draw.c     everything drawn
 *   ui_preview.c  reading and copying in the preview
 *   ui_keys.c     prompts, pickers and normal-mode keys
 *   ui_mouse.c    the mouse
 *   ui_notes.c    actions on notes, the trash, tasks, the clipboard
 *   ui_ssh.c      beside a cnotes ssh session
 */
#include <ncurses.h>
#include <stddef.h>
#include <wchar.h>

#include "config.h"
#include "links.h"
#include "ops.h"
#include "tasks.h"
#include "util.h"
#include "vault.h"

enum { FOCUS_LIST, FOCUS_PREVIEW, FOCUS_BACK, FOCUS_LINKS, FOCUS_COUNT };
/* Bracketed paste (the terminal marks a paste: ESC [200~ ... ESC [201~). */
#define KEY_PASTE_BEGIN (KEY_MAX + 1)
#define KEY_PASTE_END   (KEY_MAX + 2)

enum { MODE_NORMAL, MODE_SEARCH, MODE_NEW, MODE_RENAME, MODE_PICK, MODE_SWITCH,
       MODE_HELP, MODE_DELETE, MODE_AGENDA, MODE_GOTO, MODE_RUN, MODE_MENU, MODE_RUNBOOK,
       MODE_TASKIN, MODE_TASKDEL, MODE_HELPWIN, MODE_ATTACHASK };
/* what the task list is editing in place (MODE_TASKIN): a new task, or the
 * one under the bar; and which of its fields has the cursor */
enum { TQ_NEW = 1, TQ_EDIT };
enum { TF_WORDS, TF_DUE };

/* A choice in the right-click menu: what it says, and the key it presses. */
typedef struct {
    const char *label;
    int key;
} MenuItem;
enum { CP_LINK = 1, CP_MISSING, CP_HEAD, CP_CODE, CP_LIST, CP_HIT, CP_KEPT };
enum { STYLE_PLAIN, STYLE_MISSING, STYLE_ATTACH, STYLE_MENTION, STYLE_SPOT };

#undef CTRL                     /* some ncurses headers have their own */
#define CTRL(c) ((c) & 0x1f)

#define UNDO_MAX 50             /* A row of the Sessions view (S): a host to connect to. */
typedef struct {
    char name[256];         /* the host, as cnotes ssh takes it */
    long note;              /* its host note, or -1 (only in ~/.ssh/config) */
    char where[960];        /* what ssh reaches: [user@]host[:port], or what is wrong */
    char folder[200];       /* its folder under the hosts folder, or "" */
    long long last;         /* when last connected (Unix time), or 0 */
    int live;               /* a tmux window has it open now */
    int proto;              /* PROTO_SSH, PROTO_TELNET, ... (hosts.h) */
    char info[200];         /* the device: model, os, site (its note's) */
    int state;              /* PROBE_* from the last status check (inventory.h) */
    long long seen;         /* when it last answered, or 0 */
} Session;

/* deletes u can undo, newest first */

typedef struct {
    char *root;             /* vault directory */
    const Settings *set;
    Vault vault;
    IdxVec view;            /* vault indices currently shown in the list */
    IdxVec viewhits;        /* text query: match count per row of `view` */
    size_t sel;             /* selected row in `view` */
    IdxVec back;            /* notes linking to the current note */
    MentionVec ment;        /* unlinked mentions of it, listed after `back` */
    size_t bsel, lsel;      /* selection in backlinks / links panes */
    size_t pscroll;         /* preview scroll, in wrapped rows */
    Buf disp;               /* the note as the preview shows it: embeds filled in */
    IdxVec dmap;            /* note offset -> disp offset (links_expand) */
    int disp_w, disp_tables;   /* the width its tables were laid out for, and how many */
    IdxVec hits;            /* text query: (start, end) offset pairs in disp */
    int scroll_to_hit;      /* scroll the preview to the first hit when drawn */
    StrVec tagnames;        /* tag pane contents */
    IdxVec tagcounts;
    size_t tsel;
    int tagview;            /* left pane shows tags instead of notes */
    StrVec propnames;       /* the All properties pane: names, counts, types */
    IdxVec propcounts, propkinds;
    size_t prsel;
    int propview;           /* left pane shows properties */
    int sessview;           /* left pane shows SSH sessions (S) */
    Session *sess;          /* its rows, last used first */
    size_t nsess, sesssel;
    /* the status check behind S: cnotes status, run apart every minute
     * while S shows; its answer, kept for sessions_load */
    int stat_pid, stat_fd;
    Buf stat_out;
    long long stat_at;      /* when it last finished (Unix time) */
    StrVec stat_names;
    IdxVec stat_state;
    StrVec stat_seen;
    int newsess;            /* the new-note prompt makes a session */
    MenuItem menu[8];       /* the right-click menu (MODE_MENU) */
    int nmenu, menusel, menuy, menux;
    int renaming_prop;      /* the rename box renames the selected property */
    TrashVec trash;         /* the trash pane: deleted notes, newest first */
    size_t trsel;
    int trashview;          /* left pane shows the trash */
    Buf trashtext;          /* the selected deleted note, for the preview */
    int restoring;          /* the rename box restores the selected deleted note */
    int purging;            /* the delete box deletes it from the trash for good */
    int zoom;               /* z: the note fills the window */
    int selecting;          /* v: lines selected in the preview */
    size_t sel_anchor;      /* where the selection started (a preview line) */
    IdxVec kept;            /* +: chunks kept for y, as pairs of preview lines */
    size_t cur;             /* the cursor line in the preview */
    IdxVec lnum;            /* each preview line's line in the file, 0 if none */
    int numbers;            /* # : line numbers shown */
    int numbers_chosen;     /* set or toggled: Vim is told to follow */
    StrVec undo_rel;        /* u: notes deleted this session (UNDO_MAX), in .trash, */
    StrVec undo_as;         /*    newest last, and where each was */
    StrVec picks;           /* template names in the picker */
    size_t psel;
    char tpl[256];          /* template chosen for the note being created */
    IdxVec sw;              /* quick switcher results */
    char delname[512];      /* note awaiting delete confirmation */
    char ssh_pane[64];      /* cnotes ssh: the session's tmux pane, "" if none */
    char ssh_host[256];     /*   its host */
    char ssh_note[600];     /*   and the host's note */
    int ssh_ended;          /*   the session has ended (its pane is gone) */
    int ssh_seen_end;       /*   and its window has been shown since */
    char home[64];          /* the tmux session this cnotes is the home of, or "" */
    int quit_armed;         /* q with connections open: a second q closes them */
    int quit_now;           /* :q said to quit */
    const char *hide_prefix;   /* the notes list leaves out notes under it (the tutorial's Guide/) */
    int kill_home;          /* on quitting: close the home session's windows too */
    StrVec hback, hfwd;     /* notes jumped from (Backspace, [) and back from (]) */
    StrVec urls;            /* the note's web links: the Links pane, after its notes */
    char sessq[128];        /* / in Sessions: only hosts that match */
    long ylinked;           /* Y just copied this note's link (index + 1): Y again, its path */
    StrVec run;             /* !: commands waiting for a yes */
    int run_local;          /* ...to run on this computer (no session open) */
    char run_state[300];    /* how the last ! ended: "exit 0", "stopped", "sent" */
    char run_title[200];    /* :ping and the like: the heading's words, not "on this computer" */
    char run_writes[40];    /* the SQL to send changes data (its verb): Y, not y */
    /* :runbook: the note's code blocks, one step at a time */
    StrVec *rb_steps;       /* each step's commands */
    size_t rb_n, rb_at;
    StrVec rb_log;          /* the run's record, a line per step */
    long long rb_t0;
    char rb_rel[512], rb_where[300];
    int rb_done, rb_skipped;
    int help_top;           /* a : command's output box: the first row shown */
    int help_rows, help_page; /*  how many rows it has (wrapped), and fit on screen */
    /* ?: Help (ui_help.c) */
    int hw_card, hw_ex;     /* the topic shown, the example selected in it (its n: More) */
    int hw_focus;           /*   0: the topics, 1: the card */
    int hw_top, hw_ttop;    /*   the card's first row shown; the topics' */
    int hw_follow;          /*   keep the selected example in view */
    int hw_rows, hw_page;   /*   the card's rows, and how many fit */
    int hw_seen;            /*   opened before (this session) */
    int hw_typing;          /*   / is being typed */
    int hw_from;            /*   the mode it goes back to: MODE_NORMAL, MODE_AGENDA */
    char hw_q[128];         /*   the filter */
    char *hw_put;           /*   Enter on note text: the text, while MODE_NEW asks which note */
    /* open_or_create made the note it selected (made_top: the first folder of its
     * path it made too, or ""); edit_note with drop_untouched removes such a note
     * again when the editor never wrote it (:q!) */
    int made_now, drop_untouched;
    char made_top[512];
    int hw_msel, hw_mdrag;  /*   the mouse: text selected in the card, and dragging */
    size_t hw_anchor, hw_lo, hw_hi;
    int ment_due;             /* unlinked mentions not yet found for this note */
    long long disk_checked;   /* auto_reload: when the files were last looked at, */
    unsigned long long disk_seen; /* and what vault_fingerprint said then */
    long long disk_cost;      /* how long that took, in ms */
    int msel, mdrag;        /* the mouse: text selected in the preview, and dragging */
    size_t manchor, mlo, mhi; /*   where the drag began; the selection, both ends in */
    long long mlast_ms;     /*   the last click, for double-clicks */
    size_t mlast_off;
    size_t delback;         /* how many notes link to it */
    TaskVec agenda;         /* open tasks, while the task list is open */
    size_t agsel;
    int taskq;              /* the task list's edit in place: TQ_*, or 0 */
    int taskfld;            /*   the field being typed in (TF_*): its text is in input */
    int taskrepl;           /*   its date is new to the cursor: typing replaces it */
    char taskwords[256];    /*   the words and the due date as typed (the other field's */
    char taskdue[64];       /*   text is kept here while the cursor is in one) */
    int task_y, task_wx, task_ww, task_dx, task_dw;  /* where its fields are drawn */
    int ag_y, ag_x, ag_w, ag_rows;  /* the task list's rows as drawn: the first's y, */
    size_t ag_first;        /*   x and width, how many, the first task shown */
    size_t swsel;
    int focus, mode;
    char query[256];        /* active search filter */
    char input[256];        /* text being typed in a prompt */
    size_t iback;           /* the prompt's cursor: bytes of input after it (0: at the end) */
    int sync_pid;           /* sync = on: a cnotes sync running beside the UI (0: none) */
    char sync_log[64];      /* where it writes what it says */
    long long sync_last;    /* when one last started (ms) */
    int sync_quiet;         /* "not set up" said once: not again */
    int fld_y, fld_x;       /* where the prompt's text is drawn (for a click into it) */
    size_t fld_from;        /* the byte of input shown first there (a long text scrolls) */
    StrVec tabc;            /* Tab completion: the choices being cycled */
    size_t tabi, tabpos;    /* which one is shown; where it goes in input */
    int tabbing;            /* the last key was Tab and cycles on */
    char tabhint[512];      /* the choices, shown under the text box */
    char msg[1600];         /* one-shot status message */
    StrVec out;             /* a : command's output, shown in ?'s box (NULL-ended) */
    char outtitle[200];     /*   and the command, for its frame */
    StrVec attach_ask;      /* a paste named these files: attach them? (MODE_ATTACHASK) */
} App;

typedef struct {
    int lw;                 /* left pane width */
    int rx, rw;             /* right side: x and width */
    int bh;                 /* backlinks/links height */
    int pv_h, pv_w;         /* preview text area */
} Layout;

#include "mdtable.h"

#define PROP_ROW '\x02'      /* a property row in the preview; its name ends at: */
#define PROP_NAME_END '\x03'

/* The preview's marks that take no column: property rows, table lines. */
static inline int zw_mark(char c)
{
    return c == PROP_ROW || c == PROP_NAME_END || c == MDT_ROW || c == MDT_HEAD;
}

extern int g_hit_attr;              /* ui_draw.c: how search matches are shown */
extern int g_theme;                 /* ui_draw.c: THEME_*, as in effect */
extern int g_color;                 /* ui_draw.c: colours are on */
extern int g_gutter;                /* ui_draw.c: line-number gutter, while drawing */
extern const IdxVec *g_lnum;
extern int g_mouse;                 /* ui_notes.c: the mouse is on */

/*
 * Length in bytes of the character at s, and in *cells the terminal columns
 * it takes: 2 for wide characters (CJK, most emoji), 0 for combining marks,
 * 1 otherwise. Tabs, control characters and invalid bytes are drawn as a
 * single cell by show_char(), so they count as 1. Inline: every wrapping
 * and drawing loop calls it once per character.
 */
static inline size_t char_cells(const char *s, int *cells)
{
    unsigned char b = (unsigned char)*s;
    if (b && b < 0x80) {                    /* ASCII: one byte, one cell */
        *cells = 1;
        return 1;
    }
    unsigned cp;
    size_t n = utf8_decode(s, &cp);
    if (n == 0) {
        *cells = 0;
        return 0;
    }
    if (cp >= UTF8_INVALID || cp < 0xA0) {
        *cells = 1;
        return n;
    }
    int w = wcwidth((wchar_t)cp);
    *cells = w < 0 ? 1 : w > 2 ? 2 : w;
    return n;
}

/*
 * The preview's word wrap, which drawing (ui_draw.c) and every position
 * function (wrap_row, wrap_pos, text_at) share so they agree on where each
 * character is. `p` is a character of the text starting at `s`, `c` its
 * cells, `col` the columns its row has used, `w` the width. Returns 1 if
 * it starts a new row. A word that does not fit on the row goes to the next
 * whole (one longer than the width is broken where it reaches the edge);
 * a space that does not fit is not drawn (*hidden) and takes no column,
 * so no row starts with the space it wrapped at.
 */
static inline int wrap_break(const char *s, const char *p, int c, int col, int w, int *hidden)
{
    *hidden = 0;
    if (c <= 0)
        return 0;                           /* (a combining mark joins its letter) */
    if (*p == ' ') {
        *hidden = col > 0 && col + c > w;
        return 0;
    }
    char prev = p > s ? p[-1] : '\n';
    if (*p != LINKS_EMBED_MARK && (prev == ' ' || prev == '\n' || prev == LINKS_EMBED_MARK ||
                                   zw_mark(prev))) {
        int word = 0;                       /* a word starts: does all of it fit? */
        for (const char *q = p; *q && *q != ' ' && *q != '\n' && *q != '\r' &&
             *q != LINKS_EMBED_MARK && !zw_mark(*q) && word <= w; ) {
            int qc;
            size_t n = char_cells(q, &qc);
            if (!n)
                break;
            word += qc;
            q += n;
        }
        if (col > 0 && col + word > w && word <= w)
            return 1;
    }
    return col > 0 && col + c > w;
}

/* ui_state.c */
void layout(int rows, int cols, Layout *l);
/* The screen's size, less the rows the tutorial's box takes at the bottom
 * (g_tut_rows: it is showing; tut_box_rows: how many it takes of `rows`,
 * enough for what it says now, up to two fifths of them; tut_text_rows:
 * how many rows what it says takes, `cols` wide). */
extern int g_tut_rows;
int tut_box_rows(int rows);
int tut_text_rows(int cols);
/* The note fills the window: z, or a window too narrow for the panes
 * (fewer than ZOOM_BELOW columns; a session beside cnotes, say). */
#define ZOOM_BELOW 50
int zoomed(const App *a);
void screen_size(int *rows, int *cols);
const Note *current(const App *a);
void refilter(App *a);
void recompute(App *a);
/* The preview's tables laid out again if the width changed (a resize, z, #). */
void display_refit(App *a);
void ensure_mentions(App *a);
void select_note(App *a, size_t note_idx);
const TrashItem *trash_cur(const App *a);
void trash_load(App *a);
void trash_refresh(App *a);
void age_of(long long when, char *buf, size_t n);
void reload(App *a, const char *keep);
/* Where note note_idx is in the list, or -1 if it is not shown. */
long find_in_view(const App *a, size_t note_idx);
long long now_ms(void);
int check_disk(App *a);
int check_self(App *a);     /* the program on disk replaced: says so, once */

/* ui_notes.c */
void mouse_drags(int on);
void edit_note(App *a, const Note *n);
/* edit_note for a note open_or_create just selected: when it made the note
 * and the editor leaves the file unwritten, the note is removed again. */
void edit_made(App *a);
void sync_bg_start(App *a);     /* ui_sync.c: sync = on */
int sync_bg_poll(App *a);
void sync_bg_wait(App *a);
void sync_at_exit(App *a);
int open_or_create(App *a, const char *raw);
void do_rename(App *a, const char *name);
void rename_property(App *a, const char *old, const char *name);
void ask_delete(App *a);
void do_delete(App *a);
void restore_note(App *a, const char *rel, const char *as);
void undo_delete(App *a);
void purge_note(App *a);
void open_daily(App *a);
void switch_refresh(App *a);
void agenda_load(App *a);
void due_summary(App *a, char *out, size_t n);
void tick_task(App *a);
/* n, e, d in the task list: a new task in a line of its own at the top, or
 * the one under the bar, edited in place, the cursor in field `fld` (TF_*);
 * Tab moves between its words and its due date (task_field), Enter saves
 * (task_prompt_done(a, 1)), Esc does not (-1). */
void task_prompt(App *a, int q, int fld);
void task_field(App *a, int fld);
void task_prompt_done(App *a, int r);
void task_click(App *a);                    /* the mouse while one is edited */
void agenda_mouse(App *a);                  /* the mouse in the task list */
void task_delete(App *a);
int copy_text(const App *a, const char *s, const char **via);
const char *clip_hint(void);
void link_mention(App *a);
void activate(App *a);

/* ui_draw.c */
void put(int y, int x, int w, const char *s);
int ulen(const char *s);
const char *note_label(const Note *n);
void draw_box(int y, int x, int h, int w, const char *title);
void draw(App *a, int *cy, int *cx);

/* ui_preview.c */
int gutter_width(const App *a);
void preview_size(const App *a, int *w, int *h);
size_t file_line(const App *a, size_t k);
const char *preview_text(const App *a);
size_t wrap_row(const char *s, int w, const char *stop);
void wrap_pos(const char *s, int w, const char *stop, size_t *row_out, int *col_out);
size_t text_at(const char *s, int w, size_t trow, int tcol);
void scroll_rows(App *a, long lines);
void scroll_preview(App *a, int dir);
size_t line_count(const char *s);
void line_rows(const App *a, size_t k, size_t *first, size_t *last);
void cursor_to_top(App *a);
void goto_lines(App *a, const char *spec);
void copy_preview(App *a);
int key_preview(App *a, int ch);

/* ui_ssh.c */
void draw_run(const App *a, int rows, int cols);
int no_session(App *a, const char *what);
void capture_screen(App *a);
void ask_run(App *a);
void run_commands(App *a);
/* :ping, :trace, :dns, :port, :http (kind NT_*, words after it) and
 * :capture: run here, the answer kept at the end of the note (ui_net.c). */
void net_check(App *a, int kind, const StrVec *words);
void capture_here(App *a, const StrVec *words);
/* :nmap: cnotes nmap in the terminal (on a host's note, with no target: that host). */
void nmap_here(App *a, const StrVec *words);
void machine_here(App *a, const char *tool, const StrVec *words);
/* V on a packet capture: termshark, else tshark or tcpdump in a pager:
 * the one linked on the bar's line, else (unless only_line) the note's
 * last. 1 if there was one (shown), 0 if not. */
int view_capture(App *a, int only_line);
/* The attachment link `name` as a file's path, or NULL (ui_attach.c). */
char *attachment_path(const App *a, const char *name);
/* :runbook: steps through the note's code blocks; y runs one, s skips it,
 * Esc stops; the run is recorded at the end of the note. */
void runbook_start(App *a);
void runbook_key(App *a, int ch);
void runbook_free(App *a);

/* ui_mouse.c */
void mouse_copy(App *a);
void mouse_event(App *a);
/* ncurses (6.6 and later) may read a press and its release together and
 * return KEY_MOUSE once: the main loop takes every report waiting
 * (mouse_reports) and hands each on as a KEY_MOUSE of its own (mouse_set);
 * whatever handles KEY_MOUSE reads it with mouse_take, not getmouse. */
int mouse_reports(MEVENT *out, int max);
void mouse_set(const MEVENT *ev);
int mouse_take(MEVENT *ev);

/* ui_keys.c */
void key_agenda(App *a, int ch);
void key_switch(App *a, int ch);
void key_pick(App *a, int ch);
void key_prompt(App *a, int ch);
int key_normal(App *a, int ch);

/* Sessions (ui_state.c, ui_ssh.c) */
void sessions_load(App *a);
const Session *session_cur(const App *a);
const Note *session_note(const App *a);
void connect_session(App *a);
void sftp_session(App *a);
void key_help(App *a, int ch);
size_t links_count(const App *a);
void show_session(App *a);
void nav_mark(App *a);
void nav_step(App *a, int back);
void place_save(const App *a);
int place_restore(App *a);
void copy_link(App *a);
void open_shell(App *a);
int home_quit(App *a, int armed);
int watch_session(App *a);
void leaving_message(const App *a);
void session_create(App *a, const char *typed);

/* ui_setup.c: runs `argv` with the terminal (sudo may ask for a password),
 * then waits for Enter to go back to `back`. An exit status up to `answers`
 * is an answer, not a failure (1: it found something). It, or -1. */
int setup_run_here(StrVec *argv, const char *back, int answers);

/* The tutorial (ui_tutorial.c): its box under the screen and the lessons. */
void tut_begin(App *a);                 /* at the start: $CNOTES_TUTORIAL */
int tut_key(App *a, int ch);            /* 1: the key was the tutorial's */
void tut_before(App *a, int ch);        /* the key, before it is handled */
void tut_after(App *a, int ch);         /* and after */
int tut_idle(App *a);                   /* no key for a while: 1 if the box changed */
void tut_end(void);                     /* cnotes ends: what the lesson started stops */
void tut_draw(App *a, int *cy, int *cx);
/* What the tutorial's step is about, for drawing: the pane (FOCUS_*, or
 * -1), whether a list item is the one to go to, the keys it wants (words
 * as the status bar shows them, space-separated; NULL: none). */
int tut_spot_pane(void);
int tut_spot_is(const char *name);
const char *tut_spot_keys(void);
const char *tut_lab_host(void);         /* a course: the lesson's host, for `$` */
char *tut_lab_console(void);            /* a course of devices: its console's line, or NULL */
const char *tut_env(void);              /* CNOTES_TUTORIAL=... for a new cnotes, or NULL */

/* ui_ssh.c: S's status check, started and read from the main loop. */
int status_tick(App *a);                /* 1: new answers (draw again) */
void status_stop(App *a);

/* ui_attach.c: pictures and files in notes.
 * put_target: the note things go into (the one on screen; from the trash or
 * Sessions, today's daily note, made if need be), or NULL (a->msg says
 * why). put_fresh: 0, said in a->msg, if the note changed on disk since it
 * was read. put_into: `text` at the note's end (properties into its own,
 * help_insert), then the note shown with those lines selected; 0, or -1
 * (a->msg says why). */
const Note *put_target(App *a);
int put_fresh(App *a, const Note *n);
int put_into(App *a, const Note *n, const char *text, char *why, size_t wn, size_t *first,
             size_t *last);
void paste_picture(App *a);                 /* Ctrl-V, P */
void attach_files(App *a, const StrVec *files);     /* :attach */
int paste_ask(App *a, const char *text);    /* a paste of file names: 1 if it asks */
void paste_answer(App *a, int ch);          /* its y, or not */
void view_picture(App *a);                  /* V */

/* ui_help.c: ?, Help: the topics and their examples (help.h). help_open
 * opens it, on `topic` if one is named (else the one shown last). */
void help_open(App *a, const char *topic);
void draw_helpwin(App *a, int rows, int cols, int *cy, int *cx);
void key_helpwin(App *a, int ch);
/* MODE_NEW asked which note Help's example goes into (a->hw_put): r 1 puts
 * it there (made if new), else back to Help. */
void help_put_named(App *a, int r);

/* ui_cmd.c: the : command line (a word: a cnotes command). 0: quit. */
int run_colon(App *a, const char *line);
void colon_complete(App *a);

/* The right-click menu (ui_mouse.c, ui_draw.c) */
void menu_open(App *a, int y, int x);
void key_menu(App *a, int ch);
void draw_menu(const App *a, int rows, int cols);

#endif

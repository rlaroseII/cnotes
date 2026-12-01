#define _XOPEN_SOURCE 700         /* wcwidth() */
#include "ui.h"

#include <ctype.h>
#include <locale.h>
#include <ncurses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#include "hosts.h"
#include "links.h"
#include "meta.h"
#include "ops.h"
#include "search.h"
#include "tasks.h"
#include "util.h"
#include "vault.h"

enum { FOCUS_LIST, FOCUS_PREVIEW, FOCUS_BACK, FOCUS_LINKS, FOCUS_COUNT };
enum { MODE_NORMAL, MODE_SEARCH, MODE_NEW, MODE_RENAME, MODE_PICK, MODE_SWITCH,
       MODE_HELP, MODE_DELETE, MODE_AGENDA, MODE_GOTO, MODE_RUN };
enum { CP_LINK = 1, CP_MISSING, CP_HEAD, CP_CODE, CP_LIST, CP_HIT, CP_KEPT };
enum { STYLE_PLAIN, STYLE_MISSING, STYLE_ATTACH, STYLE_MENTION };

#undef CTRL                     /* some ncurses headers have their own */
#define CTRL(c) ((c) & 0x1f)

#define UNDO_MAX 50             /* deletes u can undo, newest first */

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
    StrVec run;             /* !: commands waiting for a yes */
    int help_top, help_next;  /* ?: first line shown, and of the next page (0: none) */
    int ment_due;             /* unlinked mentions not yet found for this note */
    long long disk_checked;   /* auto_reload: when the files were last looked at, */
    unsigned long long disk_seen; /* and what vault_fingerprint said then */
    int msel, mdrag;        /* the mouse: text selected in the preview, and dragging */
    size_t manchor, mlo, mhi; /*   where the drag began; the selection, both ends in */
    long long mlast_ms;     /*   the last click, for double-clicks */
    size_t mlast_off;
    size_t delback;         /* how many notes link to it */
    TaskVec agenda;         /* open tasks, while the task list is open */
    size_t agsel;
    size_t swsel;
    int focus, mode;
    char query[256];        /* active search filter */
    char input[256];        /* text being typed in a prompt */
    StrVec tabc;            /* Tab completion: the choices being cycled */
    size_t tabi, tabpos;    /* which one is shown; where it goes in input */
    int tabbing;            /* the last key was Tab and cycles on */
    char tabhint[512];      /* the choices, shown under the text box */
    char msg[1600];         /* one-shot status message */
} App;

typedef struct {
    int lw;                 /* left pane width */
    int rx, rw;             /* right side: x and width */
    int bh;                 /* backlinks/links height */
    int pv_h, pv_w;         /* preview text area */
} Layout;

static int g_hit_attr = A_REVERSE;
/* Line numbers beside the preview: set by draw_text_pane for draw_preview. */
static int g_gutter;                        /* its width, 0 for none */
static const IdxVec *g_lnum;                /* file line of each line; NULL: k+1 */

static void layout(int rows, int cols, Layout *l)
{
    l->lw = cols / 3;
    if (l->lw < 20) l->lw = 20;
    if (l->lw > 36) l->lw = 36;
    l->rx = l->lw + 1;
    l->rw = cols - l->rx;
    l->bh = (rows - 1) / 3;
    if (l->bh < 5) l->bh = 5;
    if (l->bh > 9) l->bh = 9;
    l->pv_h = rows - 3 - l->bh;
    l->pv_w = l->rw - 2;
}

/* ------------------------------------------------------------------ state */

static const Note *current(const App *a)
{
    if (a->view.len == 0)
        return NULL;
    return &a->vault.notes[a->view.items[a->sel]];
}

static int text_query(const App *a)
{
    return a->query[0] && search_text_terms(a->query, NULL) > 0;
}

static void refilter(App *a)
{
    a->view.len = 0;
    a->viewhits.len = 0;
    search_notes(&a->vault, a->query, &a->view);
    if (text_query(a)) {
        IdxVec h = {0};
        for (size_t i = 0; i < a->view.len; i++) {
            h.len = 0;
            search_hits(a->vault.notes[a->view.items[i]].text, a->query, &h);
            iv_push(&a->viewhits, h.len / 2);
        }
        iv_free(&h);
    }
    if (a->sel >= a->view.len)
        a->sel = a->view.len ? a->view.len - 1 : 0;
}

static int ulen(const char *s);
static size_t char_cells(const char *s, int *cells);

#define PROP_ROW '\x02'      /* a property row in the preview; its name ends at: */
#define PROP_NAME_END '\x03'

/* The preview text: the properties (as a table, or as written, or not at
 * all, per the setting), then the note with its embeds filled in. */
static void build_display(App *a, const Note *n)
{
    Buf head = {0}, body = {0};
    if (a->set->props_mode == PROPS_SOURCE && n->body_off) {
        buf_add(&head, n->text, n->body_off);
    } else if (a->set->props_mode == PROPS_VISIBLE && n->props.len) {
        int w = 0;
        for (size_t k = 0; k < n->props.len; k++) {
            int c = ulen(n->props.items[k].name);
            if (c > w)
                w = c;
        }
        if (w > 18)
            w = 18;
        for (size_t k = 0; k < n->props.len; k++) {
            const Property *p = &n->props.items[k];
            int declared = vault_prop_type(&a->vault, p->name);
            int kind = declared >= 0 && p->kind != PROP_NULL && p->kind != PROP_OTHER ? declared
                                                                                    : p->kind;
            buf_add(&head, (char[]){ PROP_ROW }, 1);
            buf_adds(&head, p->name);
            for (int c = ulen(p->name); c < w; c++)
                buf_adds(&head, " ");
            buf_add(&head, (char[]){ PROP_NAME_END }, 1);
            buf_adds(&head, "  ");
            if (kind == PROP_CHECKBOX && p->values.len) {
                buf_adds(&head, strcmp(p->values.items[0], "true") == 0 ? "\xE2\x98\x91" : "\xE2\x98\x90");
            } else if (p->kind == PROP_NULL) {
                buf_adds(&head, "\xE2\x80\x94");                /* an em dash: empty */
            } else if (p->kind == PROP_OTHER) {
                buf_adds(&head, "(nested; see the file)");
            } else {
                int tags = str_ieq(p->name, "tags");
                for (size_t j = 0; j < p->values.len; j++) {
                    buf_adds(&head, j ? (tags ? " " : ", ") : "");
                    if (tags && p->values.items[j][0] != '#')
                        buf_adds(&head, "#");
                    for (const char *s = p->values.items[j]; *s; s++)
                        buf_add(&head, *s == '\n' ? " " : s, 1);
                }
            }
            buf_adds(&head, "\n");
        }
        buf_adds(&head, "\n");
    }
    links_expand(&a->vault, a->view.items[a->sel], &body, &a->dmap);
    for (size_t k = 1; k < a->dmap.len; k += 2)
        a->dmap.items[k] += head.len;       /* the table comes first */
    buf_add(&a->disp, head.s ? head.s : "", head.len);
    buf_add(&a->disp, body.s ? body.s : "", body.len);

    /* the file line of each preview line: a property row has its property's
     * line, the raw frontmatter its own, embedded text none */
    a->lnum.len = 0;
    if (a->set->props_mode == PROPS_SOURCE && n->body_off) {
        size_t l = 1;
        for (const char *p = head.s; p && *p; p++)
            if (*p == '\n')
                iv_push(&a->lnum, l++);
    } else if (head.len) {
        for (size_t k = 0; k < n->props.len; k++)
            iv_push(&a->lnum, n->props.items[k].line);
        iv_push(&a->lnum, 0);               /* the blank line after the table */
    }
    size_t pair = 0, raw_line = 1;
    const char *rp = n->text;
    for (const char *p = a->disp.s + head.len; *p; ) {
        size_t off = (size_t)(p - a->disp.s), num = 0;
        while (pair + 1 < a->dmap.len && a->dmap.items[pair + 1] < off)
            pair += 2;
        if (pair + 1 < a->dmap.len && a->dmap.items[pair + 1] == off) {
            const char *to = n->text + a->dmap.items[pair];
            for (; rp < to; rp++)
                raw_line += *rp == '\n';
            num = raw_line;
        }
        iv_push(&a->lnum, num);
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    buf_free(&head);
    buf_free(&body);
}

/* Recomputes everything that depends on which note is selected. */
static void recompute(App *a)
{
    a->back.len = 0;
    a->ment.len = 0;
    a->hits.len = 0;
    a->bsel = a->lsel = a->pscroll = 0;
    a->cur = 0;
    a->selecting = 0;
    a->kept.len = 0;
    a->scroll_to_hit = 0;
    buf_free(&a->disp);
    a->dmap.len = 0;
    const Note *n = current(a);
    if (!n)
        return;
    links_backlinks(&a->vault, a->view.items[a->sel], &a->back);
    a->ment_due = 1;                        /* found when the keys pause: they scan */
    build_display(a, n);                    /* every note, the slowest step here */
    if (text_query(a)) {
        search_hits(a->disp.s, a->query, &a->hits);
        a->scroll_to_hit = a->hits.len > 0;
    }
}

/* The unlinked mentions of the selected note, if not found yet. recompute
 * leaves them until the keys pause (or something needs them), so moving
 * through a large vault stays quick. */
static void ensure_mentions(App *a)
{
    if (!a->ment_due)
        return;
    a->ment_due = 0;
    a->ment.len = 0;
    if (current(a) && !a->trashview)
        links_mentions(&a->vault, a->view.items[a->sel], &a->ment);
}

static long find_in_view(const App *a, size_t note_idx)
{
    for (size_t i = 0; i < a->view.len; i++)
        if (a->view.items[i] == note_idx)
            return (long)i;
    return -1;
}

static void select_note(App *a, size_t note_idx)
{
    long pos = find_in_view(a, note_idx);
    if (pos < 0) {                  /* hidden by the filter: drop the filter */
        a->query[0] = '\0';
        refilter(a);
        pos = find_in_view(a, note_idx);
    }
    a->sel = pos < 0 ? 0 : (size_t)pos;
    recompute(a);
}

static const TrashItem *trash_cur(const App *a)
{
    return a->trashview && a->trsel < a->trash.len ? &a->trash.items[a->trsel] : NULL;
}

/* Reads the selected deleted note for the preview. */
static void trash_load(App *a)
{
    buf_free(&a->trashtext);
    a->pscroll = 0;
    a->cur = 0;
    a->selecting = 0;
    a->kept.len = 0;
    const TrashItem *t = trash_cur(a);
    if (!t)
        return;
    Buf rel = {0};
    buf_adds(&rel, ".trash/");
    buf_adds(&rel, t->rel);
    char *path = ops_note_path(a->root, rel.s);
    char *text = read_file(path);
    if (text)
        buf_adds(&a->trashtext, text);
    free(text);
    free(path);
    buf_free(&rel);
}

static void trash_refresh(App *a)
{
    trash_free(&a->trash);
    ops_trash_list(a->root, &a->trash);
    if (a->trsel >= a->trash.len)
        a->trsel = a->trash.len ? a->trash.len - 1 : 0;
    trash_load(a);
}

/* "just now", "5 min ago", "3 h ago", "yesterday", or the date */
static void age_of(long long when, char *buf, size_t n)
{
    long long d = (long long)cn_now() - when;
    if (d < 60) {
        snprintf(buf, n, "just now");
    } else if (d < 3600) {
        snprintf(buf, n, "%lld min ago", d / 60);
    } else if (d < 86400) {
        snprintf(buf, n, "%lld h ago", d / 3600);
    } else if (d < 2 * 86400) {
        snprintf(buf, n, "yesterday");
    } else {
        time_t t = (time_t)when;
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(buf, n, "%Y-%m-%d", &tm);
    }
}

/* Re-reads the vault and tries to keep `keep` (a path in the vault, or a
 * name) selected. */
static void reload(App *a, const char *keep)
{
    char *want = keep ? xstrdup(keep) : NULL;

    vault_free(&a->vault);
    if (vault_load(&a->vault, a->root) != 0)
        snprintf(a->msg, sizeof a->msg, "cannot reopen vault '%s'", a->root);
    links_add_date_links(&a->vault, a->set->daily_folder, a->set->daily_format);
    vault_exclude(&a->vault, a->set->exclude);
    if (a->trashview)
        trash_refresh(a);

    sv_free(&a->tagnames);
    iv_free(&a->tagcounts);
    vault_tags(&a->vault, &a->tagnames, &a->tagcounts);
    sv_free(&a->propnames);
    iv_free(&a->propcounts);
    iv_free(&a->propkinds);
    vault_props(&a->vault, &a->propnames, &a->propcounts, &a->propkinds);
    if (a->prsel >= a->propnames.len)
        a->prsel = a->propnames.len ? a->propnames.len - 1 : 0;
    if (a->tsel >= a->tagnames.len)
        a->tsel = a->tagnames.len ? a->tagnames.len - 1 : 0;

    a->sel = 0;
    refilter(a);
    long idx = -1;
    if (want) {
        idx = vault_find_rel(&a->vault, want);
        if (idx < 0)
            idx = vault_resolve(&a->vault, want);
    }
    if (idx >= 0)
        select_note(a, (size_t)idx);
    else
        recompute(a);
    free(want);
}

/* ---------------------------------------------------------------- actions */

/* Asks the terminal to report the mouse moving while a button is down
 * (mode 1002), which a drag needs: not every terminal does so with only what
 * ncurses asks for. Off again whenever another program gets the terminal. */
static int g_mouse;
static void mouse_drags(int on)
{
    if (!g_mouse)
        return;
    fputs(on ? "\033[?1002h" : "\033[?1002l", stdout);
    fflush(stdout);
}

static void edit_note(App *a, const Note *n)
{
    char *path = xstrdup(n->path);
    char *rel = xstrdup(n->rel);

    def_prog_mode();
    mouse_drags(0);
    endwin();
    pid_t pid = fork();
    if (pid == 0) {
        if (a->set->editor[0])
            setenv("CNOTES_EDITOR", a->set->editor, 1);
        setenv("CNOTES_VAULT", a->root, 1);     /* so editor plugins know the vault */
        if (a->numbers_chosen)                  /* and whether to number lines */
            setenv("CNOTES_LINE_NUMBERS", a->numbers ? "1" : "0", 1);
        else
            unsetenv("CNOTES_LINE_NUMBERS");
        /* The path is passed as $1, never spliced into the command string;
         * the editor variable is word-split on purpose ("code -w"). With no
         * editor configured, prefer nano: easier than vi for newcomers. */
        execlp("sh", "sh", "-c",
               "e=${CNOTES_EDITOR:-${VISUAL:-$EDITOR}}; "
               "if [ -z \"$e\" ]; then "
               "command -v nano >/dev/null 2>&1 && e=nano || e=vi; fi; "
               "exec $e \"$1\"",
               "sh", path, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int status;
        waitpid(pid, &status, 0);
        cn_log("editor on %s -> %d", path, WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
    reset_prog_mode();
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);

    reload(a, rel);
    free(path);
    free(rel);
}

/* Selects the note called `raw` (a title, path or alias), creating it per
 * the new-note settings if nothing matches. Returns 1 if a note is selected. */
static int open_or_create(App *a, const char *raw)
{
    while (*raw == ' ')
        raw++;
    size_t len = strlen(raw);
    while (len > 0 && raw[len - 1] == ' ')
        len--;
    if (len == 0) {
        snprintf(a->msg, sizeof a->msg, "invalid note name");
        return 0;
    }
    char *name = xstrndup(raw, len);
    char rel[512], err[400] = "";
    const Note *cur = current(a);
    if (ops_new_note_rel(a->set, cur ? cur->rel : NULL, name, rel, sizeof rel) != 0) {
        snprintf(a->msg, sizeof a->msg, "the note's name is too long");
        free(name);
        return 0;
    }

    long idx = vault_find_rel(&a->vault, rel);
    if (idx < 0 && !strchr(name, '/'))
        idx = vault_resolve(&a->vault, name);
    if (idx < 0 &&
        ops_new_note(&a->vault, a->set, rel, a->tpl[0] ? a->tpl : NULL,
                     err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
        free(name);
        return 0;
    }
    a->query[0] = '\0';
    a->tagview = 0;
    reload(a, idx >= 0 ? a->vault.notes[idx].rel : rel);
    free(name);
    return 1;
}

static size_t wrap_row(const char *s, int w, const char *stop);
static const char *line_at(const char *s, size_t k);
static void line_rows(const App *a, size_t k, size_t *first, size_t *last);
static void cursor_to_top(App *a);

/* The preview's text area: beside the list, or the whole window (z). */
static size_t line_count(const char *s);

/* Columns for line numbers: the widest number and a space; none in full
 * screen (z), whose point is copying clean text with the mouse. */
static int gutter_width(const App *a)
{
    if (!a->numbers || a->zoom)
        return 0;
    size_t most = 0;
    if (a->trashview) {
        most = line_count(a->trashtext.s ? a->trashtext.s : "");
    } else {
        for (size_t k = 0; k < a->lnum.len; k++)
            if (a->lnum.items[k] > most)
                most = a->lnum.items[k];
    }
    int d = 1;
    for (; most >= 10; most /= 10)
        d++;
    return d + 1;
}

static void preview_size(const App *a, int *w, int *h)
{
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    if (a->zoom) {
        *w = cols;
        *h = rows - 2;              /* a title row and the status bar */
        return;
    }
    Layout L;
    layout(rows, cols, &L);
    *w = L.pv_w - gutter_width(a);
    *h = L.pv_h;
}

/* The file line of preview line k (0: none), and the preview line showing
 * file line `want` (the first at or after it; `last`: at or before it). */
static size_t file_line(const App *a, size_t k)
{
    if (a->trashview)
        return k + 1;
    return k < a->lnum.len ? a->lnum.items[k] : 0;
}

/* What the preview shows: the note as drawn, or a note in the trash. */
static const char *preview_text(const App *a)
{
    if (a->trashview)
        return a->trashtext.s ? a->trashtext.s : "";
    return a->disp.s ? a->disp.s : "";
}

/* Scrolls the preview so the heading or block `anchor` of the current note
 * is at the top. Returns 0, or -1 (with a message) if the note has none. */
static int jump_to_anchor(App *a, const char *anchor)
{
    const Note *n = current(a);
    size_t at, lo, hi;
    if (!n)
        return -1;
    if (links_find_anchor(n->text, n->body_off, anchor, &at, &lo, &hi) != 0) {
        snprintf(a->msg, sizeof a->msg, "no %s '%s' in %s",
                 anchor[0] == '^' ? "block" : "heading",
                 anchor[0] == '^' ? anchor + 1 : anchor, n->title);
        return -1;
    }
    int w, h;
    preview_size(a, &w, &h);
    if (w < 1 || h < 1)
        return 0;
    size_t off = links_map_offset(&a->dmap, at);
    size_t total = wrap_row(a->disp.s, w, NULL);
    size_t max = total > (size_t)h ? total - (size_t)h : 0;
    size_t row = off < a->disp.len ? wrap_row(a->disp.s, w, a->disp.s + off) : total;
    a->pscroll = row < max ? row : max;
    return 0;
}

static void follow_link(App *a)
{
    const Note *n = current(a);
    if (!n || a->lsel >= n->nrefs)
        return;
    const LinkRef *ref = &n->refs[a->lsel];
    char *anchor = ref->anchor ? xstrdup(ref->anchor) : NULL;
    if (ref->link == LINKREF_SELF) {
        if (anchor)
            jump_to_anchor(a, anchor);
        free(anchor);
        return;
    }
    long target = n->link_idx[ref->link];
    if (target < 0 && ref->date) {          /* a date property: that day's note */
        char rel[512], err[400] = "";
        int created;
        time_t when = tasks_local_time(ref->date, 12 * 60);
        free(anchor);
        if (ops_daily_note(&a->vault, a->set, when, rel, sizeof rel, &created,
                           err, sizeof err) != 0) {
            snprintf(a->msg, sizeof a->msg, "%s", err);
            return;
        }
        reload(a, rel);
        if (current(a))
            edit_note(a, current(a));
        return;
    }
    char *name = xstrdup(n->links.items[ref->link]);   /* n dies on reload */

    if (target >= 0) {
        select_note(a, (size_t)target);
        if (anchor)
            jump_to_anchor(a, anchor);
    } else if (target == LINK_ATTACHMENT) {
        snprintf(a->msg, sizeof a->msg, "%s is an attachment, not a note", name);
    } else if (links_is_attachment_name(name)) {
        snprintf(a->msg, sizeof a->msg, "missing attachment: %s", name);
    } else if (open_or_create(a, name) && current(a)) {
        edit_note(a, current(a));
    }
    free(name);
    free(anchor);
}

static void do_rename(App *a, const char *name)
{
    if (!current(a))
        return;
    RenameReport rep;
    char err[400] = "";
    if (ops_rename(&a->vault, a->view.items[a->sel], name, 0, &rep, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "rename failed: %s", err);
        return;
    }
    char newrel[sizeof rep.new_rel];
    snprintf(newrel, sizeof newrel, "%s", rep.new_rel);
    reload(a, newrel);
    snprintf(a->msg, sizeof a->msg, "renamed; updated %zu link%s in %zu note%s",
             rep.links_changed, rep.links_changed == 1 ? "" : "s",
             rep.notes_changed, rep.notes_changed == 1 ? "" : "s");
}

static void rename_property(App *a, const char *old, const char *name)
{
    if (str_ieq(old, name) && strcmp(old, name) == 0)
        return;
    size_t changed, skipped;
    char err[400] = "", *keep = current(a) ? xstrdup(current(a)->rel) : NULL;
    char *was = xstrdup(old);
    if (ops_rename_property(&a->vault, was, name, 0, &changed, &skipped, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "rename failed: %s", err);
    } else {
        reload(a, keep);
        a->propview = 1;
        for (size_t k = 0; k < a->propnames.len; k++)
            if (str_ieq(a->propnames.items[k], name))
                a->prsel = k;
        snprintf(a->msg, sizeof a->msg, "renamed property %s to %s in %zu note%s%s", was, name,
                 changed, changed == 1 ? "" : "s",
                 skipped ? "; some notes already had it and were left" : "");
    }
    free(was);
    free(keep);
}

/* Asks for confirmation; the question is kept in a->input while it shows. */
static void ask_delete(App *a)
{
    const Note *n = current(a);
    if (!n)
        return;
    IdxVec back = {0};
    links_backlinks(&a->vault, a->view.items[a->sel], &back);
    size_t nb = back.len;
    iv_free(&back);
    char links[80] = "";
    if (nb)
        snprintf(links, sizeof links, " %zu note%s link%s to it.", nb,
                 nb == 1 ? "" : "s", nb == 1 ? "s" : "");
    snprintf(a->input, sizeof a->input, "%s '%s'?%s  y: yes, any other key: no",
             a->set->delete_permanent ? "Permanently delete" : "Delete",
             n->dup_title ? n->rel : n->title, links);
    snprintf(a->delname, sizeof a->delname, "%s", n->dup_title ? n->rel : n->title);
    a->delback = nb;
    a->mode = MODE_DELETE;
}

static void do_delete(App *a)
{
    if (!current(a))
        return;
    size_t keep = a->sel;
    char *name = xstrdup(current(a)->title), *rel_was = xstrdup(current(a)->rel);
    DeleteReport rep;
    char err[400] = "";
    if (ops_delete(&a->vault, a->set, a->view.items[a->sel], 0, &rep, err,
                   sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "delete failed: %s", err);
        free(name);
        free(rel_was);
        return;
    }
    reload(a, NULL);
    if (a->view.len) {              /* stay at the same row: the next note */
        a->sel = keep < a->view.len ? keep : a->view.len - 1;
        recompute(a);
    }
    char broken[96] = "";
    if (rep.backlinks)
        snprintf(broken, sizeof broken, "; %zu note%s linked to it",
                 rep.backlinks, rep.backlinks == 1 ? "" : "s");
    if (rep.permanent) {
        snprintf(a->msg, sizeof a->msg, "deleted %s%s", name, broken);
    } else {
        char *t = xstrdup(rep.moved_to + 7);                /* less .trash/ */
        t[strlen(t) - 3] = '\0';                            /* and .md */
        if (a->undo_rel.len == UNDO_MAX) {                  /* the oldest goes */
            free(a->undo_rel.items[0]);
            free(a->undo_as.items[0]);
            memmove(a->undo_rel.items, a->undo_rel.items + 1, --a->undo_rel.len * sizeof(char *));
            memmove(a->undo_as.items, a->undo_as.items + 1, --a->undo_as.len * sizeof(char *));
        }
        sv_push(&a->undo_rel, t);
        sv_push(&a->undo_as, xstrdup(rel_was));
        snprintf(a->msg, sizeof a->msg, "moved %s to the trash%s; u: undo, T: trash",
                 name, broken);
    }
    free(name);
    free(rel_was);
}

static void n_strip_md(char *s)
{
    size_t n = strlen(s);
    if (n > 3 && strcmp(s + n - 3, ".md") == 0)
        s[n - 3] = '\0';
}

/* A note that left the trash (restored, or deleted for good) can't be undone. */
static void forget_undo(App *a, const char *rel)
{
    for (size_t i = a->undo_rel.len; i-- > 0; )
        if (!strcmp(a->undo_rel.items[i], rel)) {
            free(a->undo_rel.items[i]);
            free(a->undo_as.items[i]);
            size_t rest = a->undo_rel.len - i - 1;
            memmove(a->undo_rel.items + i, a->undo_rel.items + i + 1, rest * sizeof(char *));
            memmove(a->undo_as.items + i, a->undo_as.items + i + 1, rest * sizeof(char *));
            a->undo_rel.len--;
            a->undo_as.len--;
        }
}

/* Puts .trash/<rel> back at <as>, then shows it. */
static void restore_note(App *a, const char *rel, const char *as)
{
    char err[400] = "", *r = xstrdup(rel), *dest = xstrdup(as);
    size_t n = strlen(dest);
    if (n > 3 && strcmp(dest + n - 3, ".md") == 0)
        dest[n - 3] = '\0';
    if (ops_restore(a->root, r, dest, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
    } else {
        Buf keep = {0};
        buf_adds(&keep, dest);
        buf_adds(&keep, ".md");
        a->trashview = 0;
        a->focus = FOCUS_LIST;
        a->query[0] = '\0';
        reload(a, keep.s);
        buf_free(&keep);
        forget_undo(a, r);
        if (a->undo_rel.len)
            snprintf(a->msg, sizeof a->msg, "restored %s (u again: %zu more)", dest,
                     a->undo_rel.len);
        else
            snprintf(a->msg, sizeof a->msg, "restored %s", dest);
    }
    free(r);
    free(dest);
}

/* u: puts back the notes deleted this session, the latest first. */
static void undo_delete(App *a)
{
    if (!a->undo_rel.len) {
        snprintf(a->msg, sizeof a->msg, "nothing to undo (T shows the trash)");
        return;
    }
    char *rel = xstrdup(a->undo_rel.items[a->undo_rel.len - 1]);
    char *as = xstrdup(a->undo_as.items[a->undo_as.len - 1]);
    n_strip_md(as);
    restore_note(a, rel, as);
    free(rel);
    free(as);
}

static void purge_note(App *a)
{
    const TrashItem *t = trash_cur(a);
    if (!t)
        return;
    char err[400] = "", *name = xstrdup(t->restore_as);
    if (ops_trash_purge(a->root, t->rel, err, sizeof err) != 0)
        snprintf(a->msg, sizeof a->msg, "%s", err);
    else
        snprintf(a->msg, sizeof a->msg, "deleted %s for good", name);
    forget_undo(a, t->rel);
    free(name);
    trash_refresh(a);
}

static void open_daily(App *a)
{
    char rel[512], err[400] = "";
    int created;
    if (ops_daily_note(&a->vault, a->set, cn_now(), rel, sizeof rel, &created,
                       err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "daily note: %s", err);
        return;
    }
    a->tagview = 0;
    a->query[0] = '\0';
    reload(a, rel);
    if (current(a))
        edit_note(a, current(a));
    if (err[0])
        snprintf(a->msg, sizeof a->msg, "warning: %s", err);
}

static void switch_refresh(App *a)
{
    a->sw.len = 0;
    search_fuzzy(&a->vault, a->input, &a->sw);
    if (a->swsel >= a->sw.len)
        a->swsel = a->sw.len ? a->sw.len - 1 : 0;
}

/* ---------------------------------------------------------------- drawing */

/*
 * Length in bytes of the character at s, and in *cells the terminal columns
 * it takes: 2 for wide characters (CJK, most emoji), 0 for combining marks,
 * 1 otherwise. Tabs, control characters and invalid bytes are drawn as a
 * single cell by show_char(), so they count as 1.
 */
static size_t char_cells(const char *s, int *cells)
{
    unsigned cp;
    size_t n = utf8_decode(s, &cp);
    if (n == 0) {
        *cells = 0;
        return 0;
    }
    if (cp < 0x80 || cp >= UTF8_INVALID || (cp >= 0x80 && cp < 0xA0)) {
        *cells = 1;
        return n;
    }
    int w = wcwidth((wchar_t)cp);
    *cells = w < 0 ? 1 : w > 2 ? 2 : w;
    return n;
}

/* Draws one character at (y, x). A tab becomes a space; control characters
 * and invalid bytes become '?', so nothing raw reaches the terminal. */
static void show_char(int y, int x, const char *p, size_t len)
{
    unsigned cp;
    utf8_decode(p, &cp);
    if (cp == '\t')
        mvaddch(y, x, ' ');
    else if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0) || cp >= UTF8_INVALID)
        mvaddch(y, x, '?');
    else
        mvaddnstr(y, x, p, (int)len);
}

/* Prints `s` in at most `w` columns, never splitting or half-showing a
 * character: a wide character that does not fit is left out. */
static void put(int y, int x, int w, const char *s)
{
    int col = 0;
    while (*s) {
        int c;
        size_t n = char_cells(s, &c);
        if (c == 0) {                   /* combining mark: joins the last one */
            if (col > 0)
                addnstr(s, (int)n);
            s += n;
            continue;
        }
        if (col + c > w)
            break;
        show_char(y, x + col, s, n);
        col += c;
        s += n;
    }
}

/* Width of `s` on screen, in columns. */
static int ulen(const char *s)
{
    int w = 0;
    while (*s) {
        int c;
        s += char_cells(s, &c);
        w += c;
    }
    return w;
}

/*
 * Wrapped row of `stop` in text starting at `s` (preview width `w`), or with
 * stop NULL the total number of rows. Uses exactly the wrapping rules of
 * pv_put(), so scroll limits and jump-to-match agree with what is drawn.
 */
static size_t wrap_row(const char *s, int w, const char *stop)
{
    size_t row = 0;
    int col = 0;
    for (const char *p = s; *p; ) {
        int c;
        size_t n = char_cells(p, &c);
        if (*p == '\r') {
            p += n;
            continue;
        }
        if (*p == '\n') {
            if (p == stop)
                return row;
            row++;
            col = 0;
            p += n;
            continue;
        }
        if (*p == LINKS_EMBED_MARK)         /* drawn as a 2-cell bar */
            c = 2;
        if (*p == PROP_ROW || *p == PROP_NAME_END) {
            if (p == stop)                  /* a property row starts here */
                return row;
            p += n;
            continue;
        }
        if (c > 0 && col > 0 && col + c > w) {
            row++;
            col = 0;
        }
        if (p == stop)
            return row;
        col += c;
        p += n;
    }
    return stop ? row : row + 1;
}

/* Where `stop` is drawn: its row (from the top of the text) and column. */
static void wrap_pos(const char *s, int w, const char *stop, size_t *row_out, int *col_out)
{
    size_t row = 0;
    int col = 0;
    for (const char *p = s; *p && p < stop; ) {
        int c;
        size_t n = char_cells(p, &c);
        if (*p == '\n') {
            row++;
            col = 0;
        } else if (*p != '\r' && *p != PROP_ROW && *p != PROP_NAME_END) {
            if (*p == LINKS_EMBED_MARK)
                c = 2;
            if (c > 0 && col > 0 && col + c > w) {
                row++;
                col = 0;
            }
            col += c;
        }
        p += n;
    }
    if (*stop && *stop != '\n' && *stop != PROP_ROW && *stop != PROP_NAME_END) {
        int c;                              /* stop itself may start the next row */
        char_cells(stop, &c);
        if (*stop == LINKS_EMBED_MARK)
            c = 2;
        if (c > 0 && col > 0 && col + c > w) {
            row++;
            col = 0;
        }
    }
    *row_out = row;
    *col_out = col;
}

/* The text drawn at row `trow` (from the top of the text), column `tcol`:
 * the character there, or the end of that row if the click is past it. */
static size_t text_at(const char *s, int w, size_t trow, int tcol)
{
    size_t row = 0, prev = 0;
    int col = 0;
    const char *p = s;
    while (*p) {
        int c;
        size_t n = char_cells(p, &c);
        if (*p == '\n') {
            if (row == trow)
                return (size_t)(p - s);
            row++;
            col = 0;
            p += n;
            continue;
        }
        if (*p == '\r' || *p == PROP_ROW || *p == PROP_NAME_END) {
            p += n;
            continue;
        }
        if (*p == LINKS_EMBED_MARK)
            c = 2;
        if (c > 0 && col > 0 && col + c > w) {
            if (row == trow)                /* past the end of a wrapped row */
                return prev;
            row++;
            col = 0;
        }
        if (row > trow || (row == trow && col + c > tcol))
            return (size_t)(p - s);
        col += c;
        prev = (size_t)(p - s);
        p += n;
    }
    return (size_t)(p - s);
}

/* True if `tok` occurs later on the same line as `p`. */
static int line_has(const char *p, const char *tok)
{
    size_t tl = strlen(tok);
    for (; *p && *p != '\n'; p++)
        if (strncmp(p, tok, tl) == 0)
            return 1;
    return 0;
}

/* True if a closing single '*' follows on the line: one that is not preceded
 * by a space and is not part of "**". `p` points just past the opening '*'. */
static int ital_closer(const char *p)
{
    for (const char *q = p + 1; *q && *q != '\n'; q++)
        if (*q == '*' && q[-1] != ' ' && q[-1] != '*' && q[1] != '*')
            return 1;
    return 0;
}

typedef struct {
    int y0, x0, w, h;
    size_t scroll, row;
    int col;
} PV;

/* Places one character of `cells` columns, wrapping first if it would not
 * fit; wrap_row() must follow the same rules. */
static void pv_put(PV *pv, const char *p, size_t len, int cells, int attr)
{
    int visible = pv->row >= pv->scroll && pv->row < pv->scroll + (size_t)pv->h;
    if (cells == 0) {               /* combining mark: joins the last character */
        if (visible && pv->col > 0) {
            attrset(attr);
            addnstr(p, (int)len);
        }
        return;
    }
    if (pv->col > 0 && pv->col + cells > pv->w) {
        pv->row++;
        pv->col = 0;
        visible = pv->row >= pv->scroll && pv->row < pv->scroll + (size_t)pv->h;
    }
    if (visible) {
        attrset(attr);
        show_char(pv->y0 + (int)(pv->row - pv->scroll), pv->x0 + pv->col, p, len);
    }
    pv->col += cells;
}

/* Markdown preview. Markers (#, **, *, `, list bullets) stay visible and are
 * only styled, so wrapped row counts never depend on the styling. Search
 * matches (`hits`: start, end offset pairs into n->text) are highlighted. */
static void draw_preview(const char *start, const IdxVec *hits,
                         int y0, int x0, int w, int h, size_t scroll)
{
    PV pv = { y0, x0, w, h, scroll, 0, 0 };
    int line_start = 1, heading = 0, quote = 0, fence = 0, fence_line = 0;
    int bold = 0, ital = 0, code = 0, link = 0, prop = 0;
    const char *mark_lo = NULL, *mark_hi = NULL;
    const char *line_p = start, *md_end = NULL;    /* a Markdown link ends there */
    size_t hi = 0, lineno = 0;

    for (const char *p = start; ; ) {
        if (line_start && g_gutter && pv.row >= scroll && pv.row < scroll + (size_t)h) {
            size_t num = g_lnum ? (lineno < g_lnum->len ? g_lnum->items[lineno] : 0) : lineno + 1;
            attr_t was;                     /* plain and dim, whatever the text's */
            short pair;
            attr_get(&was, &pair, NULL);
            attrset(A_DIM);
            if (num)
                mvprintw(y0 + (int)(pv.row - scroll), x0 - g_gutter, "%*zu", g_gutter - 1, num);
            attr_set(was, pair, NULL);
        }
        if (!*p)
            break;
        if (pv.row >= scroll + (size_t)h)
            break;
        if (*p == '\r') {
            p++;
            continue;
        }
        if (*p == '\n') {
            pv.row++;
            pv.col = 0;
            lineno++;
            if (!p[1])
                break;                      /* no number for the empty end */
            line_start = 1;
            heading = quote = fence_line = 0;
            bold = ital = code = link = prop = 0;   /* inline styles end with the line */
            mark_lo = mark_hi = NULL;
            md_end = NULL;
            p++;
            line_p = p;
            continue;
        }

        if (*p == PROP_ROW) {               /* a property: name, then its value */
            prop = 1;
            line_start = 0;
            p++;
            continue;
        }
        if (*p == PROP_NAME_END) {
            prop = 0;
            p++;
            continue;
        }
        if (*p == LINKS_EMBED_MARK) {       /* embedded text: a bar per level */
            if (pv.col > 0 && pv.col + 2 > pv.w) {  /* as wrap_row() does */
                pv.row++;
                pv.col = 0;
            }
            pv_put(&pv, "\xE2\x94\x82", 3, 1, COLOR_PAIR(CP_LINK));
            pv_put(&pv, " ", 1, 1, A_NORMAL);
            p++;
            continue;
        }
        if (line_start) {
            line_start = 0;
            const char *q = p;
            while (*q == ' ' || *q == '\t')
                q++;
            if (strncmp(q, "```", 3) == 0 || strncmp(q, "~~~", 3) == 0) {
                fence = !fence;
                fence_line = 1;
            } else if (!fence) {
                const char *r = q;
                while (*r == '#')
                    r++;
                if (r > q && r - q <= 6 && *r == ' ')
                    heading = 1;
                else if (*q == '>')
                    quote = 1;
                else if ((*q == '-' || *q == '*' || *q == '+') && q[1] == ' ') {
                    mark_lo = q;
                    mark_hi = q + 1;
                } else {
                    while (isdigit((unsigned char)*r))
                        r++;
                    if (r > q && (*r == '.' || *r == ')') && r[1] == ' ') {
                        mark_lo = q;
                        mark_hi = r + 1;
                    }
                }
            }
        }

        /* inline tokens: how many chars to style as one unit, and whether
         * this token closes the style after it is drawn */
        size_t toklen = 1;
        int closes = 0, in_marker = mark_lo && p >= mark_lo && p < mark_hi;

        if (!fence && !fence_line && !in_marker) {
            if (code) {
                if (*p == '`')
                    closes = 1;
            } else if (*p == '`') {
                if (line_has(p + 1, "`"))
                    code = 1;
            } else if (p[0] == '[' && p[1] == '[' && !link) {
                link = 1;
            } else if (p[0] == '[' && !link) {
                LinkSpan ms;
                if (links_md_at(p, line_p, &ms)) {
                    link = 1;
                    md_end = ms.close_end;
                }
            } else if (p[0] == '*' && p[1] == '*') {
                toklen = 2;
                if (bold)
                    closes = 1;
                else if (line_has(p + 2, "**"))
                    bold = 1;
                else
                    toklen = 1;
            } else if (*p == '*') {
                if (ital)
                    closes = 1;
                else if (p[1] != ' ' && p[1] != '\0' && ital_closer(p + 1))
                    ital = 1;
            }
        }

        int attr = A_NORMAL;
        if (fence || fence_line) {
            attr = COLOR_PAIR(CP_CODE);
        } else {
            if (heading)
                attr |= A_BOLD | COLOR_PAIR(CP_HEAD);
            if (quote)
                attr |= A_DIM;
            if (bold)
                attr |= A_BOLD;
            if (ital)
                attr |= A_UNDERLINE;
            if (code)
                attr |= COLOR_PAIR(CP_CODE);
            if (link)
                attr |= COLOR_PAIR(CP_LINK);
            if (in_marker)
                attr |= A_BOLD | COLOR_PAIR(CP_LIST);
            if (prop)
                attr |= A_DIM;
        }

        for (size_t k = 0; k < toklen; k++) {
            int cells;
            size_t l = char_cells(p, &cells), off = (size_t)(p - start);
            int ca = attr;
            while (hi + 1 < hits->len && hits->items[hi + 1] <= off)
                hi += 2;
            if (hi + 1 < hits->len && hits->items[hi] <= off)
                ca = g_hit_attr;
            pv_put(&pv, p, l, cells, ca);
            p += l;
        }

        if (closes) {
            if (code) code = 0;
            else if (toklen == 2) bold = 0;
            else ital = 0;
        }
        if (link && md_end && p >= md_end) {
            link = 0;
            md_end = NULL;
        } else if (link && !md_end && p[-1] == ']' && p - 2 >= start && p[-2] == ']') {
            link = 0;
        }
    }
    attrset(A_NORMAL);
}

typedef const char *(*LabelFn)(const App *a, size_t i, int *style);

static const char *note_label(const Note *n)
{
    return n->dup_title ? n->rel : n->title;    /* folder tells twins apart */
}

static const char *label_list(const App *a, size_t i, int *style)
{
    static char buf[600];
    (void)style;
    const char *t = note_label(&a->vault.notes[a->view.items[i]]);
    if (a->viewhits.len == a->view.len && a->viewhits.items[i]) {
        snprintf(buf, sizeof buf, "%s (%zu)", t, a->viewhits.items[i]);
        return buf;
    }
    return t;
}

static const char *label_back(const App *a, size_t i, int *style)
{
    if (i < a->back.len)
        return note_label(&a->vault.notes[a->back.items[i]]);
    static char buf[700];
    const Mention *m = &a->ment.items[i - a->back.len];
    const Note *n = &a->vault.notes[m->note];
    const char *s = n->text + m->off, *ls = s;
    while (ls > n->text && ls[-1] != '\n')
        ls--;
    while (*ls == ' ' || *ls == '\t')
        ls++;
    const char *from = ls, *dots = "";
    if (s - ls > 16) {                      /* start a few words before it */
        from = s - 12;
        while (from > ls && ((unsigned char)*from & 0xC0) == 0x80)
            from--;
        while (from < s && from[-1] != ' ')
            from++;
        dots = "\xE2\x80\xA6";               /* … */
    }
    const char *e = from;
    while (*e && *e != '\n' && *e != '\r' && e - from < 300)
        e++;
    snprintf(buf, sizeof buf, "%s: %s%.*s", note_label(n), dots, (int)(e - from), from);
    *style = STYLE_MENTION;
    return buf;
}

static const char *label_link(const App *a, size_t i, int *style)
{
    static char buf[1100];
    const Note *n = current(a);
    const LinkRef *r = &n->refs[i];
    long t = r->link == LINKREF_SELF ? 0 : n->link_idx[r->link];
    *style = t == LINK_MISSING ? STYLE_MISSING
           : t == LINK_ATTACHMENT ? STYLE_ATTACH : STYLE_PLAIN;
    snprintf(buf, sizeof buf, "%s%s%s", r->link == LINKREF_SELF ? "" : n->links.items[r->link],
             r->anchor ? "#" : "", r->anchor ? r->anchor : "");
    return buf;
}

static const char *label_tag(const App *a, size_t i, int *style)
{
    static char buf[320];
    (void)style;
    snprintf(buf, sizeof buf, "#%s (%zu)", a->tagnames.items[i], a->tagcounts.items[i]);
    return buf;
}

static const char *label_trash(const App *a, size_t i, int *style)
{
    static char buf[700];
    char age[32];
    (void)style;
    age_of(a->trash.items[i].deleted, age, sizeof age);
    snprintf(buf, sizeof buf, "%s  %s", a->trash.items[i].restore_as, age);
    return buf;
}

static const char *label_prop(const App *a, size_t i, int *style)
{
    static char buf[400];
    (void)style;
    snprintf(buf, sizeof buf, "%s (%zu) %s", a->propnames.items[i], a->propcounts.items[i],
             props_kind_name((int)a->propkinds.items[i]));
    return buf;
}

static void draw_pane(const App *a, int y, int x, int w, int h, const char *title,
                      size_t count, size_t sel, int focused, LabelFn label)
{
    char head[160];
    if (strchr(title, '('))                 /* caller wrote the count itself */
        snprintf(head, sizeof head, " %s", title);
    else
        snprintf(head, sizeof head, " %s (%zu)", title, count);
    int hattr = A_BOLD | (focused ? A_REVERSE : 0);
    attron(hattr);
    mvprintw(y, x, "%*s", w, "");
    put(y, x, w, head);
    attroff(hattr);

    int rows = h - 1;
    if (rows <= 0)
        return;
    size_t first = sel >= (size_t)rows ? sel - (size_t)rows + 1 : 0;
    for (int r = 0; r < rows && first + (size_t)r < count; r++) {
        size_t i = first + (size_t)r;
        int style = STYLE_PLAIN;
        const char *text = label(a, i, &style);
        int attr = 0;
        if (i == sel)
            attr |= focused ? A_REVERSE : A_UNDERLINE;
        if (style == STYLE_MISSING)
            attr |= COLOR_PAIR(CP_MISSING) | A_DIM;
        else if (style == STYLE_ATTACH || style == STYLE_MENTION)
            attr |= A_DIM;
        attron(attr);
        mvprintw(y + 1 + r, x, "%*s", w, "");
        put(y + 1 + r, x + 1, w - 1, text);
        attroff(attr);
    }
}

/* Clears a rectangle and draws a frame with a title on the top edge. */
static void draw_box(int y, int x, int h, int w, const char *title)
{
    for (int r = 0; r < h; r++)
        mvprintw(y + r, x, "%*s", w, "");
    mvhline(y, x + 1, ACS_HLINE, w - 2);
    mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2);
    mvvline(y + 1, x, ACS_VLINE, h - 2);
    mvvline(y + 1, x + w - 1, ACS_VLINE, h - 2);
    mvaddch(y, x, ACS_ULCORNER);
    mvaddch(y, x + w - 1, ACS_URCORNER);
    mvaddch(y + h - 1, x, ACS_LLCORNER);
    mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
    attron(A_BOLD);
    put(y, x + 2, w - 4, title);
    attroff(A_BOLD);
}

static void draw_pick(const App *a, int rows, int cols)
{
    int w = cols - 4 < 44 ? cols - 4 : 44;
    int shown = (int)a->picks.len;
    if (shown > rows - 8)
        shown = rows - 8;
    if (shown < 1)
        return;
    int h = shown + 2, y = (rows - h) / 2, x = (cols - w) / 2;
    draw_box(y, x, h, w, " Template ");
    size_t first = a->psel >= (size_t)shown ? a->psel - (size_t)shown + 1 : 0;
    for (int r = 0; r < shown && first + (size_t)r < a->picks.len; r++) {
        size_t i = first + (size_t)r;
        int attr = i == a->psel ? A_REVERSE : A_NORMAL;
        attron(attr);
        mvprintw(y + 1 + r, x + 1, "%*s", w - 2, "");
        put(y + 1 + r, x + 2, w - 4, a->picks.items[i]);
        attroff(attr);
    }
}

/* Quick switcher: prompt line, then ranked notes. Sets the cursor spot. */
static void draw_switch(const App *a, int rows, int cols, int *cy, int *cx)
{
    int w = cols - 4 < 72 ? cols - 4 : 72;
    int h = rows - 4 < 18 ? rows - 4 : 18;
    int y = 1, x = (cols - w) / 2;
    draw_box(y, x, h, w, " Open note ");

    char line[300];
    snprintf(line, sizeof line, "> %s", a->input);
    put(y + 1, x + 2, w - 4, line);
    int c = ulen(line);
    *cy = y + 1;
    *cx = x + 2 + (c < w - 5 ? c : w - 5);
    mvhline(y + 2, x + 1, ACS_HLINE, w - 2);

    int shown = h - 4;
    if (a->sw.len == 0) {
        attron(A_DIM);
        put(y + 3, x + 2, w - 4, a->input[0] ? "no match: Enter creates it" : "empty vault");
        attroff(A_DIM);
        return;
    }
    size_t first = a->swsel >= (size_t)shown ? a->swsel - (size_t)shown + 1 : 0;
    for (int r = 0; r < shown && first + (size_t)r < a->sw.len; r++) {
        size_t i = first + (size_t)r;
        const Note *n = &a->vault.notes[a->sw.items[i]];
        int ry = y + 3 + r, sel = i == a->swsel;
        if (sel)
            attron(A_REVERSE);
        mvprintw(ry, x + 1, "%*s", w - 2, "");
        put(ry, x + 2, w - 4, n->title);
        int tw = ulen(n->title);
        if (strcmp(n->rel, n->title) != 0 && tw + 4 < w - 4) {
            attron(A_DIM);
            put(ry, x + 4 + tw, w - 6 - tw, n->rel);
            attroff(A_DIM);
        }
        if (sel)
            attroff(A_REVERSE);
    }
}

static const char *const HELP[] = {
    "Move",
    "  j/k, arrows      move in the focused pane",
    "  Tab, Shift-Tab   switch pane: notes, backlinks, links",
    "  L                backlinks: link the selected unlinked mention",
    "  \xE2\x86\x92 \xE2\x86\x90             into the note's text and back: \xE2\x86\x91\xE2\x86\x93 move, v select,",
    "                   y copy, + keep chunks to copy together, z full screen",
    "  # :              line numbers on/off; :20 goes to line 20, :5-15 selects,",
    "                   :5-15 20-25 40 keeps those chunks for y",
    "  T                the trash: Enter puts a note back, D deletes it for good",
    "  u                undo a delete; again for the one before (this session)",
    "  p                all properties, with counts and types (Enter: notes with it,",
    "                   R: rename it in every note)",
    "  PgUp, PgDn       scroll the preview",
    "  mouse            click: select; double-click: open; wheel: scroll; in the",
    "                   text, drag copies exactly what it covers, double-click a word",
    "                   (Shift+drag: your terminal's own selection)",
    "  Ctrl-C           copy what is selected (right-click too); nothing: quit",
    "  o, Ctrl-P        quick switcher: type to fuzzy-find a note",
    "  Enter            notes: edit   backlinks: jump   links: follow",
    "Find",
    "  /                search text, or #tag; matches are highlighted",
    "  t                tag pane; Enter filters by the tag",
    "  Esc              clear the search, close the tag pane",
    "Change",
    "  e                edit in your editor",
    "  n, N             new note, new note from a template",
    "  d                today's daily note",
    "  a                tasks: overdue, today, upcoming; x ticks one off",
    "                   (a repeating task then comes back with its next date)",
    "  R                rename and update links to it",
    "  D                delete (moves it to the vault's .trash folder)",
    "  r                reload from disk",
    "  q                quit",
    "SSH (cnotes ssh HOST)",
    "  c                capture the session's screen into the host's note",
    "  !                in the note's text: run the command block under the bar",
    "                   (or the selected lines) in the session, after asking",
    NULL
};

/* Delete confirmation, in the middle of the screen so it cannot be missed. */
/* ------------------------------------------------------------ task list */

static void agenda_load(App *a)
{
    tasks_free(&a->agenda);
    tasks_collect(&a->vault, a->set->template_folder, 0, &a->agenda);
    if (a->agsel >= a->agenda.len)
        a->agsel = a->agenda.len ? a->agenda.len - 1 : 0;
}

/* "2 tasks due today, 1 overdue", or "" when nothing is due. */
static void due_summary(App *a, char *out, size_t n)
{
    TaskVec tv = {0};
    tasks_collect(&a->vault, a->set->template_folder, 0, &tv);
    int today = tasks_today(cn_now());
    size_t due = 0, late = 0;
    for (size_t i = 0; i < tv.len; i++) {
        if (tv.items[i].due && tv.items[i].due < today)
            late++;
        else if (tv.items[i].due == today)
            due++;
    }
    tasks_free(&tv);
    out[0] = '\0';
    if (due && late)
        snprintf(out, n, "%zu task%s due today, %zu overdue", due, due == 1 ? "" : "s", late);
    else if (due)
        snprintf(out, n, "%zu task%s due today", due, due == 1 ? "" : "s");
    else if (late)
        snprintf(out, n, "%zu overdue task%s", late, late == 1 ? "" : "s");
}

static void tick_task(App *a)
{
    if (a->agsel >= a->agenda.len)
        return;
    const Task *t = &a->agenda.items[a->agsel];
    char err[400] = "", *text = xstrdup(t->text);
    char *rel = xstrdup(a->vault.notes[t->note].rel);
    int next;
    if (tasks_complete(&a->vault, t, tasks_today(cn_now()), &next, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
    } else {
        reload(a, rel);
        if (next) {
            char date[16];
            tasks_fmt_date(next, date);
            snprintf(a->msg, sizeof a->msg, "done: %s; next one is due %s", text, date);
        } else {
            snprintf(a->msg, sizeof a->msg, "done: %s", text);
        }
    }
    agenda_load(a);
    free(text);
    free(rel);
}

static void draw_agenda(const App *a, int rows, int cols)
{
    int w = cols - 4 < 96 ? cols - 4 : 96;
    int h = rows - 4;
    int y = 1, x = (cols - w) / 2;
    char title[80];
    snprintf(title, sizeof title, " Tasks (%zu open) ", a->agenda.len);
    draw_box(y, x, h, w, title);
    int shown = h - 3;
    attron(A_DIM);
    put(y + h - 2, x + 2, w - 4, "j/k move  x done  Enter open the note  Esc close");
    attroff(A_DIM);
    if (a->agenda.len == 0) {
        put(y + 2, x + 3, w - 6, "No open tasks. A task is a line like:");
        attron(COLOR_PAIR(CP_CODE));
        put(y + 4, x + 5, w - 8, "- [ ] Call the plumber [due:: 2026-12-01]");
        attroff(COLOR_PAIR(CP_CODE));
        return;
    }
    int today = tasks_today(cn_now());
    size_t first = a->agsel >= (size_t)shown ? a->agsel - (size_t)shown + 1 : 0;
    for (int r = 0; r < shown && first + (size_t)r < a->agenda.len; r++) {
        size_t i = first + (size_t)r;
        const Task *t = &a->agenda.items[i];
        int ry = y + 1 + r, sel = i == a->agsel;
        char when[32] = "", hm[8] = "";
        int wattr = A_DIM;
        if (t->remind >= 0 && (t->due || t->kind == TASK_ROUTINE))
            tasks_fmt_time(t->remind, hm);
        if (t->kind == TASK_ROUTINE) {
            snprintf(when, sizeof when, "%s%s%s", hm, *hm ? " " : "", t->repeat);
            wattr = COLOR_PAIR(CP_LINK);
        } else if (t->due && t->due < today) {
            snprintf(when, sizeof when, "overdue");
            wattr = COLOR_PAIR(CP_MISSING) | A_BOLD;
        } else if (t->due == today) {
            snprintf(when, sizeof when, "today%s%s", *hm ? " " : "", hm);
            wattr = COLOR_PAIR(CP_HEAD) | A_BOLD;
        } else if (t->due) {
            char date[16];
            tasks_fmt_date(t->due, date);
            snprintf(when, sizeof when, "%s%s%s", date, *hm ? " " : "", hm);
        }
        if (sel)
            attron(A_REVERSE);
        mvprintw(ry, x + 1, "%*s", w - 2, "");
        if (!sel)
            attron(wattr);
        put(ry, x + 2, 16, when);
        if (!sel)
            attroff(wattr);
        const char *name = a->vault.notes[t->note].title;
        int nw = ulen(name) + 2;
        if (nw > (w - 22) / 3)
            nw = (w - 22) / 3;
        if (t->kind == TASK_REPEATING) {
            Buf tb = {0};
            buf_adds(&tb, t->text);
            buf_adds(&tb, "  \xE2\x86\xBB ");      /* ↻ */
            buf_adds(&tb, t->repeat);
            put(ry, x + 20, w - 22 - nw, tb.s);
            buf_free(&tb);
        } else if (t->text[0]) {
            put(ry, x + 20, w - 22 - nw, t->text);
        } else {
            if (!sel)
                attron(A_DIM);
            put(ry, x + 20, w - 22 - nw, "(empty task)");
            if (!sel)
                attroff(A_DIM);
        }
        if (!sel)
            attron(A_DIM);
        put(ry, x + w - 2 - nw, nw, name);
        if (!sel)
            attroff(A_DIM);
        if (sel)
            attroff(A_REVERSE);
    }
}

static void key_agenda(App *a, int ch)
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
    case '\n': case KEY_ENTER:
        if (a->agsel < a->agenda.len) {
            size_t note = a->agenda.items[a->agsel].note;
            a->tagview = 0;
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

static void draw_delete(const App *a, int rows, int cols)
{
    char links[96] = "";
    if (a->delback)
        snprintf(links, sizeof links, "%zu note%s link%s to it.", a->delback,
                 a->delback == 1 ? "" : "s", a->delback == 1 ? "s" : "");
    const char *what = a->purging ? "It leaves the trash for good; this cannot be undone."
        : a->set->delete_permanent ? "It will be deleted for good."
        : "It moves to the trash: T shows it, u puts it back.";
    const char *keys = "y  delete        any other key  cancel";

    int w = ulen(a->delname) + 6;
    if (ulen(what) + 6 > w) w = ulen(what) + 6;
    if (ulen(links) + 6 > w) w = ulen(links) + 6;
    if (ulen(keys) + 6 > w) w = ulen(keys) + 6;
    if (w > cols - 4)
        w = cols - 4;
    int h = a->delback ? 8 : 7;
    int y = (rows - h) / 2, x = (cols - w) / 2;

    attron(COLOR_PAIR(CP_MISSING));
    draw_box(y, x, h, w, a->set->delete_permanent || a->purging ? " Delete for good? "
                                                                : " Delete note? ");
    attroff(COLOR_PAIR(CP_MISSING));
    int r = y + 1;
    attron(A_BOLD);
    put(r++, x + 3, w - 6, a->delname);
    attroff(A_BOLD);
    r++;
    if (a->delback) {
        attron(COLOR_PAIR(CP_MISSING));
        put(r++, x + 3, w - 6, links);
        attroff(COLOR_PAIR(CP_MISSING));
    }
    put(r++, x + 3, w - 6, what);
    attron(A_DIM);
    put(y + h - 2, x + 3, w - 6, keys);
    attroff(A_DIM);
}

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
static void draw_run(const App *a, int rows, int cols)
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

/* Draws the preview text in [x0, x0 + w) with line numbers if on, then
 * lights up the cursor line, or the selected lines, across the pane. */
static void draw_text_pane(App *a, const IdxVec *hits, int y0, int x0, int w, int h)
{
    int g = gutter_width(a);
    g_gutter = g;
    g_lnum = a->trashview ? NULL : &a->lnum;
    draw_preview(preview_text(a), hits, y0, x0 + g, w - g, h, a->pscroll);
    g_gutter = 0;
    if (a->msel) {                          /* text selected with the mouse */
        const char *t = preview_text(a);
        int tw = w - g > 0 ? w - g : 1;
        size_t r0, r1;
        int c0, c1, cells = 1;
        wrap_pos(t, tw, t + a->mlo, &r0, &c0);
        wrap_pos(t, tw, t + a->mhi, &r1, &c1);
        if (t[a->mhi] && t[a->mhi] != '\n')
            char_cells(t + a->mhi, &cells);
        c1 += t[a->mhi] == LINKS_EMBED_MARK ? 2 : cells > 0 ? cells : 1;
        for (size_t r = r0; r <= r1; r++) {
            if (r < a->pscroll || r >= a->pscroll + (size_t)h)
                continue;
            int xs = r == r0 ? c0 : 0, xe = r == r1 ? c1 : tw;
            if (xe > tw)
                xe = tw;
            if (xe > xs)
                mvchgat(y0 + (int)(r - a->pscroll), x0 + g + xs, xe - xs, A_REVERSE, 0, NULL);
        }
        return;
    }
    if (a->focus != FOCUS_PREVIEW && !a->zoom)
        return;
    size_t first, last, f2, l2;
    for (size_t i = 0; i + 1 < a->kept.len; i += 2) {      /* kept chunks */
        line_rows(a, a->kept.items[i], &first, &l2);
        line_rows(a, a->kept.items[i + 1], &f2, &last);
        for (size_t r = first; r <= last; r++)
            if (r >= a->pscroll && r < a->pscroll + (size_t)h)
                mvchgat(y0 + (int)(r - a->pscroll), x0, w,
                        has_colors() ? A_NORMAL : A_UNDERLINE, has_colors() ? CP_KEPT : 0, NULL);
    }
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    line_rows(a, lo, &first, &l2);
    line_rows(a, hi, &f2, &last);
    for (size_t r = first; r <= last; r++)
        if (r >= a->pscroll && r < a->pscroll + (size_t)h)
            mvchgat(y0 + (int)(r - a->pscroll), x0, w, a->selecting ? A_REVERSE : A_REVERSE | A_DIM,
                    0, NULL);
}

/* Centred box with a one-line text field, for new note and rename. Puts the
 * cursor at the end of the text; long text scrolls to keep the end shown. */
static void draw_input(const App *a, int rows, int cols, int *cy, int *cx)
{
    char title[600], info[600] = "";
    const char *keys = a->mode == MODE_RENAME ? "Enter  rename        Esc  cancel"
                                              : "Enter  create        Esc  cancel";
    if (a->mode == MODE_RENAME && a->restoring) {
        snprintf(title, sizeof title, " Put back '%s' ", a->input[0] ? a->input : a->delname);
        snprintf(info, sizeof info, "Where it goes; change it to put it elsewhere (Tab: folders).");
        keys = "Enter  put back        Esc  cancel";
    } else if (a->mode == MODE_RENAME && a->renaming_prop) {
        snprintf(title, sizeof title, " Rename property '%s' ", a->delname);
        snprintf(info, sizeof info, "In %zu note%s; links and values stay as they are.",
                 a->delback, a->delback == 1 ? "" : "s");
    } else if (a->mode == MODE_RENAME) {
        snprintf(title, sizeof title, " Rename '%s' ", a->delname);
        if (a->delback)
            snprintf(info, sizeof info, "%zu note%s link%s here; %s updated.", a->delback,
                     a->delback == 1 ? "" : "s", a->delback == 1 ? "s" : "",
                     a->delback == 1 ? "its link will be" : "their links will be");
    } else if (a->tpl[0]) {
        snprintf(title, sizeof title, " New note from %s ", a->tpl);
    } else {
        snprintf(title, sizeof title, " New note ");
    }
    if (a->mode == MODE_NEW)
        snprintf(info, sizeof info, "Title, or folder/title (Tab: folders). An existing note opens.");
    if (a->tabhint[0])
        snprintf(info, sizeof info, "Tab: %s", a->tabhint);

    int w = 56;
    if (ulen(title) + 6 > w) w = ulen(title) + 6;
    if (ulen(info) + 6 > w) w = ulen(info) + 6;
    if (w > cols - 4)
        w = cols - 4;
    int h = 7;
    int y = (rows - h) / 2, x = (cols - w) / 2;

    draw_box(y, x, h, w, title);
    int fw = w - 6;                         /* the field, in cells */
    if (fw < 2)
        return;
    const char *s = a->input;
    int cells = ulen(s);
    while (cells > fw - 1 && *s) {          /* drop from the left until it fits */
        int c;
        s += char_cells(s, &c);
        cells -= c;
    }
    attron(A_REVERSE);
    mvprintw(y + 2, x + 3, "%*s", fw, "");
    put(y + 2, x + 3, fw, s);
    attroff(A_REVERSE);
    if (info[0]) {
        if (a->mode == MODE_RENAME)
            attron(COLOR_PAIR(CP_LINK));
        put(y + 3, x + 3, fw, info);
        if (a->mode == MODE_RENAME)
            attroff(COLOR_PAIR(CP_LINK));
    }
    attron(A_DIM);
    put(y + h - 2, x + 3, fw, keys);
    attroff(A_DIM);
    *cy = y + 2;
    *cx = x + 3 + cells;
}

/* The key list; when the window is too short for it, Space shows the rest. */
static void draw_help(App *a, int rows, int cols)
{
    int n = 0;
    while (HELP[n])
        n++;
    int w = 4;
    for (int i = 0; i < n; i++)             /* widest line, plus the frame */
        if (ulen(HELP[i]) + 4 > w)
            w = ulen(HELP[i]) + 4;
    if (w > cols - 4)
        w = cols - 4;
    int h = n + 2 < rows - 2 ? n + 2 : rows - 2;
    if (h < 3)
        h = 3;
    if (a->help_top >= n)
        a->help_top = 0;
    int top = a->help_top;
    a->help_next = top + (h - 2) < n ? top + (h - 2) : 0;
    int y = (rows - h) / 2, x = (cols - w) / 2;
    draw_box(y, x, h, w, a->help_next ? " Keys  (Space: more, any other key closes) "
                         : top ? " Keys, continued  (any key closes) " : " Keys  (any key closes) ");
    for (int i = top; i < n && i - top < h - 2; i++) {
        int sect = HELP[i][0] != ' ';
        if (sect)
            attron(A_BOLD);
        put(y + 1 + i - top, x + 2, w - 4, HELP[i]);
        if (sect)
            attroff(A_BOLD);
    }
}

/* Draws the screen and reports the cursor spot (cy, cx), or -1 to hide it. */
static void draw(App *a, int *cy, int *cx)
{
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    erase();
    *cy = *cx = -1;

    if (rows < 14 || cols < 50) {
        mvaddstr(0, 0, "Terminal too small");
        return;
    }
    Layout L;
    layout(rows, cols, &L);
    const Note *n = current(a);

    if (a->zoom && (n || a->trashview)) {   /* z: just the note, edge to edge */
        const TrashItem *t = trash_cur(a);
        attron(A_BOLD | A_REVERSE);
        mvprintw(0, 0, "%*s", cols, "");
        put(0, 1, cols - 2, a->trashview ? (t ? t->restore_as : "") : note_label(n));
        attroff(A_BOLD | A_REVERSE);
        IdxVec none = {0};
        draw_text_pane(a, a->trashview ? &none : &a->hits, 1, 0, cols, rows - 2);
        goto status;
    }

    if (a->trashview)
        draw_pane(a, 0, 0, L.lw, rows - 1, "Trash", a->trash.len, a->trsel,
                  a->focus == FOCUS_LIST, label_trash);
    else if (a->propview)
        draw_pane(a, 0, 0, L.lw, rows - 1, "Properties", a->propnames.len, a->prsel,
                  a->focus == FOCUS_LIST, label_prop);
    else if (a->tagview)
        draw_pane(a, 0, 0, L.lw, rows - 1, "Tags", a->tagnames.len, a->tsel,
                  a->focus == FOCUS_LIST, label_tag);
    else
        draw_pane(a, 0, 0, L.lw, rows - 1, "Notes", a->view.len, a->sel,
                  a->focus == FOCUS_LIST, label_list);
    mvvline(0, L.lw, ACS_VLINE, rows - 1);

    if (a->trashview) {                 /* the deleted note, and what to do */
        const TrashItem *t = trash_cur(a);
        int ta = A_BOLD | (a->focus == FOCUS_PREVIEW ? A_REVERSE : 0);
        attron(ta);
        put(0, L.rx + 1, L.rw - 2, t ? t->restore_as : "The trash is empty");
        attroff(ta);
        if (t) {
            char age[32], info[700];
            age_of(t->deleted, age, sizeof age);
            snprintf(info, sizeof info, "deleted %s, in .trash/%s.md", age, t->rel);
            int tx = L.rx + 1 + ulen(t->restore_as) + 2;
            attron(A_DIM);
            if (tx < L.rx + L.rw - 4)
                put(0, tx, L.rx + L.rw - 1 - tx, info);
            attroff(A_DIM);
            IdxVec none = {0};
            draw_text_pane(a, &none, 1, L.rx + 1, L.pv_w, L.pv_h);
        } else {
            put(2, L.rx + 1, L.pv_w, a->set->delete_permanent
                ? "Deleted notes are removed for good (delete_mode = permanent)."
                : "Notes you delete with D land here, and can be put back.");
        }
        mvhline(1 + L.pv_h, L.rx, ACS_HLINE, L.rw);
        int by = 2 + L.pv_h;
        attron(A_DIM);
        put(by + 1, L.rx + 1, L.rw - 2, "Enter  put it back (you can change where)");
        put(by + 2, L.rx + 1, L.rw - 2, "D      delete it for good");
        put(by + 3, L.rx + 1, L.rw - 2, "Esc    back to your notes");
        attroff(A_DIM);
        goto status;
    }

    /* title row: name, then this note's tags */
    const char *ttl = n ? note_label(n) : "(no notes)";
    int ta = A_BOLD | (a->focus == FOCUS_PREVIEW ? A_REVERSE : 0);    /* the focus */
    attron(ta);
    put(0, L.rx + 1, L.rw - 2, ttl);
    attroff(ta);
    if (n && n->tags.len) {
        Buf tg = {0};
        for (size_t k = 0; k < n->tags.len; k++) {
            buf_adds(&tg, " #");
            buf_adds(&tg, n->tags.items[k]);
        }
        int tx = L.rx + 1 + ulen(ttl) + 1;
        if (tx < L.rx + L.rw - 4) {
            attron(A_DIM | COLOR_PAIR(CP_LINK));
            put(0, tx, L.rx + L.rw - 1 - tx, tg.s);
            attroff(A_DIM | COLOR_PAIR(CP_LINK));
        }
        buf_free(&tg);
    }

    if (n) {
        const char *body = a->disp.s;
        if (a->scroll_to_hit) {         /* first match at least 2 rows down */
            a->scroll_to_hit = 0;
            size_t k = 0;
            if (a->hits.len) {
                int pw, ph;
                preview_size(a, &pw, &ph);
                size_t total = wrap_row(body, pw, NULL);
                size_t max = total > (size_t)ph ? total - (size_t)ph : 0;
                size_t row = wrap_row(body, pw, body + a->hits.items[k]);
                size_t want = row > 2 ? row - 2 : 0;
                a->pscroll = want < max ? want : max;
            }
        }
        (void)body;
        draw_text_pane(a, &a->hits, 1, L.rx + 1, L.pv_w, L.pv_h);
    } else {
        put(2, L.rx + 1, L.pv_w, "No notes here. Press n to create one.");
    }
    mvhline(1 + L.pv_h, L.rx, ACS_HLINE, L.rw);

    int by = 2 + L.pv_h, half = L.rw / 2;
    char bhead[96];
    if (a->ment.len)
        snprintf(bhead, sizeof bhead, "Backlinks (%zu) + %zu unlinked", a->back.len, a->ment.len);
    else
        snprintf(bhead, sizeof bhead, "Backlinks (%zu)", a->back.len);
    draw_pane(a, by, L.rx, half, L.bh, bhead, a->back.len + a->ment.len, a->bsel,
              a->focus == FOCUS_BACK, label_back);
    mvvline(by, L.rx + half, ACS_VLINE, L.bh);
    draw_pane(a, by, L.rx + half + 1, L.rw - half - 1, L.bh, "Links",
              n ? n->nrefs : 0, a->lsel, a->focus == FOCUS_LINKS, label_link);

status:;
    /* status bar */
    char bar[1700];
    switch (a->mode) {
    case MODE_SEARCH:
        snprintf(bar, sizeof bar, " /%s", a->input);
        break;
    case MODE_GOTO:
        snprintf(bar, sizeof bar, " :%s", a->input);
        break;
    case MODE_NEW:
        snprintf(bar, sizeof bar, " New note: type a title  Enter create  Esc cancel");
        break;
    case MODE_RENAME:
        snprintf(bar, sizeof bar, " Rename: edit the name  Enter rename  Esc cancel");
        break;
    case MODE_PICK:
        snprintf(bar, sizeof bar, " Template: j/k move  Enter choose  Esc cancel");
        break;
    case MODE_SWITCH:
        snprintf(bar, sizeof bar, " Up/Down or Ctrl-N/Ctrl-P move  Enter open  Esc cancel");
        break;
    case MODE_DELETE:
        snprintf(bar, sizeof bar, " %s", a->input);
        break;
    default:
        if (a->msg[0])
            snprintf(bar, sizeof bar, " %s", a->msg);
        else if (a->selecting)
            snprintf(bar, sizeof bar,
                     " selecting lines: \xE2\x86\x91\xE2\x86\x93 extend  + keep, pick another  "
                     "y copy  Esc cancel");
        else if (a->kept.len && (a->focus == FOCUS_PREVIEW || a->zoom))
            snprintf(bar, sizeof bar,
                     " %zu chunk%s kept: v and + add more, + on one drops it  y copies them  Esc clears",
                     a->kept.len / 2, a->kept.len > 2 ? "s" : "");
        else if (a->mode == MODE_NORMAL && a->focus == FOCUS_PREVIEW && !a->zoom && a->ssh_pane[0])
            snprintf(bar, sizeof bar,
                     " ! run block  c capture  \xE2\x86\x91\xE2\x86\x93 move  v select  y copy  "
                     "\xE2\x86\x90 back  ? keys");
        else if (a->mode == MODE_NORMAL && a->focus == FOCUS_PREVIEW && !a->zoom)
            snprintf(bar, sizeof bar,
                     " \xE2\x86\x91\xE2\x86\x93 move  v select  + keep  :5-15 lines  y copy  # numbers  "
                     "z full screen  \xE2\x86\x90 back  Enter edit");
        else if (a->zoom)
            snprintf(bar, sizeof bar,
                     " \xE2\x86\x91\xE2\x86\x93 scroll  PgUp/PgDn page  y copy  v select lines  "
                     "z or Esc: back");
        else if (a->focus == FOCUS_PREVIEW)
            snprintf(bar, sizeof bar,
                     " \xE2\x86\x91\xE2\x86\x93 scroll  PgUp/PgDn page  y copy  v select lines  "
                     "z full screen  \xE2\x86\x90 back  Enter edit");
        else if (a->trashview && a->focus == FOCUS_LIST)
            snprintf(bar, sizeof bar,
                     " trash: Enter put back  D delete for good  Esc back to notes");
        else if (a->propview && a->focus == FOCUS_LIST)
            snprintf(bar, sizeof bar,
                     " properties: Enter notes with it  R rename it everywhere  Esc back");
        else if (a->focus == FOCUS_BACK && a->bsel >= a->back.len && a->ment.len)
            snprintf(bar, sizeof bar,
                     " unlinked mention: Enter go to it  L link it  Tab next pane  ? more keys");
        else if (a->query[0])
            snprintf(bar, sizeof bar, " filter: %s  (%zu)  Esc clears  / edit  ? help",
                     a->query, a->view.len);
        else if (a->ssh_pane[0])
            snprintf(bar, sizeof bar, " %s: c capture screen  \xE2\x86\x92 then ! run a block  "
                     "Enter open  ? keys", a->ssh_host);
        else
            snprintf(bar, sizeof bar,
                     " Enter open  Tab pane  o find  / search  t tags  n new  "
                     "d daily  a tasks  ? more keys  q quit");
    }
    attron(A_REVERSE);
    mvprintw(rows - 1, 0, "%*s", cols, "");
    put(rows - 1, 0, cols, bar);
    attroff(A_REVERSE);

    if (a->mode == MODE_NEW || a->mode == MODE_RENAME) {
        draw_input(a, rows, cols, cy, cx);
    } else if (a->mode == MODE_SEARCH || a->mode == MODE_GOTO) {
        int c = ulen(bar);
        *cy = rows - 1;
        *cx = c < cols - 1 ? c : cols - 1;
        if (a->tabhint[0] && rows > 2) {     /* the choices, just above the prompt */
            attron(A_REVERSE | A_DIM);
            mvprintw(rows - 2, 0, "%*s", cols, "");
            Buf hb = {0};
            buf_adds(&hb, " Tab: ");
            buf_adds(&hb, a->tabhint);
            put(rows - 2, 0, cols, hb.s);
            buf_free(&hb);
            attroff(A_REVERSE | A_DIM);
        }
    } else if (a->mode == MODE_PICK) {
        draw_pick(a, rows, cols);
    } else if (a->mode == MODE_SWITCH) {
        draw_switch(a, rows, cols, cy, cx);
    } else if (a->mode == MODE_HELP) {
        draw_help(a, rows, cols);
    } else if (a->mode == MODE_AGENDA) {
        draw_agenda(a, rows, cols);
    } else if (a->mode == MODE_DELETE) {
        draw_delete(a, rows, cols);
    } else if (a->mode == MODE_RUN) {
        draw_run(a, rows, cols);
    }
}

/* ------------------------------------------------------------------ input */

/* Edits `buf` with one key. Returns 1 on Enter, -1 on Esc, 0 otherwise. */
static int prompt_key(char *buf, size_t cap, int ch)
{
    size_t len = strlen(buf);
    if (ch == '\n' || ch == KEY_ENTER)
        return 1;
    if (ch == 27)
        return -1;
    if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
        while (len > 0 && ((unsigned char)buf[len - 1] & 0xC0) == 0x80)
            len--;                          /* drop UTF-8 continuation bytes */
        if (len > 0)
            len--;
        buf[len] = '\0';
    } else if (ch == CTRL('u')) {
        buf[0] = '\0';
    } else if (ch >= 32 && ch <= 255 && len + 1 < cap) {
        buf[len] = (char)ch;
        buf[len + 1] = '\0';
    }
    return 0;
}

static void move_selection(App *a, int delta)
{
    size_t *sel, count;
    switch (a->focus) {
    case FOCUS_PREVIEW: return;
    case FOCUS_BACK:  sel = &a->bsel; count = a->back.len + a->ment.len; break;
    case FOCUS_LINKS: sel = &a->lsel; count = current(a) ? current(a)->nrefs : 0; break;
    default:
        if (a->trashview) {
            sel = &a->trsel;
            count = a->trash.len;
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
    else if (a->focus == FOCUS_LIST && !a->tagview && !a->propview)
        recompute(a);
}

/* Scrolls the preview by `lines` rows (negative: up), staying in range. */
static void scroll_rows(App *a, long lines)
{
    int w, h;
    preview_size(a, &w, &h);
    if (w < 1 || h < 1)
        return;
    size_t total = wrap_row(preview_text(a), w, NULL);
    size_t max = total > (size_t)h ? total - (size_t)h : 0;
    long to = (long)a->pscroll + lines;
    a->pscroll = to < 0 ? 0 : (size_t)to > max ? max : (size_t)to;
}

static long page_rows(const App *a)
{
    int w, h;
    preview_size(a, &w, &h);
    return h > 2 ? h - 1 : 1;
}

static void scroll_preview(App *a, int dir)
{
    if (current(a) || a->trashview)
        scroll_rows(a, dir * page_rows(a));
}

/* Logical lines of the preview text: where line k starts, and how many. */
static const char *line_at(const char *s, size_t k)
{
    for (; k > 0 && *s; s++)
        if (*s == '\n')
            k--;
    return s;
}

static size_t line_count(const char *s)
{
    size_t n = 1;
    for (; *s; s++)
        n += *s == '\n' && s[1];
    return n;
}

/* The screen rows (counted from the top of the text) that line k takes. */
static void line_rows(const App *a, size_t k, size_t *first, size_t *last)
{
    int w, h;
    preview_size(a, &w, &h);
    const char *t = preview_text(a), *ls = line_at(t, k), *le = strchr(ls, '\n');
    *first = wrap_row(t, w > 0 ? w : 1, ls);
    *last = le ? wrap_row(t, w > 0 ? w : 1, le) : wrap_row(t, w > 0 ? w : 1, NULL);
    if (*last < *first)
        *last = *first;
}

/* Keeps the cursor line on screen. */
static void show_cursor_line(App *a)
{
    int w, h;
    preview_size(a, &w, &h);
    if (w < 1 || h < 1)
        return;
    size_t top, bottom;
    line_rows(a, a->cur, &top, &bottom);
    if (top < a->pscroll)
        a->pscroll = top;
    else if (bottom >= a->pscroll + (size_t)h)
        a->pscroll = bottom - (size_t)h + 1;
}

/* The cursor on the first line on screen: where it starts on entering. */
static void cursor_to_top(App *a)
{
    int w, h;
    preview_size(a, &w, &h);
    const char *t = preview_text(a);
    size_t n = line_count(t), k = 0;
    while (k + 1 < n && wrap_row(t, w > 0 ? w : 1, line_at(t, k + 1)) <= a->pscroll)
        k++;
    a->cur = k;
}

static void move_cursor(App *a, long by)
{
    size_t n = line_count(preview_text(a));
    long c = (long)a->cur + by;
    a->cur = c < 0 ? 0 : (size_t)c >= n ? n - 1 : (size_t)c;
    show_cursor_line(a);
}

/* The text between offsets [lo, hi) of the preview, without the marks the
 * preview uses for embeds and properties. */
static char *clean_text(const char *lo, const char *hi)
{
    Buf b = {0};
    for (const char *p = lo; p < hi; p++)
        if (*p != LINKS_EMBED_MARK && *p != PROP_ROW && *p != PROP_NAME_END)
            buf_add(&b, p, 1);
    if (!b.s)
        buf_add(&b, "", 0);
    return buf_take(&b);
}

/* The preview lines that show file lines from..to (*first..*last). Returns
 * 0, or -1 if the note has no such line (*most: how many it has). */
static int map_lines(const App *a, long from, long to, size_t *first, size_t *last,
                     size_t *most)
{
    size_t n = line_count(preview_text(a));
    *first = *last = (size_t)-1;
    *most = 0;
    for (size_t k = 0; k < n; k++) {
        size_t l = file_line(a, k);
        if (l > *most)
            *most = l;
        if (l && l >= (size_t)from && *first == (size_t)-1)
            *first = k;
        if (l && l <= (size_t)to)
            *last = k;
    }
    if (*first == (size_t)-1 || (size_t)from > *most)
        return -1;
    if (*last == (size_t)-1 || *last < *first)
        *last = *first;
    return 0;
}

/* Keeps the chunk lo..hi for y, or drops it if it is already kept. */
static int toggle_kept(App *a, size_t lo, size_t hi)
{
    for (size_t i = 0; i + 1 < a->kept.len; i += 2)
        if (a->kept.items[i] == lo && a->kept.items[i + 1] == hi) {
            memmove(a->kept.items + i, a->kept.items + i + 2,
                    (a->kept.len - i - 2) * sizeof *a->kept.items);
            a->kept.len -= 2;
            return 0;
        }
    iv_push(&a->kept, lo);
    iv_push(&a->kept, hi);
    return 1;
}

/* +: keeps the selection (or the cursor line) as a chunk for y, so several
 * pieces of the note can be copied at once. */
static void keep_chunk(App *a)
{
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    a->selecting = 0;
    int added = toggle_kept(a, lo, hi);
    size_t n = a->kept.len / 2;
    if (added)
        snprintf(a->msg, sizeof a->msg, "%zu chunk%s kept: v selects another, + keeps it, "
                 "y copies them all", n, n == 1 ? "" : "s");
    else
        snprintf(a->msg, sizeof a->msg, "chunk dropped: %zu kept", n);
}

/* :20 jumps to line 20; :5-15 (or :5,15) selects lines 5 to 15; several,
 * like :5-15 20-25 40, are kept as chunks for y. Numbers are the file's. */
static void goto_lines(App *a, const char *spec)
{
    long from[32], to[32];
    int n = 0;
    const char *p = spec;
    for (;;) {
        while (*p == ' ' || *p == ':')
            p++;
        if (!*p)
            break;
        char *end;
        if (n == 32 || !isdigit((unsigned char)*p))
            goto bad;
        from[n] = to[n] = strtol(p, &end, 10);
        const char *q = end;
        while (*q == ' ')
            q++;
        if (*q == '-' || *q == ',') {
            q++;
            while (*q == ' ')
                q++;
            if (!isdigit((unsigned char)*q))
                goto bad;
            to[n] = strtol(q, &end, 10);
        }
        if (from[n] < 1 || to[n] < from[n] || (*end && *end != ' '))
            goto bad;
        p = end;
        n++;
    }
    if (n == 0)
        goto bad;
    size_t first[32], last[32], most;
    for (int i = 0; i < n; i++)
        if (map_lines(a, from[i], to[i], &first[i], &last[i], &most) < 0) {
            snprintf(a->msg, sizeof a->msg, "the note has %zu line%s", most, most == 1 ? "" : "s");
            return;
        }
    a->focus = FOCUS_PREVIEW;
    a->selecting = 0;
    if (n > 1) {                            /* several: keep them all */
        a->kept.len = 0;
        Buf m = {0};
        for (int i = 0; i < n; i++) {
            toggle_kept(a, first[i], last[i]);
            char r[48];
            snprintf(r, sizeof r, to[i] > from[i] ? "%s%ld-%ld" : "%s%ld", i ? ", " : "",
                     from[i], to[i]);
            buf_adds(&m, r);
        }
        a->cur = first[0];
        show_cursor_line(a);
        snprintf(a->msg, sizeof a->msg, "kept lines %s: y copies them", m.s);
        buf_free(&m);
        return;
    }
    if (to[0] == from[0]) {
        a->cur = first[0];
        show_cursor_line(a);
        return;
    }
    a->selecting = 1;
    a->sel_anchor = first[0];
    a->cur = last[0];
    show_cursor_line(a);
    size_t top, bottom;                     /* and the start in view too, if it fits */
    line_rows(a, first[0], &top, &bottom);
    int w, h;
    preview_size(a, &w, &h);
    size_t lt, lb;
    line_rows(a, last[0], &lt, &lb);
    if (lb - top < (size_t)h)
        a->pscroll = top < a->pscroll ? top : a->pscroll;
    snprintf(a->msg, sizeof a->msg, "lines %ld-%ld selected: y copies them", from[0], to[0]);
    return;
bad:
    snprintf(a->msg, sizeof a->msg, "type a line, like 20, lines, like 5-15, or several, like 5-15 40");
}

static int on_path(const char *cmd)
{
    const char *path = getenv("PATH");
    if (!path)
        return 0;
    for (const char *p = path; *p; ) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        Buf f = {0};
        buf_add(&f, p, n);
        buf_adds(&f, "/");
        buf_adds(&f, cmd);
        int ok = access(f.s, X_OK) == 0;
        buf_free(&f);
        if (ok)
            return 1;
        p = e ? e + 1 : p + n;
    }
    return 0;
}

static void base64(const char *s, size_t n, Buf *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned char)s[i] << 16;
        if (i + 1 < n) v |= (unsigned char)s[i + 1] << 8;
        if (i + 2 < n) v |= (unsigned char)s[i + 2];
        char q[4] = { t[v >> 18 & 63], t[v >> 12 & 63],
                      i + 1 < n ? t[v >> 6 & 63] : '=', i + 2 < n ? t[v & 63] : '=' };
        buf_add(out, q, 4);
    }
}

/* Puts text on the system clipboard: the clipboard setting, else wl-copy
 * (Wayland), xclip or xsel (X11), else the terminal's OSC 52. Sets *via to
 * what was used; returns 0 if a program took it. */
static int copy_text(const App *a, const char *s, const char **via)
{
    const char *cmd = NULL;
    if (a->set->clipboard[0])
        cmd = a->set->clipboard, *via = "your clipboard setting";
    else if (getenv("WAYLAND_DISPLAY") && on_path("wl-copy"))
        cmd = "wl-copy", *via = "wl-copy";
    else if (getenv("DISPLAY") && on_path("xclip"))
        cmd = "xclip -selection clipboard", *via = "xclip";
    else if (getenv("DISPLAY") && on_path("xsel"))
        cmd = "xsel --clipboard --input", *via = "xsel";
    if (cmd) {
        Buf c = {0};                        /* grouped: its own > still works */
        buf_adds(&c, "{ ");
        buf_adds(&c, cmd);
        buf_adds(&c, "\n} >/dev/null 2>&1");    /* keep the screen clean */
        FILE *f = popen(c.s, "w");
        buf_free(&c);
        if (f) {
            fwrite(s, 1, strlen(s), f);
            int rc = pclose(f);
            cn_log("copy %zu bytes with '%s' -> %d", strlen(s), cmd, rc);
            if (rc == 0)
                return 0;
        }
        if (a->set->clipboard[0])
            return -1;
    }
    Buf e = {0};                            /* the terminal's clipboard */
    buf_adds(&e, "\033]52;c;");
    base64(s, strlen(s), &e);
    buf_adds(&e, "\a");
    fwrite(e.s, 1, e.len, stdout);
    fflush(stdout);
    buf_free(&e);
    *via = "the terminal (OSC 52)";
    cn_log("copy %zu bytes with OSC 52 (WAYLAND_DISPLAY %s, DISPLAY %s)", strlen(s),
           getenv("WAYLAND_DISPLAY") ? "set" : "unset", getenv("DISPLAY") ? "set" : "unset");
    return 1;
}

/* What to install when the clipboard could only be reached through the
 * terminal, which some terminals (GNOME's, MATE's) ignore. */
static const char *clip_hint(void)
{
    if (getenv("WAYLAND_DISPLAY"))
        return "install wl-clipboard";
    if (getenv("DISPLAY"))
        return "install xclip";
    return "set clipboard in the settings";
}

/* The text of preview lines lo..hi, taken from the file: the frontmatter
 * as written, not the properties table. Only embedded text is taken as
 * shown. Describes it in `what`. */
static char *chunk_text(const App *a, const char *file, size_t lo, size_t hi,
                        char *what, size_t wn)
{
    size_t fl = 0, fh = 0;
    for (size_t k = lo; k <= hi; k++) {
        size_t l = file_line(a, k);
        if (l && (!fl || l < fl))
            fl = l;
        if (l > fh)
            fh = l;
    }
    if (fl) {
        const char *s = line_at(file, fl - 1), *e = line_at(file, fh);
        if (fl == fh)
            snprintf(what, wn, "line %zu", fl);
        else
            snprintf(what, wn, "lines %zu-%zu", fl, fh);
        return xstrndup(s, (size_t)(e - s));
    }
    const char *t = preview_text(a);        /* only embedded text */
    snprintf(what, wn, "%zu embedded line%s", hi - lo + 1, hi > lo ? "s" : "");
    return clean_text(line_at(t, lo), line_at(t, hi + 1));
}

static int cmp_pair(const void *x, const void *y)
{
    const size_t *p = x, *q = y;
    return p[0] < q[0] ? -1 : p[0] > q[0] ? 1 : p[1] < q[1] ? -1 : p[1] > q[1];
}

/* y: copies the kept chunks (and the selection), top to bottom with a blank
 * line between them; or the selected lines; or the whole note as it is in
 * its file. */
static void copy_preview(App *a)
{
    const char *file = a->trashview ? preview_text(a) : current(a) ? current(a)->text : NULL;
    if (!file)
        return;
    char *text;
    char what[160];
    size_t lo = a->cur, hi = a->cur;
    if (a->selecting) {
        lo = a->sel_anchor < a->cur ? a->sel_anchor : a->cur;
        hi = a->sel_anchor < a->cur ? a->cur : a->sel_anchor;
    }
    if (a->kept.len) {
        IdxVec c = {0};
        for (size_t i = 0; i < a->kept.len; i++)
            iv_push(&c, a->kept.items[i]);
        if (a->selecting) {
            iv_push(&c, lo);
            iv_push(&c, hi);
        }
        qsort(c.items, c.len / 2, 2 * sizeof *c.items, cmp_pair);
        size_t m = 0;                       /* overlapping chunks become one */
        for (size_t i = 0; i < c.len; i += 2) {
            if (m && c.items[i] <= c.items[m - 1]) {
                if (c.items[i + 1] > c.items[m - 1])
                    c.items[m - 1] = c.items[i + 1];
                continue;
            }
            c.items[m++] = c.items[i];
            c.items[m++] = c.items[i + 1];
        }
        Buf b = {0}, d = {0};
        for (size_t i = 0; i < m; i += 2) {
            char w[64];
            char *t = chunk_text(a, file, c.items[i], c.items[i + 1], w, sizeof w);
            if (i)
                buf_adds(&b, "\n");         /* a blank line between chunks */
            buf_adds(&b, t);
            if (!b.len || b.s[b.len - 1] != '\n')
                buf_adds(&b, "\n");
            free(t);
            buf_adds(&d, i ? ", " : "");
            buf_adds(&d, w);
        }
        snprintf(what, sizeof what, "%zu chunk%s (%s)", m / 2, m > 2 ? "s" : "", d.s);
        text = buf_take(&b);
        buf_free(&d);
        iv_free(&c);
        a->kept.len = 0;
        a->selecting = 0;
    } else if (a->selecting) {
        text = chunk_text(a, file, lo, hi, what, sizeof what);
        a->selecting = 0;
    } else {
        text = xstrdup(file);
        size_t n = line_count(text);
        snprintf(what, sizeof what, "the note (%zu line%s)", n, n == 1 ? "" : "s");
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

/* ------------------------------------------------------------------- ssh */

static int no_session(App *a, const char *what)
{
    if (a->ssh_pane[0])
        return 0;
    snprintf(a->msg, sizeof a->msg, "%s works beside an SSH session: start one with "
             "cnotes ssh HOST", what);
    return 1;
}

/* c: the session's screen, added to the host's note as a code block. */
static void capture_screen(App *a)
{
    if (no_session(a, "c"))
        return;
    char *argv[] = { "tmux", "capture-pane", "-p", "-J", "-t", a->ssh_pane, NULL };
    Buf out = {0};
    if (hosts_run(argv, &out) != 0) {
        buf_free(&out);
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
static void ask_run(App *a)
{
    if (no_session(a, "!"))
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

static void run_commands(App *a)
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

/* Keys while the preview has the focus (or fills the window). Returns 1 if
 * the key was handled here. The arrow keys move the cursor line, and the
 * text scrolls to keep it in view. */
static int key_preview(App *a, int ch)
{
    size_t n = line_count(preview_text(a));
    switch (ch) {
    case 'j': case KEY_DOWN:    move_cursor(a, 1); return 1;
    case 'k': case KEY_UP:      move_cursor(a, -1); return 1;
    case ' ': case KEY_NPAGE:
        scroll_rows(a, page_rows(a));
        move_cursor(a, page_rows(a));
        return 1;
    case KEY_PPAGE:
        scroll_rows(a, -page_rows(a));
        move_cursor(a, -page_rows(a));
        return 1;
    case CTRL('d'):             move_cursor(a, page_rows(a) / 2 + 1); return 1;
    case CTRL('u'):             move_cursor(a, -(page_rows(a) / 2 + 1)); return 1;
    case 'g': case KEY_HOME:
        a->cur = 0;
        a->pscroll = 0;
        return 1;
    case 'G': case KEY_END:
        a->cur = n - 1;
        scroll_rows(a, 1L << 30);
        return 1;
    case 'v':
        if (a->selecting) {
            a->selecting = 0;
        } else {
            a->selecting = 1;
            a->sel_anchor = a->cur;
        }
        return 1;
    case ':':
        a->mode = MODE_GOTO;
        a->input[0] = '\0';
        return 1;
    case 'y':
        copy_preview(a);
        return 1;
    case '+':
        keep_chunk(a);
        return 1;
    case '!':
        ask_run(a);
        return 1;
    case 'z':
        a->zoom = !a->zoom;
        show_cursor_line(a);
        return 1;
    case 27: case KEY_LEFT: case 'h':
        if (a->selecting)
            a->selecting = 0;               /* Esc first drops the selection */
        else if (a->kept.len) {
            a->kept.len = 0;                /* then the kept chunks */
            snprintf(a->msg, sizeof a->msg, "kept chunks cleared");
        }
        else if (a->zoom)
            a->zoom = 0;
        else
            a->focus = FOCUS_LIST;
        return 1;
    default:
        return 0;
    }
}

/* Opens the note with the selected mention, scrolled to it and highlighted. */
static void go_to_mention(App *a)
{
    Mention m = a->ment.items[a->bsel - a->back.len];
    select_note(a, m.note);
    size_t off = links_map_offset(&a->dmap, m.off);
    a->hits.len = 0;
    iv_push(&a->hits, off);
    iv_push(&a->hits, off + m.len);
    a->scroll_to_hit = 1;
}

/* L: turns the selected unlinked mention into a link. */
static void link_mention(App *a)
{
    if (a->focus != FOCUS_BACK || a->bsel < a->back.len ||
        a->bsel >= a->back.len + a->ment.len) {
        snprintf(a->msg, sizeof a->msg,
                 "L links an unlinked mention: pick one in the Backlinks pane first");
        return;
    }
    const Mention m = a->ment.items[a->bsel - a->back.len];
    const Note *n = current(a);
    char *keep = xstrdup(n->rel);
    char *where = xstrdup(note_label(&a->vault.notes[m.note]));
    char err[400] = "";
    if (ops_link_mention(&a->vault, &m, a->view.items[a->sel], a->set->markdown_links, err,
                         sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
    } else {
        size_t j = a->bsel - a->back.len;   /* the next mention takes its place */
        reload(a, keep);
        a->focus = FOCUS_BACK;
        size_t total = a->back.len + a->ment.len;
        a->bsel = a->back.len + j < total ? a->back.len + j : total ? total - 1 : 0;
        snprintf(a->msg, sizeof a->msg, "linked in %s, line %zu", where, m.line);
    }
    free(keep);
    free(where);
}

static void activate(App *a)
{
    const Note *n = current(a);
    switch (a->focus) {
    case FOCUS_PREVIEW:                     /* Enter: edit, as from the list */
        a->selecting = 0;
        if (n && !a->trashview)
            edit_note(a, n);
        break;
    case FOCUS_LIST:
        if (a->trashview) {                 /* Enter on a deleted note: put it back */
            const TrashItem *t = trash_cur(a);
            if (t) {
                snprintf(a->delname, sizeof a->delname, "%s", t->rel);
                snprintf(a->input, sizeof a->input, "%s", t->restore_as);
                a->restoring = 1;
                a->renaming_prop = 0;
                a->tabbing = 0;
                a->tabhint[0] = '\0';
                a->mode = MODE_RENAME;
            }
        } else if (a->propview) {           /* Enter on a property: [name] */
            if (a->prsel < a->propnames.len) {
                const char *nm = a->propnames.items[a->prsel];
                snprintf(a->query, sizeof a->query, strchr(nm, ' ') ? "[\"%s\"]" : "[%s]", nm);
                a->propview = 0;
                a->sel = 0;
                refilter(a);
                recompute(a);
            }
        } else if (a->tagview) {            /* Enter on a tag filters by it */
            if (a->tsel < a->tagnames.len) {
                snprintf(a->query, sizeof a->query, "#%s", a->tagnames.items[a->tsel]);
                a->tagview = 0;
                a->sel = 0;
                refilter(a);
                recompute(a);
            }
        } else if (n) {
            edit_note(a, n);
        }
        break;
    case FOCUS_BACK:
        if (a->bsel < a->back.len)
            select_note(a, a->back.items[a->bsel]);
        else if (a->bsel < a->back.len + a->ment.len)
            go_to_mention(a);
        break;
    case FOCUS_LINKS:
        follow_link(a);
        break;
    }
}

static void key_switch(App *a, int ch)
{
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
    int r = prompt_key(a->input, sizeof a->input, ch);
    if (r == -1) {
        a->mode = MODE_NORMAL;
    } else if (r == 1) {
        a->mode = MODE_NORMAL;
        if (a->swsel < a->sw.len) {
            size_t idx = a->sw.items[a->swsel];
            a->tagview = 0;
            a->query[0] = '\0';
            refilter(a);
            select_note(a, idx);
        } else if (a->input[0]) {
            a->tpl[0] = '\0';
            if (open_or_create(a, a->input) && current(a))
                edit_note(a, current(a));
        }
    } else if (strcmp(before, a->input) != 0) {
        a->swsel = 0;
        switch_refresh(a);
    }
}

static void key_pick(App *a, int ch)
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
                    a->mode == MODE_SEARCH ? SEARCH_COMPLETE_QUERY : SEARCH_COMPLETE_FOLDER,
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

static void key_prompt(App *a, int ch)
{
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
    int r = prompt_key(a->input, sizeof a->input, ch);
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
    if (m == MODE_GOTO) {
        if (r == 1 && a->input[0])
            goto_lines(a, a->input);
        return;
    }
    if (m == MODE_NEW) {
        if (r == 1 && open_or_create(a, a->input) && current(a))
            edit_note(a, current(a));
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

/* ----------------------------------------------------------------- mouse */

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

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
        } else if (*p != LINKS_EMBED_MARK && *p != PROP_ROW && *p != '\r') {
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
static void mouse_copy(App *a)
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
    if (a->zoom)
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

static int key_normal(App *a, int ch);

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
        *count = n ? n->nrefs : 0;
        break;
    default:
        *sel = a->trashview ? a->trsel : a->propview ? a->prsel : a->tagview ? a->tsel : a->sel;
        *count = a->trashview ? a->trash.len : a->propview ? a->propnames.len
               : a->tagview ? a->tagnames.len : a->view.len;
    }
}

/* Clicks, drags and the wheel. In the note's text a drag selects exactly
 * the characters it passes over and copies them on release; a double-click
 * selects a word. Elsewhere a click selects, a double-click opens. */
static void mouse_event(App *a)
{
    MEVENT ev;
    if (getmouse(&ev) != OK) {
        cn_log("mouse: unreadable report");
        return;
    }
    cn_log("mouse: x %d y %d buttons %#lx", ev.x, ev.y, (unsigned long)ev.bstate);
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    Layout L;
    layout(rows, cols, &L);
    int py = 1, px = a->zoom ? 0 : L.rx + 1, pw = a->zoom ? cols : L.pv_w,
        ph = a->zoom ? rows - 2 : L.pv_h;
    int g = gutter_width(a), tw = pw - g > 0 ? pw - g : 1;
    int have = current(a) || trash_cur(a);
    int in_pv = have && ev.y >= py && ev.y < py + ph && ev.x >= px && ev.x < px + pw;
    const char *t = preview_text(a);
    size_t off = 0;
    if (in_pv || a->mdrag) {
        int y = ev.y;
        if (y < py) {                       /* dragged past the edge: scroll */
            y = py;
            if (a->mdrag)
                scroll_rows(a, -1);
        } else if (y >= py + ph) {
            y = py + ph - 1;
            if (a->mdrag)
                scroll_rows(a, 1);
        }
        int col = ev.x - px - g;
        off = text_at(t, tw, a->pscroll + (size_t)(y - py), col < 0 ? 0 : col);
    }
    mmask_t b = ev.bstate;
    int item = -1, pane = in_pv ? FOCUS_PREVIEW : pane_at(a, ev.y, ev.x, rows, &L, &item);

    if (b & (BUTTON4_PRESSED | BUTTON5_PRESSED)) {     /* the wheel */
        int dir = b & BUTTON4_PRESSED ? -1 : 1;
        if (in_pv || (pane == FOCUS_PREVIEW)) {
            scroll_rows(a, dir * 3);
            size_t top, bottom;
            line_rows(a, a->cur, &top, &bottom);
            if (top < a->pscroll || top >= a->pscroll + (size_t)ph)
                cursor_to_top(a);           /* the bar stays in view */
        } else if (pane >= 0) {
            a->focus = pane;
            for (int k = 0; k < 3; k++)
                key_normal(a, dir > 0 ? KEY_DOWN : KEY_UP);
        }
        return;
    }
    if (b & (BUTTON3_PRESSED | BUTTON3_CLICKED)) {     /* right-click: copy again */
        if (a->msel)
            mouse_copy(a);
        else if (in_pv)
            snprintf(a->msg, sizeof a->msg, "drag over text to copy it (Shift+right-click: "
                     "the terminal's menu)");
        return;
    }
    if (b & REPORT_MOUSE_POSITION) {        /* dragging */
        if (a->mdrag) {
            a->mlo = off < a->manchor ? off : a->manchor;
            a->mhi = off < a->manchor ? a->manchor : off;
            a->msel = a->msel || off != a->manchor;
        }
        return;
    }
    if (b & BUTTON1_PRESSED) {
        a->msel = 0;
        a->msg[0] = '\0';
        if (in_pv) {
            a->focus = FOCUS_PREVIEW;
            a->selecting = 0;
            a->kept.len = 0;
            a->mdrag = 1;
            a->manchor = a->mlo = a->mhi = off;
        }
        return;
    }
    if (!(b & (BUTTON1_RELEASED | BUTTON1_CLICKED)))
        return;
    long long tnow = now_ms();
    size_t key = in_pv ? off : ((size_t)1 << 40) + ((size_t)ev.y << 16) + (size_t)ev.x;
    int dbl = tnow - a->mlast_ms < 400 && a->mlast_off == key;
    a->mlast_ms = dbl ? 0 : tnow;
    a->mlast_off = key;
    if (a->mdrag) {
        a->mdrag = 0;
        if (a->msel || off != a->manchor) { /* a drag: copy what it covered (some
                                             * terminals report no moves between) */
            a->msel = 1;
            a->mlo = off < a->manchor ? off : a->manchor;
            a->mhi = off < a->manchor ? a->manchor : off;
            a->mlast_ms = 0;
            mouse_copy(a);
            return;
        }
        if (dbl) {                          /* a double-click: the word */
            word_at(t, off, &a->mlo, &a->mhi);
            if (t[a->mlo] && t[a->mlo] != '\n' && !strchr(" \t", t[a->mlo])) {
                a->msel = 1;
                mouse_copy(a);
            }
            return;
        }
        size_t line = 0;                    /* a click: the bar goes there */
        for (size_t i = 0; i < off && t[i]; i++)
            line += t[i] == '\n';
        a->cur = line;
        return;
    }
    if (pane < 0)
        return;
    if (item < 0 || pane == FOCUS_PREVIEW) {   /* a pane's title: focus it */
        if (pane == FOCUS_PREVIEW && (current(a) || a->trashview))
            cursor_to_top(a);
        if (pane != FOCUS_PREVIEW || current(a) || a->trashview)
            a->focus = pane;
        return;
    }
    a->focus = pane;
    size_t sel, count;
    pane_sel(a, pane, &sel, &count);
    int vis = pane == FOCUS_LIST ? rows - 2 : L.bh - 1;
    size_t first = sel >= (size_t)vis ? sel - (size_t)vis + 1 : 0, want = first + (size_t)item;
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

/* Every two seconds or so while no key is pressed: if the vault's files changed
 * (in Obsidian, an editor, a sync), and have stopped changing for a check
 * (a file being written, such as an SSH recording, waits), reloads, keeping
 * the note, the pane and the place in it. */
static int check_disk(App *a)
{
    long long t = now_ms();
    if (t - a->disk_checked < 2000)
        return 0;
    a->disk_checked = t;
    unsigned long long s = vault_fingerprint(a->root);
    if (s == a->vault.stamp || s != a->disk_seen) {
        a->disk_seen = s;                   /* as loaded, or still changing */
        return 0;
    }
    const Note *n = current(a);
    char *keep = n ? xstrdup(n->rel) : NULL;
    size_t ps = a->pscroll, cur = a->cur;
    int focus = a->focus, zoom = a->zoom;
    reload(a, keep);
    const Note *m = current(a);
    if (keep && m && !strcmp(m->rel, keep)) {   /* the same note: the same place */
        a->focus = focus;
        a->zoom = zoom;
        size_t lines = line_count(preview_text(a));
        a->cur = cur < lines ? cur : (lines ? lines - 1 : 0);
        a->pscroll = ps;
        scroll_rows(a, 0);
    }
    cn_log("files changed on disk: reloaded (%zu notes)", a->vault.count);
    free(keep);                             /* quietly, as Obsidian does */
    return 1;
}

/* Handles a key in normal mode. Returns 0 to quit. */
static int key_normal(App *a, int ch)
{
    if (a->focus == FOCUS_BACK || ch == 'L')
        ensure_mentions(a);                 /* the pane's keys work on them */
    if (ch == KEY_MOUSE) {
        mouse_event(a);
        return 1;
    }
    a->msg[0] = '\0';
    if (ch == 3) {                          /* Ctrl-C: copy what is selected */
        if (a->msel)
            mouse_copy(a);                  /* (the mouse selection stays) */
        else if (a->selecting || a->kept.len)
            copy_preview(a);
        else
            return 0;                       /* nothing selected: quit, as before */
        return 1;
    }
    a->msel = 0;
    if ((a->focus == FOCUS_PREVIEW || a->zoom) && key_preview(a, ch))
        return 1;
    if (a->selecting && ch != '\n' && ch != KEY_ENTER)
        a->selecting = 0;                   /* any other key ends a selection */
    switch (ch) {
    case KEY_RIGHT: case 'l':               /* into the note's text */
        if (a->focus == FOCUS_LIST && (current(a) || a->trashview)) {
            a->focus = FOCUS_PREVIEW;
            cursor_to_top(a);
        }
        break;
    case 'z':
        if (current(a) || a->trashview) {
            a->zoom = 1;
            a->focus = FOCUS_PREVIEW;
            cursor_to_top(a);
        }
        break;
    case 'c':
        capture_screen(a);
        break;
    case '!':
        if (!no_session(a, "!"))
            snprintf(a->msg, sizeof a->msg, "\xE2\x86\x92 into the note, put the bar on a "
                     "command block, then !");
        break;
    case '#':                               /* line numbers on and off */
        a->numbers = !a->numbers;
        a->numbers_chosen = 1;
        snprintf(a->msg, sizeof a->msg, "line numbers %s (here and in Vim)",
                 a->numbers ? "on" : "off");
        break;
    case ':':                               /* :20 or :5-15, from anywhere */
        if (current(a) || a->trashview) {
            if (a->focus != FOCUS_PREVIEW)
                cursor_to_top(a);
            a->mode = MODE_GOTO;
            a->input[0] = '\0';
        }
        break;
    case 'q':
        return 0;
    case '\t':
        a->focus = (a->focus + 1) % FOCUS_COUNT;
        a->selecting = 0;
        a->kept.len = 0;
        if (a->focus == FOCUS_PREVIEW)
            cursor_to_top(a);
        break;
    case KEY_BTAB:
        a->focus = (a->focus + FOCUS_COUNT - 1) % FOCUS_COUNT;
        a->selecting = 0;
        a->kept.len = 0;
        if (a->focus == FOCUS_PREVIEW)
            cursor_to_top(a);
        break;
    case 'j': case KEY_DOWN:   move_selection(a, 1); break;
    case 'k': case KEY_UP:     move_selection(a, -1); break;
    case KEY_NPAGE:            scroll_preview(a, 1); break;
    case KEY_PPAGE:            scroll_preview(a, -1); break;
    case '\n': case KEY_ENTER: activate(a); break;
    case 'e':
        if (current(a))
            edit_note(a, current(a));
        break;
    case '/':
        a->mode = MODE_SEARCH;
        a->tabbing = 0;
        a->tabhint[0] = '\0';
        memcpy(a->input, a->query, sizeof a->input);
        break;
    case 'o': case CTRL('p'):
        a->mode = MODE_SWITCH;
        a->input[0] = '\0';
        a->swsel = 0;
        switch_refresh(a);
        break;
    case '?':
        a->mode = MODE_HELP;
        a->help_top = 0;
        break;
    case 'n':
        a->mode = MODE_NEW;
        a->tabbing = 0;
        a->tabhint[0] = '\0';
        a->input[0] = '\0';
        a->tpl[0] = '\0';
        break;
    case 'N':
        sv_free(&a->picks);
        ops_template_names(&a->vault, a->set, &a->picks);
        if (a->picks.len == 0) {
            snprintf(a->msg, sizeof a->msg, "no templates in '%s/'",
                     a->set->template_folder[0] ? a->set->template_folder : "(unset)");
        } else {
            a->psel = 0;
            a->mode = MODE_PICK;
        }
        break;
    case 'D':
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
        break;
    case 'L':
        link_mention(a);
        break;
    case 'R':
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
        break;
    case 't':
        a->tagview = !a->tagview;
        a->propview = a->trashview = 0;
        a->focus = FOCUS_LIST;
        break;
    case 'p':
        a->propview = !a->propview;
        a->tagview = a->trashview = 0;
        a->focus = FOCUS_LIST;
        break;
    case 'T':
        a->trashview = !a->trashview;
        a->tagview = a->propview = 0;
        a->focus = FOCUS_LIST;
        if (a->trashview)
            trash_refresh(a);
        else
            recompute(a);
        break;
    case 'u':
        undo_delete(a);
        break;
    case 'a':
        a->agsel = 0;
        agenda_load(a);
        a->mode = MODE_AGENDA;
        break;
    case 'd':
        open_daily(a);
        break;
    case 'r':
        reload(a, current(a) ? current(a)->rel : NULL);
        snprintf(a->msg, sizeof a->msg, "reloaded %zu notes", a->vault.count);
        break;
    case 27:                    /* Esc: leave tag pane, else clear the filter */
        if (a->trashview) {
            a->trashview = 0;
            recompute(a);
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
        break;
    }
    return 1;
}

int tui_run(const char *root, const Settings *set)
{
    setlocale(LC_ALL, "");

    App a;
    memset(&a, 0, sizeof a);
    a.root = xstrdup(root);
    a.set = set;
    if (vault_load(&a.vault, root) != 0) {
        fprintf(stderr, "cnotes: cannot open vault '%s'\n", root);
        free(a.root);
        return 1;
    }
    links_add_date_links(&a.vault, set->daily_folder, set->daily_format);
    vault_exclude(&a.vault, set->exclude);
    vault_tags(&a.vault, &a.tagnames, &a.tagcounts);
    vault_props(&a.vault, &a.propnames, &a.propcounts, &a.propkinds);
    a.numbers = set->line_numbers == 1;
    a.numbers_chosen = set->line_numbers != -1;
    refilter(&a);
    recompute(&a);
    const char *pane = getenv("CNOTES_SSH_PANE"), *note = getenv("CNOTES_SSH_NOTE");
    if (pane && *pane && note && *note) {   /* started by cnotes ssh */
        snprintf(a.ssh_pane, sizeof a.ssh_pane, "%s", pane);
        snprintf(a.ssh_note, sizeof a.ssh_note, "%s", note);
        const char *host = getenv("CNOTES_SSH_HOST");
        snprintf(a.ssh_host, sizeof a.ssh_host, "%s", host && *host ? host : note);
        long idx = vault_find_rel(&a.vault, note);
        if (idx >= 0) {
            select_note(&a, (size_t)idx);
            scroll_rows(&a, 1L << 30);      /* this visit, at the end */
        }
    }
    char due[96];
    due_summary(&a, due, sizeof due);
    if (due[0])
        snprintf(a.msg, sizeof a.msg, "%s: press a to see them", due);

    initscr();
    cbreak();
    noecho();
    struct termios tio;                     /* Ctrl-C copies, so it is a key, not */
    if (tcgetattr(0, &tio) == 0) {          /* a signal (the editor still gets it) */
        tio.c_cc[VINTR] = _POSIX_VDISABLE;
        tcsetattr(0, TCSANOW, &tio);
    }
    keypad(stdscr, TRUE);
    set_escdelay(25);

    cn_log("cnotes %s: TERM=%s, %d colours, %dx%d, vault %s (%zu notes), mouse %s",
           "ui", getenv("TERM") ? getenv("TERM") : "(unset)", has_colors() ? COLORS : 0,
           COLS, LINES, root, a.vault.count, set->mouse ? "on" : "off");
    if (set->mouse) {                       /* clicks, drags (Shift: the terminal's) */
        mmask_t got = mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, NULL);
        cn_log("mouse: the terminal reports %#lx%s", (unsigned long)got,
               got ? "" : " (nothing: its terminfo has no mouse)");
        mouseinterval(0);
        g_mouse = 1;
        refresh();
        mouse_drags(1);
    }
    if (has_colors()) {
        start_color();
        use_default_colors();
        init_pair(CP_LINK, COLOR_CYAN, -1);
        init_pair(CP_MISSING, COLOR_RED, -1);
        init_pair(CP_HEAD, COLOR_YELLOW, -1);
        init_pair(CP_CODE, COLOR_GREEN, -1);
        init_pair(CP_LIST, COLOR_MAGENTA, -1);
        init_pair(CP_HIT, COLOR_BLACK, COLOR_YELLOW);
        init_pair(CP_KEPT, COLOR_BLACK, COLOR_CYAN);
        g_hit_attr = COLOR_PAIR(CP_HIT) | A_BOLD;
    }

    for (int running = 1, dirty = 1; running; ) {
        int cy, cx;
        if (dirty) {                        /* idle wake-ups draw nothing */
            draw(&a, &cy, &cx);
            if (cy >= 0) {
                curs_set(1);
                move(cy, cx);
            } else {
                curs_set(0);
            }
            refresh();
        }
        dirty = 1;

        timeout(a.ment_due ? 120 : set->auto_reload ? 1000 : -1);
        int ch = getch();
        if (ch == ERR && a.ment_due)
            ensure_mentions(&a);            /* the keys paused */
        else if (ch == ERR)
            dirty = set->auto_reload && a.mode == MODE_NORMAL && !a.mdrag && check_disk(&a);
        if (ch == KEY_RESIZE || ch == ERR)
            continue;
        if (ch != KEY_MOUSE)                /* letters are not logged: they may be */
            cn_log("key %s", ch >= 32 && ch < 127 ? "(a letter)" : keyname(ch));   /* a search */
        if (ch == 3 && a.mode != MODE_NORMAL)
            ch = 27;                        /* Ctrl-C in a box or prompt: Esc */
        switch (a.mode) {
        case MODE_HELP:                     /* Space: the rest, if it did not fit */
            if ((ch == ' ' || ch == KEY_NPAGE || ch == KEY_DOWN || ch == 'j') && a.help_next)
                a.help_top = a.help_next;
            else
                a.mode = MODE_NORMAL;
            break;
        case MODE_AGENDA: key_agenda(&a, ch); break;
        case MODE_DELETE:
            a.mode = MODE_NORMAL;
            if ((ch == 'y' || ch == 'Y') && a.purging)
                purge_note(&a);
            else if (ch == 'y' || ch == 'Y')
                do_delete(&a);
            else
                snprintf(a.msg, sizeof a.msg, "not deleted");
            a.purging = 0;
            break;
        case MODE_RUN:
            a.mode = MODE_NORMAL;
            if (ch == 'y' || ch == 'Y')
                run_commands(&a);
            else {
                sv_free(&a.run);
                snprintf(a.msg, sizeof a.msg, "not run");
            }
            break;
        case MODE_PICK:   key_pick(&a, ch); break;
        case MODE_SWITCH: key_switch(&a, ch); break;
        case MODE_NORMAL: running = key_normal(&a, ch); break;
        default:          key_prompt(&a, ch); break;
        }
    }

    mouse_drags(0);
    endwin();
    vault_free(&a.vault);
    iv_free(&a.view);
    iv_free(&a.viewhits);
    iv_free(&a.back);
    mentions_free(&a.ment);
    iv_free(&a.hits);
    buf_free(&a.disp);
    iv_free(&a.dmap);
    sv_free(&a.tabc);
    iv_free(&a.lnum);
    iv_free(&a.kept);
    sv_free(&a.undo_rel);
    sv_free(&a.undo_as);
    sv_free(&a.run);
    trash_free(&a.trash);
    buf_free(&a.trashtext);
    iv_free(&a.sw);
    sv_free(&a.tagnames);
    sv_free(&a.propnames);
    iv_free(&a.propcounts);
    iv_free(&a.propkinds);
    iv_free(&a.tagcounts);
    sv_free(&a.picks);
    tasks_free(&a.agenda);
    free(a.root);
    return 0;
}

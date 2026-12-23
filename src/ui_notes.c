/*
 * What the terminal UI does to notes: open in the editor, create, follow
 * links, rename, delete and undo, the trash, daily notes, the task list, and
 * copying to the clipboard.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"
#include "clip.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "search.h"

int g_mouse;                     /* the UI asked for the mouse */

void mouse_drags(int on)
{
    /* (bracketed paste too: a paste is text, not keys that run commands; off
     * while the terminal is handed to something else) */
    fputs(on ? "\033[?2004h" : "\033[?2004l", stdout);
    if (g_mouse)
        fputs(on ? "\033[?1002h" : "\033[?1002l", stdout);
    fflush(stdout);
}

/* The note open_or_create made for this edit, never written by the editor:
 * removed, with the folders made for it if they are empty. */
static int drop_unwritten(App *a, const char *path, const char *rel, const struct stat *was)
{
    struct stat now;
    if (stat(path, &now) != 0 || now.st_ino != was->st_ino || now.st_size != was->st_size ||
        CN_MTIM(&now).tv_sec != CN_MTIM(was).tv_sec || CN_MTIM(&now).tv_nsec != CN_MTIM(was).tv_nsec)
        return 0;                           /* (written, even unchanged: :w keeps it) */
    if (unlink(path) != 0)
        return 0;
    if (a->made_top[0]) {                   /* its folders, innermost first, while empty */
        char dir[1200];
        snprintf(dir, sizeof dir, "%s/%s", a->root, rel);
        size_t top = strlen(a->root) + 1 + strlen(a->made_top);
        for (char *s = strrchr(dir, '/'); s && (size_t)(s - dir) >= top; s = strrchr(dir, '/')) {
            *s = '\0';
            if (rmdir(dir) != 0)
                break;
        }
    }
    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    size_t bl = strlen(base);
    if (bl > 3 && !strcmp(base + bl - 3, ".md"))
        bl -= 3;
    snprintf(a->msg, sizeof a->msg, "%.*s was not kept: nothing was saved", (int)(bl > 200 ? 200 : bl),
             base);
    return 1;
}

void edit_made(App *a)
{
    a->drop_untouched = a->made_now;
    if (current(a))
        edit_note(a, current(a));
    a->drop_untouched = 0;
}

void edit_note(App *a, const Note *n)
{
    char *path = xstrdup(n->path);
    char *rel = xstrdup(n->rel);
    struct stat was;
    int drop = a->drop_untouched && stat(path, &was) == 0;
    a->drop_untouched = 0;

    sync_bg_wait(a);                        /* (no merge under the editor's feet) */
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
        int status = 0;
        cn_waitpid(pid, &status);
        cn_log("editor on %s -> %d", path, WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
    reset_prog_mode();
    flushinp();                             /* (what was typed meanwhile: not ours) */
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);

    if (drop && drop_unwritten(a, path, rel, &was))
        reload(a, NULL);
    else
        reload(a, rel);
    sync_bg_start(a);                       /* sync = on: the edit goes out */
    free(path);
    free(rel);
}

/* Selects the note called `raw` (a title, path or alias), creating it per
 * the new-note settings if nothing matches. Returns 1 if a note is selected. */
int open_or_create(App *a, const char *raw)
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
    a->made_now = 0;
    a->made_top[0] = '\0';
    if (idx < 0) {                          /* the first folder of its path not there yet */
        char dir[1200];
        for (const char *s = strchr(rel, '/'); s; s = strchr(s + 1, '/')) {
            struct stat st;
            snprintf(dir, sizeof dir, "%s/%.*s", a->root, (int)(s - rel), rel);
            if (stat(dir, &st) != 0) {
                snprintf(a->made_top, sizeof a->made_top, "%.*s", (int)(s - rel), rel);
                break;
            }
        }
    }
    if (idx < 0 &&
        ops_new_note(&a->vault, a->set, rel, a->tpl[0] ? a->tpl : NULL,
                     err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
        free(name);
        a->made_top[0] = '\0';
        return 0;
    }
    a->made_now = idx < 0;
    a->query[0] = '\0';
    a->tagview = a->sessview = 0;
    reload(a, idx >= 0 ? a->vault.notes[idx].rel : rel);
    free(name);
    return 1;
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


/* Opens a web link or a file with the desktop's opener (the opener
 * setting, else open on macOS, xdg-open elsewhere), apart from cnotes so
 * it outlives it. With no desktop to open it in, copies it instead. */
static void open_external(App *a, const char *what, const char *label)
{
    const char *prog = a->set->opener[0] ? a->set->opener : NULL;
#ifdef __APPLE__
    if (!prog)
        prog = "open";
#else
    const char *x = getenv("DISPLAY"), *wl = getenv("WAYLAND_DISPLAY");
    if (!prog && ((x && *x) || (wl && *wl)) && cn_on_path("xdg-open"))
        prog = "xdg-open";
#endif
    if (!prog) {
        const char *via = "";
        copy_text(a, what, &via);
        snprintf(a->msg, sizeof a->msg, "no desktop here to open %s in: copied it instead "
                 "(%s)", label, via);
        return;
    }
    int fd[2];
    if (pipe(fd) != 0)
        return;
    fcntl(fd[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = fork();
    if (pid == 0) {                         /* a child, whose child opens it: */
        close(fd[0]);                       /* (not ours to wait for) */
        if (fork() != 0)
            _exit(0);
        setsid();
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2);
        }
        execlp(prog, prog, what, (char *)NULL);
        int e = errno;
        if (write(fd[1], &e, sizeof e) < 0)
            _exit(127);
        _exit(127);
    }
    close(fd[1]);
    int status = 0, e = 0;
    if (pid > 0)
        cn_waitpid(pid, &status);
    ssize_t got = -1;
    while (pid > 0 && (got = read(fd[0], &e, sizeof e)) < 0 && errno == EINTR)
        ;
    close(fd[0]);
    if (pid < 0 || got > 0)
        snprintf(a->msg, sizeof a->msg, "could not run %s: %s", prog,
                 strerror(pid < 0 ? errno : e));
    else
        snprintf(a->msg, sizeof a->msg, "opened %s (%s)", label, prog);
}

static void follow_link(App *a)
{
    const Note *n = current(a);
    if (n && a->lsel >= n->nrefs && a->lsel < n->nrefs + a->urls.len) {
        char *url = xstrdup(a->urls.items[a->lsel - n->nrefs]);
        open_external(a, url, url);         /* a web link */
        free(url);
        return;
    }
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
        if ((size_t)target != a->view.items[a->sel])
            nav_mark(a);
        select_note(a, (size_t)target);
        if (anchor)
            jump_to_anchor(a, anchor);
    } else if (target == LINK_ATTACHMENT) {
        long at = vault_resolve_attachment(&a->vault, name);
        Buf path = {0};
        struct stat st;
        if (at >= 0) {
            buf_adds(&path, a->vault.root);
            buf_adds(&path, "/");
            buf_adds(&path, a->vault.attachments.items[at]);
        }
        /* only documents and media, never a program: a shared vault could
         * link to a script or a .desktop file, which an opener may run */
        if (at >= 0 && links_is_attachment_name(a->vault.attachments.items[at]) &&
            stat(path.s, &st) == 0 && S_ISREG(st.st_mode) &&
            !(st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH))) {
            open_external(a, path.s, name);
        } else if (at >= 0) {
            snprintf(a->msg, sizeof a->msg, "%s not opened: cnotes opens images, PDFs, audio "
                     "and video, not programs or other files (open it yourself if you trust it)",
                     name);
        } else {
            snprintf(a->msg, sizeof a->msg, "%s is an attachment, not a note", name);
        }
        buf_free(&path);
    } else if (links_is_attachment_name(name)) {
        snprintf(a->msg, sizeof a->msg, "missing attachment: %s", name);
    } else if ((nav_mark(a), open_or_create(a, name)) && current(a)) {
        edit_made(a);
    }
    free(name);
    free(anchor);
}

void do_rename(App *a, const char *name)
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

void rename_property(App *a, const char *old, const char *name)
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
void ask_delete(App *a)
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

void do_delete(App *a)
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
void restore_note(App *a, const char *rel, const char *as)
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
void undo_delete(App *a)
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

void purge_note(App *a)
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

void open_daily(App *a)
{
    char rel[512], err[400] = "";
    int created;
    if (ops_daily_note(&a->vault, a->set, cn_now(), rel, sizeof rel, &created,
                       err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "daily note: %s", err);
        return;
    }
    a->tagview = a->sessview = 0;
    a->query[0] = '\0';
    reload(a, rel);
    if (current(a))
        edit_note(a, current(a));
    if (err[0])
        snprintf(a->msg, sizeof a->msg, "warning: %s", err);
}

void switch_refresh(App *a)
{
    a->sw.len = 0;
    search_fuzzy(&a->vault, a->input, &a->sw);
    if (a->swsel >= a->sw.len)
        a->swsel = a->sw.len ? a->sw.len - 1 : 0;
}

void agenda_load(App *a)
{
    tasks_free(&a->agenda);
    tasks_collect(&a->vault, a->set->template_folder, 0, &a->agenda);
    if (a->agsel >= a->agenda.len)
        a->agsel = a->agenda.len ? a->agenda.len - 1 : 0;
}

/* "2 tasks due today, 1 overdue", or "" when nothing is due. */
void due_summary(App *a, char *out, size_t n)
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

void tick_task(App *a)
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


/* the task at (note rel, line) after a reload, as the list's selection */
static void agenda_select(App *a, const char *rel, size_t line, const char *text)
{
    for (size_t i = 0; i < a->agenda.len; i++) {
        const Task *t = &a->agenda.items[i];
        if (!strcmp(a->vault.notes[t->note].rel, rel) && (t->line == line || (text && !strcmp(t->text, text)))) {
            a->agsel = i;
            return;
        }
    }
}

static void task_focus(App *a, int fld);

void task_prompt(App *a, int q, int fld)
{
    const Task *t = a->agsel < a->agenda.len ? &a->agenda.items[a->agsel] : NULL;
    if (q == TQ_EDIT && !t)
        return;
    a->taskq = q;
    a->msg[0] = '\0';
    a->taskwords[0] = a->taskdue[0] = '\0';
    if (q == TQ_EDIT) {
        snprintf(a->taskwords, sizeof a->taskwords, "%s", t->text);
        if (t->due)
            tasks_fmt_date(t->due, a->taskdue);
    }
    task_focus(a, fld);
    a->mode = MODE_TASKIN;
}

/* What is typed goes back to its field. */
static void task_keep(App *a)
{
    if (a->taskfld == TF_DUE)
        snprintf(a->taskdue, sizeof a->taskdue, "%.63s", a->input);
    else
        snprintf(a->taskwords, sizeof a->taskwords, "%s", a->input);
}

/* The cursor into field fld, at its end (what was typed kept). A date there
 * is replaced by what is typed next; moving in it or deleting keeps it. */
static void task_focus(App *a, int fld)
{
    a->taskfld = fld == TF_DUE ? TF_DUE : TF_WORDS;
    snprintf(a->input, sizeof a->input, "%s", a->taskfld == TF_DUE ? a->taskdue : a->taskwords);
    a->iback = 0;
    a->taskrepl = a->taskfld == TF_DUE && a->input[0];   /* (a date is typed anew) */
}

void task_field(App *a, int fld)
{
    task_keep(a);
    task_focus(a, fld);
}

void task_prompt_done(App *a, int r)
{
    task_keep(a);
    int q = a->taskq;
    a->mode = MODE_AGENDA;
    if (r != 1) {
        a->taskq = 0;
        return;
    }
    char words[256];
    const char *w = a->taskwords + strspn(a->taskwords, " ");
    snprintf(words, sizeof words, "%s", w);
    for (size_t n = strlen(words); n && words[n - 1] == ' '; n--)
        words[n - 1] = '\0';
    int due = tasks_parse_due(a->taskdue, tasks_today(cn_now()));
    if (due < 0) {                          /* the date again, with what was typed */
        snprintf(a->msg, sizeof a->msg, "'%s' is not a date: today, tomorrow, +3, fri, 12-24, "
                 "2026-12-24, or empty for none", a->taskdue);
        a->mode = MODE_TASKIN;
        task_focus(a, TF_DUE);
        return;
    }
    if (!words[0]) {
        snprintf(a->msg, sizeof a->msg, q == TQ_NEW ? "type what to do first (Esc: no new task)"
                 : "a task needs words (Del removes one; Esc keeps it as it was)");
        a->mode = MODE_TASKIN;
        task_focus(a, TF_WORDS);
        return;
    }
    a->taskq = 0;
    char err[400] = "", d[16] = "";
    if (due)
        tasks_fmt_date(due, d);
    if (q == TQ_NEW) {
        Buf line = {0};
        tasks_new_line(&line, words, due);
        char rel[512];
        if (ops_add_task(&a->vault, a->set, cn_now(), line.s, rel, sizeof rel, err, sizeof err) != 0) {
            snprintf(a->msg, sizeof a->msg, "%s", err);
        } else {
            reload(a, NULL);
            agenda_load(a);
            agenda_select(a, rel, 0, words);
            snprintf(a->msg, sizeof a->msg, "added to %s: %s%s%s", rel, words, due ? ", due " : "",
                     d);
        }
        buf_free(&line);
        return;
    }
    if (a->agsel >= a->agenda.len)
        return;
    const Task *t = &a->agenda.items[a->agsel];
    if (!strcmp(words, t->text) && due == t->due) {
        snprintf(a->msg, sizeof a->msg, "unchanged");
        return;
    }
    char *rel = xstrdup(a->vault.notes[t->note].rel);
    size_t line = t->line;
    if (tasks_edit(&a->vault, t, words, due, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
    } else {
        reload(a, NULL);
        agenda_load(a);
        agenda_select(a, rel, line, NULL);
        snprintf(a->msg, sizeof a->msg, "saved in %s: %s%s%s", rel, words,
                 due ? ", due " : ", no due date", d);
    }
    free(rel);
}

/* The column of the input field's text where x falls (from its first
 * character shown), as the cursor's distance from the end. */
static size_t field_at(const char *s, size_t from, int fx, int x)
{
    size_t len = strlen(s), p = from > len ? len : from;
    int col = fx;
    while (p < len) {
        int c;
        size_t n = char_cells(s + p, &c);
        if (n == 0 || col + c > x)
            break;
        col += c;
        p += n;
    }
    return len - p;
}

void task_click(App *a)
{
    MEVENT ev;
    if (mouse_take(&ev) != OK || !(ev.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)))
        return;
    if (ev.y != a->task_y)
        return;
    int in_words = ev.x >= a->task_wx && ev.x < a->task_wx + a->task_ww;
    int in_due = ev.x >= a->task_dx && ev.x < a->task_dx + a->task_dw;
    if (!in_words && !in_due)
        return;
    int fld = in_due ? TF_DUE : TF_WORDS;
    if (fld != a->taskfld) {
        task_field(a, fld);                 /* (the other field: its end) */
        return;
    }
    a->iback = field_at(a->input, a->fld_from, a->fld_x, ev.x);
}

/* The task list: a click selects a task, a double-click edits it there,
 * the wheel moves through them. */
void agenda_mouse(App *a)
{
    MEVENT ev;
    if (mouse_take(&ev) != OK)
        return;
    if (ev.bstate & (BUTTON4_PRESSED | BUTTON5_PRESSED)) {
        for (int k = 0; k < 3; k++) {
            if ((ev.bstate & BUTTON4_PRESSED) && a->agsel > 0)
                a->agsel--;
            else if ((ev.bstate & BUTTON5_PRESSED) && a->agsel + 1 < a->agenda.len)
                a->agsel++;
        }
        return;
    }
    if (!(ev.bstate & (BUTTON1_RELEASED | BUTTON1_CLICKED)))
        return;
    int r = ev.y - a->ag_y;
    if (r < 0 || r >= a->ag_rows || ev.x < a->ag_x || ev.x >= a->ag_x + a->ag_w)
        return;
    size_t i = a->ag_first + (size_t)r;
    if (i >= a->agenda.len)
        return;
    long long tnow = now_ms();              /* a second click within 400 ms */
    size_t key = ((size_t)1 << 41) + i;
    int dbl = tnow - a->mlast_ms < 400 && a->mlast_off == key;
    a->mlast_ms = dbl ? 0 : tnow;
    a->mlast_off = key;
    a->agsel = i;
    if (dbl)
        task_prompt(a, TQ_EDIT, TF_WORDS);
}

void task_delete(App *a)
{
    if (a->agsel >= a->agenda.len)
        return;
    const Task *t = &a->agenda.items[a->agsel];
    char err[400] = "", *text = xstrdup(t->text), *rel = xstrdup(a->vault.notes[t->note].rel);
    if (tasks_delete(&a->vault, t, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
    } else {
        reload(a, NULL);
        agenda_load(a);
        snprintf(a->msg, sizeof a->msg, "deleted from %s: %s", rel, text);
    }
    free(text);
    free(rel);
}

/* Puts text on the system clipboard: a program for it (clip.c), else the
 * terminal's OSC 52. Sets *via to what was used; returns 0 if a program
 * took it, 1 if the terminal was asked, -1 if the clipboard setting failed. */
int copy_text(const App *a, const char *s, const char **via)
{
    if (cn_clip_copy(a->set, s, via) == 0)
        return 0;
    if (a->set->clipboard[0])
        return -1;
    Buf e = {0};                            /* the terminal's clipboard */
    cn_clip_osc52(s, &e);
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
const char *clip_hint(void)
{
    if (getenv("WAYLAND_DISPLAY"))
        return "install wl-clipboard";
    if (getenv("DISPLAY"))
        return "install xclip";
    return "set clipboard in the settings";
}

/* Opens the note with the selected mention, scrolled to it and highlighted. */
static void go_to_mention(App *a)
{
    Mention m = a->ment.items[a->bsel - a->back.len];
    nav_mark(a);
    select_note(a, m.note);
    size_t off = links_map_offset(&a->dmap, m.off);
    a->hits.len = 0;
    iv_push(&a->hits, off);
    iv_push(&a->hits, off + m.len);
    a->scroll_to_hit = 1;
}

/* L: turns the selected unlinked mention into a link. */
void link_mention(App *a)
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

void activate(App *a)
{
    const Note *n = current(a);
    switch (a->focus) {
    case FOCUS_PREVIEW:                     /* Enter: edit, as from the list */
        a->selecting = 0;
        if (n && !a->trashview)
            edit_note(a, n);
        break;
    case FOCUS_LIST:
        if (a->sessview) {                  /* Enter on a session connects */
            connect_session(a);
        } else if (a->trashview) {          /* Enter on a deleted note: put it back */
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
        if (a->bsel < a->back.len) {
            nav_mark(a);
            select_note(a, a->back.items[a->bsel]);
        }
        else if (a->bsel < a->back.len + a->ment.len)
            go_to_mention(a);
        break;
    case FOCUS_LINKS:
        follow_link(a);
        break;
    }
}

/* Y: a link to the note under the bar, as cnotes writes links ([[Title]],
 * or [Title](Title.md) with link_style = markdown); Y again: its file's
 * path. */
void copy_link(App *a)
{
    const Note *n = a->sessview ? session_note(a) : current(a);
    long was = a->ylinked;
    a->ylinked = 0;
    if (!n || a->trashview) {
        snprintf(a->msg, sizeof a->msg, "Y copies a link to the note under the bar");
        return;
    }
    size_t idx = (size_t)(n - a->vault.notes);
    int path = was == (long)idx + 1;
    Buf b = {0};
    if (path) {
        char *abs = realpath(n->path, NULL);
        buf_adds(&b, abs ? abs : n->path);
        free(abs);
    } else {
        ops_link_text(&a->vault, idx, a->set->markdown_links, &b);
    }
    const char *via = "";
    copy_text(a, b.s, &via);
    snprintf(a->msg, sizeof a->msg, "copied %.300s (%s)%s", b.s, via,
             path ? "" : "; Y again copies its path");
    a->ylinked = path ? 0 : (long)idx + 1;
    buf_free(&b);
}

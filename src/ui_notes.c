/*
 * What the terminal UI does to notes: open in the editor, create, follow
 * links, rename, delete and undo, the trash, daily notes, the task list, and
 * copying to the clipboard.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"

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
    if (!g_mouse)
        return;
    fputs(on ? "\033[?1002h" : "\033[?1002l", stdout);
    fflush(stdout);
}

void edit_note(App *a, const Note *n)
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
        int status = 0;
        cn_waitpid(pid, &status);
        cn_log("editor on %s -> %d", path, WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
    reset_prog_mode();
    flushinp();                             /* (what was typed meanwhile: not ours) */
    clearok(stdscr, TRUE);
    refresh();
    mouse_drags(1);

    reload(a, rel);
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
    if (idx < 0 &&
        ops_new_note(&a->vault, a->set, rel, a->tpl[0] ? a->tpl : NULL,
                     err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
        free(name);
        return 0;
    }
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

static int on_path(const char *prog);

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
    if (!prog && ((x && *x) || (wl && *wl)) && on_path("xdg-open"))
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
        dup2(null, 0);
        dup2(null, 1);
        dup2(null, 2);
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
        edit_note(a, current(a));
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
 * (Wayland), xclip or xsel (X11), pbcopy (macOS), else the terminal's OSC 52. Sets *via to
 * what was used; returns 0 if a program took it. */
int copy_text(const App *a, const char *s, const char **via)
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
    else if (on_path("pbcopy") && !getenv("SSH_CONNECTION"))
        cmd = "pbcopy", *via = "pbcopy";    /* macOS, sitting at it */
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

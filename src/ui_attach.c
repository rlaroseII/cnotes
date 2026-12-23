/*
 * Pictures and files in notes, from the UI (attach.h does the work):
 *   Ctrl-V, P     the clipboard's picture (or a file manager's copied
 *                 files) into the attachment folder, linked at the end of
 *                 the note on screen
 *   a paste       text pasted into the terminal that names files (a file
 *                 copied or dropped from a file manager): asks, then the same
 *   :attach FILE  the same for files by name
 *   V             the picture under the bar (Links, or the line in the
 *                 note), full screen through chafa, viu or timg
 * Also what Help uses to put an example into a note: put_target, put_into.
 */
#define _XOPEN_SOURCE 700
#include "ui_app.h"
#include "attach.h"
#include "clip.h"
#include "help.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const Note *put_target(App *a)
{
    const Note *n = !a->trashview && !a->sessview ? current(a) : NULL;
    if (n)
        return n;
    char rel[600], err[600] = "";
    int made = 0;
    if (ops_daily_note(&a->vault, a->set, cn_now(), rel, sizeof rel, &made, err, sizeof err) != 0) {
        snprintf(a->msg, sizeof a->msg, "%s", err);
        return NULL;
    }
    reload(a, NULL);
    long idx = vault_find_rel(&a->vault, rel);
    if (idx < 0) {
        snprintf(a->msg, sizeof a->msg, "today's daily note %s is not in the vault", rel);
        return NULL;
    }
    return &a->vault.notes[idx];
}

int put_fresh(App *a, const Note *n)
{
    char *disk = read_file(n->path);
    int same = disk && !strcmp(disk, n->text ? n->text : "");
    free(disk);
    if (!same)
        snprintf(a->msg, sizeof a->msg, "%.200s changed on disk since cnotes read it: nothing "
                 "added (r reloads, then try again)", note_label(n));
    return same;
}

int put_into(App *a, const Note *n, const char *text, char *why, size_t wn, size_t *first,
             size_t *last)
{
    char rel[600];
    snprintf(rel, sizeof rel, "%s", n->rel);
    if (!put_fresh(a, n))
        return -1;
    char *disk = read_file(n->path);
    char *with = help_insert(disk ? disk : "", text, first, last, why, wn);
    free(disk);
    if (!with) {
        snprintf(a->msg, sizeof a->msg, "nothing added to %.200s: %s", note_label(n), why);
        return -1;
    }
    int rc = write_file_atomic(n->path, with, strlen(with));
    free(with);
    if (rc != 0) {
        snprintf(a->msg, sizeof a->msg, "could not write %.300s", n->path);
        return -1;
    }
    if (a->sessview)
        status_stop(a);
    a->trashview = a->sessview = a->tagview = a->propview = 0;
    reload(a, rel);
    long idx = vault_find_rel(&a->vault, rel);
    if (idx >= 0)
        select_note(a, (size_t)idx);
    char lines[64];
    snprintf(lines, sizeof lines, *last > *first ? "%zu-%zu" : "%zu", *first, *last);
    goto_lines(a, lines);
    return 0;
}

/* Copies the files (and, if `data`, a picture called `pic`) into the
 * attachment folder of the note on screen, and links them at its end. */
static void attach_into(App *a, const StrVec *files, const char *pic, const Buf *data)
{
    const Note *n = put_target(a);
    if (!n || !put_fresh(a, n))
        return;
    char folder[1024], err[600] = "", note_rel[600], first_name[300] = "";
    snprintf(note_rel, sizeof note_rel, "%s", n->rel);
    attach_folder(a->set, n->rel, folder, sizeof folder);
    Buf links = {0};
    buf_add(&links, "", 0);
    size_t count = 0;
    for (size_t i = 0; i < files->len + (pic ? 1 : 0); i++) {
        char rel[1024];
        int copied;
        int rc = pic && i == 0
            ? attach_put(&a->vault, folder, pic, NULL, data->s, data->len, 0, rel, sizeof rel,
                         &copied, err, sizeof err)
            : attach_put(&a->vault, folder, files->items[i - (pic ? 1 : 0)],
                         files->items[i - (pic ? 1 : 0)], NULL, 0, 0, rel, sizeof rel, &copied,
                         err, sizeof err);
        if (rc != 0) {
            snprintf(a->msg, sizeof a->msg, "%s", err);
            buf_free(&links);
            return;
        }
        if (links.len)
            buf_adds(&links, "\n");
        attach_link(&a->vault, note_rel, rel, a->set->markdown_links, &links);
        if (!count++) {
            const char *b = strrchr(rel, '/');
            snprintf(first_name, sizeof first_name, "%.290s", b ? b + 1 : rel);
        }
    }
    if (!count) {
        buf_free(&links);
        return;
    }
    size_t first = 0, last = 0;
    char why[300] = "";
    long idx = vault_find_rel(&a->vault, note_rel);
    if (idx >= 0 && put_into(a, &a->vault.notes[idx], links.s, why, sizeof why, &first,
                             &last) == 0) {
        if (count > 1)
            snprintf(a->msg, sizeof a->msg, "attached %s and %zu more to %.200s (lines %zu-%zu)"
                     "; V shows a picture", first_name, count - 1, note_rel, first, last);
        else
            snprintf(a->msg, sizeof a->msg, "attached %s to %.200s (line %zu)%s", first_name,
                     note_rel, first, attach_is_embedded(first_name) ? "; V shows it" : "");
    }
    buf_free(&links);
}

void paste_picture(App *a)
{
    ClipGot got;
    char err[600];
    int k = attach_clipboard(&got, err, sizeof err);
    if (k <= 0) {
        snprintf(a->msg, sizeof a->msg, "%s%s", err, k == 0 ? " (Ctrl-V and P paste a picture "
                 "or copied files; text goes in with your editor)" : "");
        attach_clip_free(&got);
        return;
    }
    if (k == 1) {
        char name[128];
        attach_paste_name(cn_now(), got.ext, name, sizeof name);
        StrVec none = {0};
        attach_into(a, &none, name, &got.data);
    } else {
        attach_into(a, &got.files, NULL, NULL);
    }
    attach_clip_free(&got);
}

void attach_files(App *a, const StrVec *files)
{
    attach_into(a, files, NULL, NULL);
}

int paste_ask(App *a, const char *text)
{
    StrVec files = {0};
    if (!attach_pasted_paths(text, &files))
        return 0;
    const Note *n = !a->trashview && !a->sessview ? current(a) : NULL;
    sv_free(&a->attach_ask);
    a->attach_ask = files;
    const char *b = strrchr(files.items[0], '/');
    char more[40] = "";
    if (files.len > 1)
        snprintf(more, sizeof more, " and %zu more", files.len - 1);
    snprintf(a->input, sizeof a->input, "Attach %.80s%s to %.80s? y attaches %s, any other key "
             "does not", b ? b + 1 : files.items[0], more,
             n ? note_label(n) : "today's daily note", files.len > 1 ? "them" : "it");
    a->mode = MODE_ATTACHASK;
    return 1;
}

void paste_answer(App *a, int ch)
{
    a->mode = MODE_NORMAL;
    StrVec files = a->attach_ask;
    memset(&a->attach_ask, 0, sizeof a->attach_ask);
    if (ch == 'y' || ch == 'Y')
        attach_files(a, &files);
    else
        snprintf(a->msg, sizeof a->msg, "not attached");
    sv_free(&files);
}

/* The attachment link `name` as a file's path, or NULL. */
char *attachment_path(const App *a, const char *name)
{
    long at = vault_resolve_attachment(&a->vault, name);
    if (at < 0)
        return NULL;
    Buf p = {0};
    buf_adds(&p, a->vault.root);
    buf_adds(&p, "/");
    buf_adds(&p, a->vault.attachments.items[at]);
    return buf_take(&p);
}

static int is_picture(const char *path)
{
    char kind[16];
    int w, h;
    return path && attach_image_file(path, kind, sizeof kind, &w, &h) == 1;
}

/* The picture V shows: the one selected in Links, else one on the note's
 * line under the bar, else the note's first. */
static char *picture_to_show(App *a)
{
    const Note *n = current(a);
    if (!n || a->trashview)
        return NULL;
    if (a->focus == FOCUS_LINKS && a->lsel < n->nrefs && n->refs[a->lsel].link != LINKREF_SELF) {
        size_t li = n->refs[a->lsel].link;
        if (n->link_idx[li] == LINK_ATTACHMENT) {
            char *p = attachment_path(a, n->links.items[li]);
            if (is_picture(p))
                return p;
            free(p);
        }
    }
    const char *line = NULL;
    size_t llen = 0;
    if (a->focus == FOCUS_PREVIEW) {        /* the line under the bar, in the file */
        size_t fl = file_line(a, a->cur);
        const char *t = n->text;
        for (size_t l = 1; t && *t && l < fl; l++) {
            const char *nl = strchr(t, '\n');
            t = nl ? nl + 1 : t + strlen(t);
        }
        if (fl && t) {
            line = t;
            llen = strcspn(t, "\n");
        }
    }
    char *first = NULL;
    for (size_t li = 0; li < n->links.len; li++) {
        if (n->link_idx[li] != LINK_ATTACHMENT)
            continue;
        char *p = attachment_path(a, n->links.items[li]);
        if (!is_picture(p)) {
            free(p);
            continue;
        }
        const char *name = n->links.items[li];
        const char *base = strrchr(name, '/');
        base = base ? base + 1 : name;
        int on_line = 0;
        for (const char *q = line; q && q + strlen(base) <= line + llen; q++)
            if (!strncmp(q, base, strlen(base))) {
                on_line = 1;
                break;
            }
        if (on_line) {
            free(first);
            return p;
        }
        if (!first)
            first = p;
        else
            free(p);
    }
    return first;
}

void view_picture(App *a)
{
    if (a->focus == FOCUS_PREVIEW && view_capture(a, 1))
        return;                             /* a capture's link on the bar's line */
    char *path = picture_to_show(a);
    if (!path && view_capture(a, 0))
        return;
    if (!path) {
        snprintf(a->msg, sizeof a->msg, current(a) ? "no picture or capture in this note (Ctrl-V "
                 "or P pastes a picture)" : "no note open");
        return;
    }
    static const char *const viewers[] = { "chafa", "viu", "timg", NULL };
    const char *v = NULL;
    for (int i = 0; viewers[i] && !v; i++)
        if (cn_on_path(viewers[i]))
            v = viewers[i];
    const char *b = strrchr(path, '/');
    if (!v) {
        snprintf(a->msg, sizeof a->msg, "to see pictures here install chafa (dnf or apt install "
                 "chafa); Enter on %.100s in Links opens it in your image viewer", b ? b + 1 : path);
        free(path);
        return;
    }
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    char size[32];
    StrVec argv = {0};
    sv_push(&argv, xstrdup(v));
    if (!strcmp(v, "chafa")) {
        snprintf(size, sizeof size, "--size=%dx%d", cols, rows > 4 ? rows - 4 : rows);
        sv_push(&argv, xstrdup(size));
        sv_push(&argv, xstrdup("--animate=off"));
    } else if (!strcmp(v, "viu")) {
        snprintf(size, sizeof size, "%d", cols);
        sv_push(&argv, xstrdup("-w"));
        sv_push(&argv, xstrdup(size));
    } else {
        snprintf(size, sizeof size, "%dx%d", cols, rows > 4 ? rows - 4 : rows);
        sv_push(&argv, xstrdup("-g"));
        sv_push(&argv, xstrdup(size));
    }
    sv_push(&argv, xstrdup(path));          /* (an absolute path: never an option) */
    setup_run_here(&argv, "your notes", 0);
    sv_free(&argv);
    snprintf(a->msg, sizeof a->msg, "showed %.200s (%s)", b ? b + 1 : path, v);
    free(path);
}

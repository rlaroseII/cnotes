/*
 * The tutorial's files: its practice vault, written out from
 * tutorial_data.c, and where you are in it, kept in
 * $XDG_STATE_HOME/cnotes/tutorial. The lessons are in ui_tutorial.c.
 */
#define _POSIX_C_SOURCE 200809L
#include "tutorial.h"
#include "setup.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *const TUTORIAL_MADE[] = {
    "My first note.md", "My notes.md", "Inbox/Idea.md", "Today's plan.md", NULL
};

char *tutorial_vault_path(void)
{
    return setup_state_file("tutorial-vault");
}

static char *join(const char *dir, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, dir);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

int tutorial_write_vault(const char *dir, int fresh)
{
    char *probe = join(dir, ".");
    cn_mkdir_parents(probe);                /* the vault itself */
    free(probe);
    struct stat st;
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))
        return -1;
    int rc = 0;
    for (const TutorialFile *f = TUTORIAL_FILES; f->path; f++) {
        char *path = join(dir, f->path);
        if (fresh || stat(path, &st) != 0) {
            Buf text = {0};
            for (const char *const *l = f->lines; *l; l++)
                buf_adds(&text, *l);
            cn_mkdir_parents(path);
            if (write_file_atomic(path, text.s ? text.s : "", text.len) != 0)
                rc = -1;
            buf_free(&text);
        }
        free(path);
    }
    if (fresh)
        for (const char *const *m = TUTORIAL_MADE; *m; m++) {
            char *path = join(dir, *m);
            unlink(path);
            free(path);
        }
    return rc;
}

void tutorial_reset(const char *dir, const char *rel)
{
    char *path = join(dir, rel);
    const TutorialFile *f = TUTORIAL_FILES;
    while (f->path && strcmp(f->path, rel) != 0)
        f++;
    if (!f->path) {
        unlink(path);
    } else {
        Buf text = {0};
        for (const char *const *l = f->lines; *l; l++)
            buf_adds(&text, *l);
        cn_mkdir_parents(path);
        write_file_atomic(path, text.s ? text.s : "", text.len);
        buf_free(&text);
    }
    free(path);
}

void tutorial_load(TutorialProgress *p)
{
    memset(p, 0, sizeof *p);
    char *path = setup_state_file("tutorial");
    char *text = path ? read_file(path) : NULL;
    if (text) {
        int l = 0, s = 0;
        unsigned d = 0;
        if (sscanf(text, "lesson %d step %d done %x", &l, &s, &d) == 3 &&
            l >= 0 && l < 64 && s >= 0 && s < 64) {
            p->lesson = l;
            p->step = s;
            p->done = d;
        }
    }
    free(text);
    free(path);
}

void tutorial_save(const TutorialProgress *p)
{
    char *path = setup_state_file("tutorial");
    if (!path)
        return;
    char text[96];
    int n = snprintf(text, sizeof text, "lesson %d step %d done %x\n", p->lesson, p->step,
                     p->done);
    cn_mkdir_parents(path);
    write_file_atomic(path, text, (size_t)n);
    free(path);
}

void tutorial_forget(void)
{
    char *path = setup_state_file("tutorial");
    if (path)
        unlink(path);
    free(path);
}

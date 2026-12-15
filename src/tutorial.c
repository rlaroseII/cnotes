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
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

const char *const TUTORIAL_MADE[] = {
    "My first note.md", "My notes.md", "Inbox/Idea.md", "Today's plan.md",
    "hosts/practice.md", "hosts/mail01.md", "hosts/switch1.md", "hosts/ttyUSB0.md",
    "hosts/desk01.md", "hosts/kiosk01.md", "hosts/tls-practice.md",
    "hosts/lab/", "hosts/configs/", "hosts/snapshots/", "hosts/found/", "tickets/",
    "lab.xlsx", "blank.xlsx", "tasks.xlsx", "vlans.xlsx", "report.xlsx",
    "hosts/shop-db.md", "hosts/shop-db-admin.md", "files/shop.db", "databases/",
    "Tile shop.md", "hosts/locked.md", "changes/", "site/", ".git/", ".gitignore", NULL
};

char *tutorial_vault_path(void)
{
    return setup_state_file("tutorial-vault");
}

/* Removes a folder and what is in it (not following links out of it). */
static void rm_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0)
        return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            for (struct dirent *e; (e = readdir(d)) != NULL; ) {
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                    continue;
                Buf c = {0};
                buf_adds(&c, path);
                buf_adds(&c, "/");
                buf_adds(&c, e->d_name);
                rm_tree(c.s);
                buf_free(&c);
            }
            closedir(d);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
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
            size_t l = strlen(*m);
            if (l && (*m)[l - 1] == '/')
                rm_tree(path);              /* (a folder a lesson made) */
            else
                unlink(path);
            free(path);
        }
    return rc;
}

void tutorial_reset(const char *dir, const char *rel)
{
    char *path = join(dir, rel);
    size_t rl = strlen(rel);
    if (rl && rel[rl - 1] == '/') {         /* a folder a lesson makes: gone */
        rm_tree(path);
        free(path);
        return;
    }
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
        int l = 0, s = 0, set = 1;
        unsigned long long d = 0;
        if (sscanf(text, "lesson %d step %d done %llx set %d", &l, &s, &d, &set) >= 3 &&
            l >= 0 && l < 64 && s >= 0 && s < 64) {
            if (set < 2) {                  /* set 2: two lessons after the 6th */
                if (l >= 6)
                    l += 2;
                d = (d & 0x3full) | ((d >> 6) << 8);
            }
            p->lesson = l;
            p->step = s;
            p->done = d;
            if (set < 2)
                tutorial_save(p);           /* (kept in the new form from now on) */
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
    int n = snprintf(text, sizeof text, "lesson %d step %d done %llx set 2\n", p->lesson,
                     p->step, p->done);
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

#ifndef TUTORIAL_H
#define TUTORIAL_H
#include <stddef.h>

/* The tutorial's practice vault (src/tutorial_data.c, made by
 * tools/tutorial_vault.py from docs/GUIDE.md and docs/tutorial/practice/):
 * each file's path in the vault and its lines, both ending in a NULL. */
typedef struct {
    const char *path;
    const char *const *lines;
} TutorialFile;

extern const TutorialFile TUTORIAL_FILES[];

/* Where the practice vault lives ($XDG_STATE_HOME/cnotes/tutorial-vault):
 * malloc'd, or NULL with no HOME. */
char *tutorial_vault_path(void);

/* Writes the practice vault's notes into dir: the missing ones, or with
 * `fresh`, all of them again (and the notes the lessons make are
 * removed). Notes of your own there are kept. 0, or -1 if it could not. */
int tutorial_write_vault(const char *dir, int fresh);

/* Where you are in the tutorial: the lesson and step, and which lessons
 * are done (bit n: lesson n). */
typedef struct {
    int lesson, step;
    unsigned long long done;
} TutorialProgress;

void tutorial_load(TutorialProgress *p);    /* none yet: all zero */
void tutorial_save(const TutorialProgress *p);
void tutorial_forget(void);

/* Puts one note back as the practice vault has it, or removes it if the
 * vault does not have it (a note a lesson made); "folder/" removes that
 * folder and all in it. */
void tutorial_reset(const char *dir, const char *rel);

/* The notes (and "folders/") the lessons make, removed by --restart. */
extern const char *const TUTORIAL_MADE[];

#endif

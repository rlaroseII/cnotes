#ifndef UI_H
#define UI_H

#include "config.h"

/* Runs the terminal UI on the vault at `root`. Returns a process exit code. */
int tui_run(const char *root, const Settings *set);

/* First-time setup's screens (cnotes setup; the first start, with `first`,
 * which offers not now and never). Writes the user's config file. */
typedef struct {
    char vault[1024];       /* the vault chosen ("": as before) */
    int tutorial;           /* start the tutorial next */
    int skipped;            /* not now, or never */
    int quit;               /* left setup */
} SetupResult;
int setup_run(const Settings *set, int first, SetupResult *res);

/* How many lessons cnotes tutorial has. */
int tutorial_lessons(void);

#endif

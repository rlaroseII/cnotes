#ifndef UI_H
#define UI_H

#include "config.h"

/* Runs the terminal UI on the vault at `root`. Returns a process exit code. */
int tui_run(const char *root, const Settings *set);

#endif

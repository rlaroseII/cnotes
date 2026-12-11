#ifndef CNOTES_SYNC_H
#define CNOTES_SYNC_H

#include <stddef.h>

/* cnotes sync: the vault kept the same on every computer through a git remote */

#define SYNC_MAX_CONFLICTS 8

typedef struct {
    int sent_files;         /* changed here, committed and sent */
    int got_files;          /* changed elsewhere, brought in */
    int nconflicts;         /* changed on both: this computer's kept, the other's copied */
    char conflicts[SYNC_MAX_CONFLICTS][512];    /* the copies' paths */
    char other[64];         /* the computer the remote's newest commit came from */
    int offline;            /* the remote could not be reached */
    char error[600];        /* why it did not finish ("": it did) */
} SyncResult;

int sync_run(const char *root, SyncResult *r);              /* 0, or -1 (r->error says why) */
void sync_summary(const SyncResult *r, char *out, size_t n);
int sync_setup(const char *root, const char *url, char *msg, size_t n);
int sync_create(const char *root, const char *name, char *msg, size_t n);
int sync_status(const char *root, char *out, size_t n);     /* 0, or 1: not set up */

#endif

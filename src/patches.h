#ifndef PATCHES_H
#define PATCHES_H

/*
 * cnotes patches: which security updates a machine still waits for. dnf's
 * advisories (severity and CVEs), or apt's security archive and the CVEs its
 * changelogs name, brought by one sh script (ir.h's markers) and put together
 * here by source package. The two of them say nothing, and call it success,
 * when there is nothing to install and also when they cannot know: no
 * repositories, or ones without advisories. Only the first is "none"; the
 * rest is not known, with why. No ncurses, no ssh here: cli_patches.c runs it.
 */

#include <stddef.h>

#include "ir.h"
#include "util.h"

/* The pieces; with `refresh`, first new package lists. */
const IrPiece *pt_pieces(int refresh);
#define PT_PIECE_MAX ((size_t)16 << 20)
#define PT_PIECE_SECS 900
#define PT_PART "patches"                   /* its part of a host's note */
#define PT_FLEET "patches-all"              /* and of a note for all of them */
#define PT_OLD_LISTS (7 * 86400L)           /* apt's lists older than this: "none" is not known */

enum { PT_CRITICAL, PT_IMPORTANT, PT_MODERATE, PT_LOW, PT_UNRATED, PT_LEVELS };
const char *pt_level(int level);

typedef struct {
    int level;
    char *source;           /* the source package: openssl for openssl and openssl-libs */
    int packages;           /* how many of its packages are there */
    char *from, *to;        /* versions; "" if not known */
    StrVec advisories, cves;
    int held;               /* locked, excluded or on hold there: an upgrade leaves it */
} PtUpdate;
typedef struct {
    PtUpdate *items;        /* the worst first */
    size_t len, cap;
    int known;              /* else `problem` says why not */
    char problem[400];
    char skipped[300];      /* repositories dnf could not read, and went on without */
    int silent_n;           /* how many of the others have no advisory at all: whether */
    char silent[300];       /* they are for security, nobody says; the repositories */
    char refresh[300];      /* new package lists were asked for, and this was in the way */
    char reboot[300];       /* what waits for a restart, in words, or "" */
    int running;            /* it could be told whether something does */
    int others;             /* updates that are not for security (by source) */
    int apt;                /* apt, not dnf */
    int no_cves;            /* some name no CVE, or (apt) their changelog could not be read */
    long lists_age;         /* apt: seconds, or -1 */
    int as_root;
    char host[300], system[120];
    long long at;           /* when it was looked at */
    long long seen;         /* when the list is from: before `at` after pt_keep */
} Patches;

void pt_judge(const IrParts *p, Patches *out);
void pt_free(Patches *p);
/* The file it is kept in, and back. pt_read: 0, or -1 if it is not one. */
void pt_write(const Patches *p, Buf *out);
int pt_read(const char *text, Patches *p);

/* What the look before knew and this one could not find out. Nothing could be
 * told now: what waited still does, as far as anybody knows, so the list is
 * moved, with its day. A changelog could not be read: the same update's CVEs. */
void pt_keep(Patches *now, Patches *before);

/* "3 security updates wait (1 critical, 2 important), 4 others" */
void pt_words(const Patches *p, char *out, size_t n);
/* May there be more than the list says? Lists too old, a repository not
 * read, or updates without an advisory. */
int pt_unsure(const Patches *p);
/* Was this one not waiting in `before` (NULL: all are new)? */
int pt_is_new(const PtUpdate *u, const Patches *before);
/* The command that installs them there. */
const char *pt_install(const Patches *p);
/* The part of the host's note. `old`: as it was, so what was open and is done
 * is ticked. `when`: "2026-12-23 09:00". */
void pt_part(const Patches *p, const char *old, const char *when, Buf *out);

/* CVE-2026-1234, any case? Its upper case into `out` (20 or more). */
int pt_cve(const char *word, char *out, size_t n);
/* The update there that names it, or NULL. */
const PtUpdate *pt_find(const Patches *p, const char *cve);
/* Worst first: more critical ones, then more important ones... */
int pt_cmp(const Patches *a, const Patches *b);

#endif

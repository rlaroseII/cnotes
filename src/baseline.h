#ifndef BASELINE_H
#define BASELINE_H

/*
 * cnotes baseline and drift: a machine's state as a list of facts (a kind,
 * a key and a value: "listening", "tcp 0.0.0.0:22", "sshd"), kept as a text
 * file in the vault, and what differs between two of them, in words. The
 * facts come from one read-only sh script (ir.h's markers). System files
 * are checked there against the package manager's own digests, so what an
 * update changed can be told from what something else changed. No ncurses,
 * no ssh here: cli_baseline.c runs it.
 */

#include <stddef.h>

#include "ir.h"
#include "util.h"

extern const IrPiece BL_PIECES[];           /* ends with a NULL name */
extern const char BL_SETUP[];               /* sh run before them */
#define BL_PIECE_MAX ((size_t)64 << 20)     /* bytes of each */
#define BL_PIECE_SECS 900                   /* seconds for each */

typedef struct {
    int kind;               /* its place in BL_PIECES */
    char *key, *val;
} BlItem;
typedef struct {
    BlItem *items;          /* by kind, then key; one of each */
    size_t len, cap;
    unsigned read;          /* a bit per kind: it could be read there */
    int as_root, sudo;
    char host[300];
    char taken[24];         /* 2026-12-22T14:05:30Z */
    char broken[80];        /* its tools that gave a wrong answer: "awk" */
} Baseline;

/* From what the script printed. */
void bl_from_parts(const IrParts *p, Baseline *b);
/* The file, and back. bl_read: 0, or -1 if it is not a baseline. */
void bl_write(const Baseline *b, Buf *out);
int bl_read(const char *text, Baseline *b);
void bl_free(Baseline *b);
/* Do both have the same facts? (Not when, or who took them.) */
int bl_same(const Baseline *a, const Baseline *b);
/* `now`, with the kinds it could not read taken from `old`: what accepting
 * it keeps. */
void bl_fill(Baseline *now, const Baseline *old);

/* What changed, most telling first. */
typedef struct {
    int task;               /* to be looked at; else only said (updates) */
    int rank;
    char *text;             /* Markdown, one line; the machine's words quoted */
} BlChange;
typedef struct {
    BlChange *items;
    size_t len, cap;
    int tasks;
    int left_out;           /* changes the ignore patterns cover */
    int lost;               /* something the baseline has could not be read now */
    Buf unread;             /* kinds read now that the baseline has not */
} BlDrift;
/* `ignore`: the drift_ignore settings, one per line: a pattern for files'
 * paths (/etc/resolv.conf), or a kind and a pattern ("listening udp *"). */
void bl_drift(const Baseline *old, const Baseline *now, const char *ignore, BlDrift *d);
void bl_drift_free(BlDrift *d);
int bl_drift_has(const BlDrift *d, const char *text);

/* What to look at before trusting a first baseline: system files that do
 * not match their package or have none, extra root accounts... */
void bl_doubts(const Baseline *b, StrVec *out);
/* How many facts of each kind: "14 users, 6 listening ports...". */
void bl_counts(const Baseline *b, Buf *out);
/* Is `name` a kind ("files", "listening"...)? */
int bl_kind_ok(const char *name, size_t n);

#endif

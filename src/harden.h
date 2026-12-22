#ifndef HARDEN_H
#define HARDEN_H

/*
 * cnotes harden: is a machine set up as it should be? One read-only sh
 * script brings facts (ir.h's markers); the checks here judge them, each
 * with what to do about it in the words of that system. A check that could
 * not be made is "not known", never passed. The result is a part of the
 * host's note, written again each time: what is to be fixed as open tasks,
 * what has been fixed since ticked. No ncurses, no ssh here: cli_harden.c
 * runs it.
 */

#include <stddef.h>

#include "ir.h"
#include "util.h"

extern const IrPiece HD_PIECES[];           /* ends with a NULL name */
#define HD_PIECE_MAX ((size_t)4 << 20)
#define HD_PIECE_SECS 900
#define HD_PART "harden"                    /* its part of the note */
#define HD_ACCEPT "harden_accept"           /* the note's property: checks not to fix there */

enum { HD_HIGH, HD_MEDIUM, HD_LOW };
typedef struct {
    const char *id;
    int level;
    int root;               /* passing means little without root */
    const char *todo;       /* the task */
} HdCheck;
extern const HdCheck HD_CHECKS[];           /* ends with a NULL id */
#define HD_MAX 40
int hd_check(const char *id, size_t n);     /* its place, or -1 */
const char *hd_level(int level);

enum { HD_UNKNOWN, HD_NA, HD_PASS, HD_FAIL };
typedef struct {
    int state;
    Buf what;               /* what was found: Markdown, the machine's words quoted */
    Buf fix;                /* what to do, for a failed one */
} HdResult;
typedef struct {
    HdResult r[HD_MAX];
    int as_root;
    char broken[80];
    int pass, fail, unknown, accepted;      /* accepted: failed, and in `accept` */
    /* Lynis's own report, if it has run there */
    int lynis;              /* 0 not there, 1 there but no report, 2 a report */
    char lynis_when[40], lynis_index[12];
    StrVec warnings, suggestions;           /* Markdown, one line each */
} HdReport;

/* `accept`: ids not to fix there (their failing is counted apart). */
void hd_judge(const IrParts *p, const StrVec *accept, HdReport *r);
void hd_free(HdReport *r);
/* Was this check open in the part as it was (NULL: none)? A box someone
 * ticked, and no run did, is open. */
int hd_was_open(const char *part, int check);
/* The part's body, from this report and the part as it was: what was open
 * and passes now stays, ticked, with the day. `when`: "2026-12-22 14:05". */
void hd_part(const HdReport *r, const char *old, const StrVec *accept, const char *when, Buf *out);
/* "14 as they should be, 5 to fix, 1 accepted, 2 not known" */
void hd_counts(const HdReport *r, char *out, size_t n);

#endif

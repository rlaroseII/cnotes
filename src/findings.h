#ifndef FINDINGS_H
#define FINDINGS_H

/*
 * Findings: one note each in findings/, whatever found it. Its properties
 * say how bad it is and where it stands; the part "where" is a table of the
 * places it is in, a row per host and port or address, which cnotes keeps
 * up; every other section is its author's, written once when the note is
 * made (from what the tool says) and never again. What is known to a tool
 * by a name of its own has that name as a key, so the next collection finds
 * the note. No files and no ncurses here: cli_finding.c does those, and
 * findtools.c reads what the tools wrote.
 */

#include <stddef.h>

#include "util.h"
#include "vault.h"

#define FD_FOLDER "findings"
#define FD_PART "where"                     /* the table's part of the note */

enum { FD_CRITICAL, FD_HIGH, FD_MEDIUM, FD_LOW, FD_INFO, FD_UNRATED, FD_LEVELS };
const char *fd_level(int level);            /* "critical" ... "not rated" */
int fd_level_parse(const char *s);          /* any case; -1 if it is none */

enum { FD_OPEN, FD_FIXED, FD_ACCEPTED, FD_FALSE, FD_STATES };
const char *fd_state(int state);            /* "open", "fixed", "accepted", "false positive" */
int fd_state_parse(const char *s);

/* A place it is in. */
typedef struct {
    char *host;             /* a host note's name, or an address */
    char *link;             /* "[[web01]]" if it is a note, else NULL */
    char *where;            /* a port, an address there, or "" */
    int state;
    char since[20];         /* when it was fixed: "2026-12-24 14:05" */
    char seen[20];          /* when a tool last saw it, or "" */
    char *what;             /* Markdown, one line */
    char *fix;              /* only from a tool: what to do there, or NULL */
} FdPlace;
typedef struct {
    FdPlace *items;
    size_t len, cap;
} FdPlaces;
FdPlace *fd_place(FdPlaces *p, const char *host, const char *where, int state, const char *seen,
                  const char *what);
/* Sorted by host, each place once: two reports of one, the newer. */
void fd_places_unique(FdPlaces *p, int whole);
void fd_places_free(FdPlaces *p);

/* What a tool found: one of these for every key. */
typedef struct {
    char *key;              /* "nessus/10863"; "ir/web01" */
    char *title, *tool;
    int level;
    char cvss[240];
    char *about, *fix;      /* Markdown, or NULL */
    StrVec refs;            /* addresses, CVEs */
    StrVec files;           /* the evidence files it is from (vault paths) */
    FdPlaces places;
} FdFound;
typedef struct {
    FdFound *items;
    size_t len, cap;
    size_t *table;          /* by key */
    size_t slots;
} FdFounds;
/* The one with this key, made if there is none. */
FdFound *fd_found(FdFounds *f, const char *key, const char *title, int level, const char *tool);
void fd_founds_free(FdFounds *f);
/* The "2026-12-24 14:05" or "2026-12-24" at s, or "". */
void fd_when(const char *s, char out[20]);
/* A key's own part: letters, digits, . _ - and UTF-8 stay, the rest is '-'. */
char *fd_key(const char *tool, const char *id);
/* Are this key's places all there are (ir/, drift/: what is to be looked at
 * now), told apart by what they say? */
int fd_key_whole(const char *key);

/* A finding's note, read. */
typedef struct {
    char id[24];            /* "F-003", or "" for a note made by hand without one */
    StrVec keys;
    char *title, *tool;
    int level;
    int tool_level;         /* the tool's own, if the note still has it; else -1 */
    char cvss[240];
    int score;              /* in tenths, or -1: no vector, or not a good one */
    int state;
    char found[20];
    FdPlaces places;
    size_t note;            /* its vault index, for the caller */
} Finding;
/* Is it a finding: a note in findings/ (not its README), or one anywhere
 * with a finding property? */
int fd_is(const Note *n);
void fd_read(const Note *n, Finding *out);
void fd_free(Finding *f);
int fd_open_places(const Finding *f);
/* The worst first, then the higher score, more open places, the older. */
int fd_cmp(const Finding *a, const Finding *b);
/* "10.0.0.9" before "10.0.0.10" */
int fd_natural(const char *a, const char *b);

/* The number in "F-012" (any case, or just "12"), or -1. */
long fd_number(const char *s);
/* A note's file name, without .md: "F-012 Root can log in over ssh". */
char *fd_file_name(const char *id, const char *title);

/* The text of a new finding's note. `now`: "2026-12-24 14:05". */
char *fd_note(const char *id, const FdFound *f, const char *now);
/* What a collection does to a note that is there. */
typedef struct {
    int added, fixed, back;     /* places */
} FdChange;
char *fd_merge(const char *text, const Finding *was, const FdFound *f, FdChange *ch);
/* A state for one host's places (NULL: all of them, and the finding), with
 * why, kept under "Decided". NULL if that host is not in it. */
char *fd_set_state(const char *text, const Finding *was, const char *host, int state,
                   const char *why, const char *now);
/* The note with these places in its table, and the state they make. */
char *fd_put_places(const char *text, const FdPlaces *p, const StrVec *files, int state);
/* The state the places make: open if one is, else fixed, accepted, false. */
int fd_state_of(const FdPlaces *p, int if_none);
/* `line` at the end of the section "## heading", made if need be. */
char *fd_section_add(const char *text, const char *heading, const char *line);

/* What another program, or a scanned machine, wrote, as Markdown that is
 * only words: no link, embed, heading, task, fence, HTML or marker. */
char *fd_words(const char *s);              /* its lines kept */
char *fd_words_line(const char *s, size_t max);     /* on one line, cut at `max` bytes */
/* The same as code: `it` */
char *fd_code(const char *s, size_t max);

/* A note's own words for the report: its body without cnotes's markers,
 * empty sections and hidden comments, headings `deeper` levels down, its
 * title left out. */
void fd_body(const char *text, size_t body_off, int deeper, Buf *out);

#endif

#ifndef IR_H
#define IR_H

/*
 * cnotes ir: what is collected from a machine that may be compromised, and
 * what in it is worth a look. One sh script, sent on ssh's standard input
 * (nothing is written on the machine), reads the most short-lived things
 * first and prints each piece between marker lines that carry a random
 * token, so no file name or log line there can pass for a marker. No
 * ncurses, no ssh here: cli_ir.c runs it.
 */

#include <stddef.h>

#include "util.h"

typedef struct {
    const char *name;       /* the piece's name, and its file's */
    const char *what;       /* for people */
    int root;               /* incomplete without root */
    const char *cmd;        /* sh; $D is the days to look back */
} IrPiece;
extern const IrPiece IR_PIECES[];           /* ends with a NULL name */
#define IR_HISTORY "shell-history"          /* only when asked for: may hold passwords */
#define IR_PIECE_MAX 8388608                /* bytes kept of each piece */

/* Is `name` one of them? */
int ir_piece_ok(const char *name);
/* The script: the pieces in `only` (all but IR_HISTORY if it is empty),
 * and IR_HISTORY too if `history`. */
void ir_script(const char *token, int days, const StrVec *only, int history, Buf *out);

/* The same for any pieces: `setup` is sh run first ("" for none), `max` the
 * bytes and `secs` the seconds each may take; `promise` what it does to the
 * machine, for whoever reads the script; `quiet`: no name of each on
 * standard error as it starts. */
void ir_script_of(const IrPiece *pieces, const char *token, const char *setup, const char *promise,
                  size_t max, int secs, int quiet, Buf *out);

typedef struct {
    char name[40];
    char *data;             /* NUL-terminated; may hold NULs before `len` */
    size_t len;
    int whole;              /* its end marker came */
} IrPart;
typedef struct {
    IrPart *items;
    size_t len, cap;
} IrParts;
/* The pieces in what the script printed. */
void ir_parse(const char *text, size_t n, const char *token, IrParts *out);
const IrPart *ir_part(const IrParts *p, const char *name);
void ir_parts_free(IrParts *p);

/* sh to run first (ir_script_of's `setup`): the lowest priority, and each
 * basic tool asked a question whose answer is known. $OK is "=ok", for a
 * piece to end with when it could read what it reads, or empty if a tool
 * answered wrong; the piece "id" (IR_ID) says who asked, and which did. */
extern const char IR_SETUP[];
#define IR_ID "id -u; echo \"$BAD\""
int ir_as_root(const IrParts *p);
void ir_broken(const IrParts *p, char *out, size_t n);

/* A piece's text if it was read there (it ends with $OK's "=ok"), or NULL. */
const char *ir_text(const IrParts *p, const char *name);
/* The next KEY<tab>VALUE line of such a text: IrFact f = { text, NULL, NULL,
 * NULL }, then until it is 0. Its strings last until the next call; after an
 * early stop, free(f.line). */
typedef struct {
    const char *at;
    char *line;
    const char *key, *val;
} IrFact;
int ir_fact_next(IrFact *f);
/* The first value of `key` there, "" if there is none; is it `val` (NULL:
 * is there one)? */
void ir_fact(const char *text, const char *key, char *out, size_t n);
int ir_has(const char *text, const char *key, const char *val);

/* A machine's own words in a Markdown code span: no control characters, no
 * backticks, at most 160 bytes, whole characters. */
void ir_quote(Buf *b, const char *s, size_t n);

/* What is worth a look, each a line of Markdown (what came from the machine
 * in code spans, control characters dropped). `now`: this computer's clock
 * when the machine's was read. Facts, not verdicts: an empty list does not
 * mean the machine is clean. */
void ir_triage(const IrParts *p, long long now, StrVec *out);

/* A line for a case's timeline put in time order among its "- <UTC> ..."
 * lines (after the last one if it is the latest). Caller frees. */
char *ir_timeline_add(const char *text, const char *stamp, const char *what);
/* "2026-12-22 14:05[:30]" (or with a T, and a Z), UTC, made
 * "2026-12-22T14:05:30Z". 0, or -1. */
int ir_stamp(const char *in, char *out, size_t n);

#endif

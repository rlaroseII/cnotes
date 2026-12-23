#ifndef MACHINE_H
#define MACHINE_H

/*
 * A machine to run one of cnotes's own scripts on (cnotes ir, baseline,
 * drift): a host's note, an address with no note yet, or this computer.
 * The script goes on sh's standard input, over one ssh session, so nothing
 * is written there; what comes back is read by ir_parse (ir.h).
 */

#include <time.h>

#include "cli.h"
#include "hosts.h"
#include "ir.h"

typedef struct {
    int here;               /* this computer */
    HostSession hs;         /* else how to reach it */
    long note;              /* its note's index, or -1 */
    NewSession ns;          /* an address: the note to make */
    char name[300];         /* for people, and for its files: "web01" */
    int among;              /* one of all, a folder's or a #tag's: not named itself */
    int sudo;
    IrParts parts;          /* what came back (machines_read) */
    time_t when;            /* and when; the caller frees parts */
} Machine;

/* `word`: a host's note, "here" or an address. 0, or an exit status with
 * the message printed. `tool` is who asks, for that message. */
int machine_find(const Ctx *c, const Vault *v, const char *word, const char *tool, Machine *m);
/* The command that runs a script from standard input there. `batch`: ssh
 * must never ask anything. */
void machine_argv(const Ctx *c, const Machine *m, int sudo, int batch, StrVec *cmd);
/* A random word for ir_parse's markers. 0, or -1 with a message. */
int machine_token(char *out, size_t n);
/* `script` in a file already removed, open at its start: a child's standard
 * input. -1 if it cannot be made. */
int machine_script_fd(const Buf *script);
/* Runs argv (not NULL-ended) with the script on its standard input and its
 * messages on ours. `first` is when its first output came. Ctrl-C stops it,
 * not cnotes: what came by then is kept. Its exit status, or -1. */
int machine_run(StrVec *argv, const Buf *script, Buf *out, time_t *first);
/* The words as machines, each once: "here", a host, a folder/, a #tag, all,
 * or an address. 0, or an exit status with the message printed. */
typedef struct {
    Machine *items;
    size_t len, cap;
} Machines;
int machines_pick(const Ctx *c, const Vault *v, const StrVec *words, const char *tool, Machines *out);
typedef struct {
    const IrPiece *pieces;
    size_t max;             /* bytes, and seconds, for each */
    int secs;
    const char *promise;    /* what it does to the machine: "changes nothing there" */
} MachineScript;
/* Runs `s` (after IR_SETUP) on each of them, into its parts. One: in
 * the open, so ssh may ask for a password. Several: `jobs` at once, and ssh
 * asks nothing. Says why when nothing came from one. `dry`: only shows it. */
int machines_read(const Ctx *c, const Vault *v, Machine **ms, size_t n, const MachineScript *s,
                  int jobs, int quiet, int dry);
/* --jobs' value: 1 to 32, or -1 with a message. */
int machines_jobs(const char *val);
/* Why nothing came back, for people. */
void machine_why(const Machine *m, int code, int sudo);

/* The note a machine's results go in (its own, made if need be; today's for
 * this computer) as a vault path without .md. 0, or -1 with a message. */
int machine_note(const Ctx *c, const Vault *v, const Machine *m, char *rel, size_t n);
/* `heading` and `body` at the end of that note. 0, or -1. */
int machine_add(const Ctx *c, const char *rel, const char *heading, const char *body);

/* A name for a machine's own files in the vault: where its note is under the
 * host folder ("lab/web01"), or "here-NAME" for this computer, since the
 * vault may be on two of them. */
void machine_key(const Ctx *c, const Vault *v, const Machine *m, char *out, size_t n);
/* This computer's own host note, by its name with or without the domain. -1
 * if it has none. */
long machine_own_note(const Ctx *c, const Vault *v);
/* `name` as a file's: letters, digits, - _ and . (not first). */
void machine_file_name(const char *name, char *out, size_t n);
void machine_utc(time_t t, const char *fmt, char *out, size_t n);
/* root/rel. Caller frees. */
char *machine_path(const char *root, const char *rel);

/* A script on several hosts at once (cli_inventory.c), ssh never asking. */
typedef struct {
    size_t note;            /* vault index */
    int sudo;
    Buf out;
    int status;             /* exit status; -1 did not run (why in out), -2 timed out */
} HostScript;
void hosts_script(const Ctx *c, const Vault *v, HostScript *hs, size_t n, const Buf *script,
                  int jobs, int timeout);

#endif

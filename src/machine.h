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

typedef struct {
    int here;               /* this computer */
    HostSession hs;         /* else how to reach it */
    long note;              /* its note's index, or -1 */
    NewSession ns;          /* an address: the note to make */
    char name[300];         /* for people, and for its files: "web01" */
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
/* Why nothing came back, for people. */
void machine_why(const Machine *m, int code, int sudo);

/* The note a machine's results go in (its own, made if need be; today's for
 * this computer) as a vault path without .md. 0, or -1 with a message. */
int machine_note(const Ctx *c, const Vault *v, const Machine *m, char *rel, size_t n);
/* `heading` and `body` at the end of that note. 0, or -1. */
int machine_add(const Ctx *c, const char *rel, const char *heading, const char *body);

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

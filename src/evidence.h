#ifndef EVIDENCE_H
#define EVIDENCE_H

/*
 * What the network tools share: where their output files are kept (the
 * evidence folder), a SHA-256 of each so the activity log can name it, the
 * activity log itself (one UTC line per run: when, from which address and
 * interface, the command, its exit, how long it took, the file's hash),
 * and the background-job model (a job per long run, its state and progress
 * in the vault's state folder). An engagement is a vault with these.
 */

#include <stddef.h>

#include "config.h"
#include "util.h"
#include "vault.h"

/* 64 lowercase hex characters of the SHA-256 of `data` into `out` (>= 65). */
void ev_sha256_hex(const void *data, size_t n, char *out);
/* The SHA-256 of a file; 0, or -1 if it cannot be read. */
int ev_sha256_file(const char *path, char *out);

/* The evidence folder for `tool`, vault-relative: "evidence/nmap". Uses the
 * evidence_folder setting (default "evidence"). */
void ev_dir(const Settings *s, const char *tool, char *out, size_t n);

/* This host's source address for reaching the outside, and the interface
 * it leaves by, as "10.10.14.7 (tun0)" (best effort; "local" if unknown). */
void ev_source(char *out, size_t n);

/* Appends one line to the engagement's activity log (log.md at the vault
 * root), creating it with a heading if missing:
 *   2027-01-14T15:02:11Z | src 10.0.0.2 (eth0) | CMD | exit 0 | 1m04s | sha256 ab12…
 * `sha` may be "" (no file). `seconds` < 0 leaves the duration out. It is
 * best effort: a failure to write is ignored. */
void ev_log(const char *root, const char *cmd, int exit_code, long seconds, const char *sha);
/* A manual note in the same log (cnotes log, with no ticket). */
void ev_log_note(const char *root, const char *text);

/* "1h02m", "3m04s", "12s" for a span of seconds. */
void ev_duration(long seconds, char *out, size_t n);

/* --- jobs (a long run in the background) ------------------------------- */

/* Writes (appends) `fields` ("pid=123\nstate=running\n…") to job `id`'s
 * file. Keys set more than once: the last wins when read. */
void ev_job_write(const char *root, const char *id, const char *fields);
/* Field `key`'s value (the last set), or "". */
void ev_job_field(const char *text, const char *key, char *out, size_t n);
/* A job's file as text (caller frees), or NULL. */
char *ev_job_read(const char *root, const char *id);
/* The last "NN% done" / "NN/MM" progress line in a log file, or "". */
void ev_progress(const char *logpath, char *out, size_t n);

#endif

#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <time.h>

/* Allocation helpers: abort with a message instead of returning NULL. */
void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);

/* Growable vector of owned strings. sv_push takes ownership of `s`. */
typedef struct {
    char **items;
    size_t len, cap;
} StrVec;
void sv_push(StrVec *v, char *s);
void sv_free(StrVec *v);

/* Growable vector of indices. */
typedef struct {
    size_t *items;
    size_t len, cap;
} IdxVec;
void iv_push(IdxVec *v, size_t i);
void iv_free(IdxVec *v);

/* A file's modification time to the nanosecond: macOS names the field
 * st_mtimespec, Linux and POSIX 2008 st_mtim. */
#if defined(__APPLE__)
#define CN_MTIM(st) ((st)->st_mtimespec)
#else
#define CN_MTIM(st) ((st)->st_mtim)
#endif

/* Reads a whole file into a malloc'd, NUL-terminated buffer (NULL on error). */
char *read_file(const char *path);
/* read_file that also gives the length (the file may hold NUL bytes). */
char *read_file_len(const char *path, size_t *len);

/*
 * Decodes the UTF-8 character at s into *cp and returns its length in bytes
 * (0 at the terminating NUL). A byte that does not start a valid sequence
 * (overlong, surrogate, past U+10FFFF, truncated) is consumed alone and
 * returned as UTF8_INVALID + its value, so it only ever equals itself.
 */
#define UTF8_INVALID 0x110000u
size_t utf8_decode(const char *s, unsigned *cp);

/*
 * Case-insensitive helpers, for every script with case: they compare Unicode
 * simple case folding (src/casefold.h), one character at a time, so "CAFÉ"
 * equals "café" and "ΟΔΟΣ" equals "οδος". "ß" does not equal "SS".
 */
unsigned fold_cp(unsigned cp);                   /* folded code point */
/* As utf8_decode, but a character followed by combining marks that compose
 * with it (as in normalization form C) comes back as the one composed
 * character, and the bytes counted include the marks: "e" + U+0301 is "é".
 * So a name stored decomposed (macOS) matches the same name precomposed. */
size_t utf8_decode_nfc(const char *s, unsigned *cp);
unsigned compose_pair(unsigned a, unsigned b);    /* 0: they don't combine */
/* A precomposed Latin, Greek or Cyrillic letter's base letter ("é" -> "e");
 * anything else as it is. */
unsigned unaccent_cp(unsigned cp);
int str_icmp(const char *a, const char *b);      /* <0, 0, >0 */
/* A sort key: strcmp of two keys orders as str_icmp of their strings, so a
 * sort can fold each string once instead of at every comparison. */
char *str_fold_key(const char *s);
int str_ieq(const char *a, const char *b);
int str_ieq_n(const char *a, size_t alen, const char *b);
int str_istarts(const char *s, const char *prefix, size_t *len);
/* First match of `needle` in `haystack`, or NULL; *len (if not NULL) gets
 * the matched length in haystack bytes, which can differ from the needle's. */
const char *str_ifind(const char *haystack, const char *needle, size_t *len);
const char *str_istr(const char *haystack, const char *needle);

/* Growable NUL-terminated string builder. */
typedef struct {
    char *s;
    size_t len, cap;
} Buf;
void buf_add(Buf *b, const char *s, size_t n);
void buf_adds(Buf *b, const char *s);
char *buf_take(Buf *b);     /* caller frees; the buffer is reset */
void buf_free(Buf *b);

char *str_lower(const char *s);                  /* malloc'd case-folded copy */
int sv_has_i(const StrVec *v, const char *s);    /* case-insensitive membership */

/* Writes through a temp file + rename, so a crash never leaves a half-written
 * note. Keeps the original file's permissions. Returns 0 on success. */
int write_file_atomic(const char *path, const char *data, size_t len);

/* write_file_atomic in two steps, so several files can change together:
 * write_file_stage writes the new text beside `path` (flushed to disk) and
 * returns that temporary file's name, or NULL; write_file_commit puts it in
 * place of `path` (0, or -1) and write_file_discard throws it away. Both
 * free the name. */
char *write_file_stage(const char *path, const char *data, size_t len);
int write_file_commit(char *tmp);
void write_file_discard(char *tmp);
/* write_file_commit without flushing the folder, for several files under a
 * journal: call fsync_dirs_of on them all before journal_end. */
int write_file_commit_unsynced(char *tmp);
/* fsync_dir once per distinct folder holding the paths. */
void fsync_dirs_of(const char *const *paths, size_t n);

/* fsync, all the way to the disk: on macOS plain fsync leaves the data in
 * the drive's cache, so this asks for F_FULLFSYNC where there is one. */
int cn_fsync(int fd);

/* This program's own path (to start it again: cnotes ssh beside a session,
 * the UI connecting to one); "cnotes" if it cannot tell. Caller frees. */
char *cn_self_exe(void);
/* waitpid() for one child, waiting on through signals such as a terminal
 * resize (SIGWINCH), which would otherwise end the wait early. */
int cn_waitpid(int pid, int *status);
/* $XDG_STATE_HOME/cnotes/KIND-<hash of the vault's real path> (else
 * ~/.local/state/...): where cnotes keeps what it remembers about a vault.
 * NULL if neither is set. Caller frees. */
char *cn_state_path(const char *root, const char *kind);
/* Makes the folders a file's path needs (0700), as mkdir -p. */
void cn_mkdir_parents(const char *path);
/* Becomes `tmux attach-session -t target`, then says what became of the
 * session: `closed` if it has ended, else how to get back to it (detached
 * with Ctrl-b d). Returns only if it could not run sh. */
void cn_exec_attach(const char *target, const char *closed);

/* Flushes the folder that holds `path` to disk, so a file just created,
 * renamed or removed there stays that way after a power cut (the file's own
 * data being on disk is not enough). 0, or -1; filesystems that cannot do
 * it count as done. write_file_commit and write_file_atomic call it. */
int fsync_dir(const char *path);

/* A change to several files that must happen whole. Record each step,
 * journal_begin once every new text is staged (write_file_stage), then do
 * the steps in order and journal_end. If cnotes stops in between (a crash,
 * a power cut), the journal (.cnotes-journal-* in the vault) is on disk,
 * and journal_recover, which vault_load runs, finishes the steps: every
 * staged text was complete before the journal was written, so going forward
 * is always safe. Each change has its own journal, locked while its cnotes
 * runs, so recovery never touches another cnotes's change in progress; a
 * journal cut short while being written (no end mark) is only removed, as
 * nothing had been changed yet. Paths are notes' vault paths (Note.rel);
 * a journal never makes cnotes touch anything outside the vault. */
typedef struct {
    Buf b;
    char *path;             /* while it is on disk */
    int fd;                 /* open, holding its lock */
} Journal;
void journal_commit_note(Journal *j, const char *rel);  /* a staged text replaces rel */
void journal_move_note(Journal *j, const char *from_rel, const char *to_rel);
int journal_begin(const char *root, Journal *j);         /* 0, or -1 */
void journal_end(Journal *j);                            /* removes it; frees j */
/* Finishes the journals left by interrupted changes; returns how many steps
 * that took (0: there were none). */
size_t journal_recover(const char *root);

/* Tests only: in a test build (make debug defines CNOTES_TEST_HOOKS), with
 * CNOTES_TEST_CRASH=N the Nth crash point exits at once (status 99), as a
 * crash would, so tests can stop cnotes between any two steps of a change.
 * In a normal build, nothing happens. */
void cn_crash_point(void);

/* Text from notes made safe to print on a terminal: control characters
 * (other than tab and newline), DEL and the C1 controls U+0080-U+009F
 * become '?', so a note cannot send escape sequences to the terminal.
 * Works on a stream in pieces: `pending` (start at 0) carries a lead byte
 * cut off at the end of one piece. `out` needs room for n + 1 bytes;
 * returns the bytes written. */
size_t cn_safe_text(const char *in, size_t n, char *out, int *pending);

/* The current time. CNOTES_NOW (seconds since 1970) overrides it, so tests
 * can pin the clock: every "today" in one run is then the same day. */
time_t cn_now(void);

/* Debug log: when CNOTES_LOG names a file, appends a timestamped line to it
 * (what cnotes decided, programs it ran and how they ended, mouse reports,
 * keys other than letters). Off, and free, when the variable is unset. */
void cn_log(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

#endif

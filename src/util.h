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

/* Reads a whole file into a malloc'd, NUL-terminated buffer (NULL on error). */
char *read_file(const char *path);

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
int str_icmp(const char *a, const char *b);      /* <0, 0, >0 */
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

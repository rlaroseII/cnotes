#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>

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

/* Case-insensitive (ASCII) helpers. */
int str_ieq(const char *a, const char *b);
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

char *str_lower(const char *s);                  /* malloc'd lowercase copy */
int sv_has_i(const StrVec *v, const char *s);    /* case-insensitive membership */

/* Writes through a temp file + rename, so a crash never leaves a half-written
 * note. Keeps the original file's permissions. Returns 0 on success. */
int write_file_atomic(const char *path, const char *data, size_t len);

#endif

#include "util.h"

#include "casefold.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        fputs("out of memory\n", stderr);
        abort();
    }
    return p;
}

void *xrealloc(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p) {
        fputs("out of memory\n", stderr);
        abort();
    }
    return p;
}

char *xstrndup(const char *s, size_t n)
{
    char *d = xmalloc(n + 1);
    memcpy(d, s, n);
    d[n] = '\0';
    return d;
}

char *xstrdup(const char *s)
{
    return xstrndup(s, strlen(s));
}

void sv_push(StrVec *v, char *s)
{
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->items = xrealloc(v->items, v->cap * sizeof *v->items);
    }
    v->items[v->len++] = s;
}

void sv_free(StrVec *v)
{
    for (size_t i = 0; i < v->len; i++)
        free(v->items[i]);
    free(v->items);
    v->items = NULL;
    v->len = v->cap = 0;
}

void iv_push(IdxVec *v, size_t i)
{
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 16;
        v->items = xrealloc(v->items, v->cap * sizeof *v->items);
    }
    v->items[v->len++] = i;
}

void iv_free(IdxVec *v)
{
    free(v->items);
    v->items = NULL;
    v->len = v->cap = 0;
}

char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;

    size_t cap = 4096, len = 0;
    char *buf = xmalloc(cap);
    for (;;) {
        size_t n = fread(buf + len, 1, cap - len - 1, f);
        len += n;
        if (n == 0)
            break;
        if (len + 1 >= cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        free(buf);
        return NULL;
    }
    buf[len] = '\0';
    return buf;
}



void buf_add(Buf *b, const char *s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        while (c < b->len + n + 1)
            c *= 2;
        b->s = xrealloc(b->s, c);
        b->cap = c;
    }
    if (n)
        memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = '\0';
}

void buf_adds(Buf *b, const char *s)
{
    buf_add(b, s, strlen(s));
}

char *buf_take(Buf *b)
{
    char *r = b->s ? b->s : xstrdup("");
    b->s = NULL;
    b->len = b->cap = 0;
    return r;
}

void buf_free(Buf *b)
{
    free(b->s);
    b->s = NULL;
    b->len = b->cap = 0;
}


int sv_has_i(const StrVec *v, const char *s)
{
    for (size_t i = 0; i < v->len; i++)
        if (str_ieq(v->items[i], s))
            return 1;
    return 0;
}

int write_file_atomic(const char *path, const char *data, size_t len)
{
    size_t pl = strlen(path);
    char *tmp = xmalloc(pl + 16);
    snprintf(tmp, pl + 16, "%s.cnotes-tmp", path);

    FILE *f = fopen(tmp, "wb");
    if (!f) {
        free(tmp);
        return -1;
    }
    int ok = fwrite(data, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    struct stat st;
    if (ok && stat(path, &st) == 0)
        (void)chmod(tmp, st.st_mode & 07777);
    if (ok && rename(tmp, path) != 0)
        ok = 0;
    if (!ok)
        remove(tmp);
    free(tmp);
    return ok ? 0 : -1;
}

size_t utf8_decode(const char *s, unsigned *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    unsigned c = p[0];
    if (c == 0) {
        *cp = 0;
        return 0;
    }
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    size_t n;
    unsigned v, min;
    if (c >= 0xC2 && c <= 0xDF) {
        n = 2; v = c & 0x1F; min = 0x80;
    } else if (c >= 0xE0 && c <= 0xEF) {
        n = 3; v = c & 0x0F; min = 0x800;
    } else if (c >= 0xF0 && c <= 0xF4) {
        n = 4; v = c & 0x07; min = 0x10000;
    } else {
        *cp = UTF8_INVALID + c;
        return 1;
    }
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) {    /* also stops at the NUL */
            *cp = UTF8_INVALID + c;
            return 1;
        }
        v = (v << 6) | (p[i] & 0x3F);
    }
    if (v < min || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000)) {
        *cp = UTF8_INVALID + c;
        return 1;
    }
    *cp = v;
    return n;
}

/* ---------------------------------------------------------- case folding */

unsigned fold_cp(unsigned c)
{
    if (c < 0x80)
        return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c >= UTF8_INVALID)
        return c;
    size_t lo = 0, hi = sizeof CASEFOLD / sizeof CASEFOLD[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (CASEFOLD[mid][0] == c)
            return CASEFOLD[mid][1];
        if (CASEFOLD[mid][0] < c)
            lo = mid + 1;
        else
            hi = mid;
    }
    return c;
}

/* Appends code point cp (or the raw byte of an invalid one) as UTF-8. */
static void put_cp(Buf *b, unsigned cp)
{
    char t[4];
    size_t n;
    if (cp >= UTF8_INVALID) {
        t[0] = (char)(cp - UTF8_INVALID);
        n = 1;
    } else if (cp < 0x80) {
        t[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        t[0] = (char)(0xC0 | (cp >> 6));
        t[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        t[0] = (char)(0xE0 | (cp >> 12));
        t[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        t[0] = (char)(0xF0 | (cp >> 18));
        t[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        t[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    buf_add(b, t, n);
}

char *str_lower(const char *s)
{
    Buf b = {0};
    unsigned cp;
    size_t n;
    while ((n = utf8_decode(s, &cp)) != 0) {
        put_cp(&b, fold_cp(cp));
        s += n;
    }
    buf_add(&b, "", 0);
    return buf_take(&b);
}

/* Next folded code point of s, advancing it; 0 at the end. */
static unsigned next_fold(const char **s)
{
    unsigned cp;
    size_t n = utf8_decode(*s, &cp);
    *s += n;
    return n ? fold_cp(cp) : 0;
}

int str_icmp(const char *a, const char *b)
{
    for (;;) {
        unsigned x = next_fold(&a), y = next_fold(&b);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            return 0;
    }
}

int str_ieq(const char *a, const char *b)
{
    return str_icmp(a, b) == 0;
}

int str_ieq_n(const char *a, size_t alen, const char *b)
{
    char *t = xstrndup(a, alen);
    int r = str_ieq(t, b);
    free(t);
    return r;
}

/* Does `s` start with `prefix`, ignoring case? Sets *len to the bytes of s
 * that matched (which can differ from strlen(prefix)). */
int str_istarts(const char *s, const char *prefix, size_t *len)
{
    const char *p = s;
    for (;;) {
        unsigned y = next_fold(&prefix);
        if (!y) {
            if (len)
                *len = (size_t)(p - s);
            return 1;
        }
        if (next_fold(&p) != y)
            return 0;
    }
}

const char *str_ifind(const char *h, const char *q, size_t *len)
{
    if (!*q) {
        if (len)
            *len = 0;
        return h;
    }
    /* fast path: the first folded character of the query */
    const char *q1 = q;
    unsigned first = next_fold(&q1);
    for (const char *p = h; *p; ) {
        const char *s = p;
        unsigned c = next_fold(&s);
        if (c == first) {
            const char *a = s, *b = q1;
            for (;;) {
                unsigned y = next_fold(&b);
                if (!y) {
                    if (len)
                        *len = (size_t)(a - p);
                    return p;
                }
                if (!*a)
                    return NULL;            /* haystack ran out first */
                if (next_fold(&a) != y)
                    break;
            }
        }
        p = s;
    }
    return NULL;
}

const char *str_istr(const char *h, const char *q)
{
    return str_ifind(h, q, NULL);
}

time_t cn_now(void)
{
    const char *fake = getenv("CNOTES_NOW");
    return fake && *fake ? (time_t)strtoll(fake, NULL, 10) : time(NULL);
}

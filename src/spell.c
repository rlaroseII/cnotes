/*
 * Spelling: the prose of a note, for an ispell-style checker (hunspell -a,
 * aspell -a), and its answer read back.
 */
#include "spell.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void blank(char *s, size_t a, size_t b)
{
    for (size_t i = a; i < b; i++)
        s[i] = ' ';
}

/* One line's prose, in place: what is not, spaces. *fence is the open
 * fence's character and length (0: none). */
static void mask_line(char *s, size_t n, char *fch, size_t *flen)
{
    size_t i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t'))
        i++;
    size_t k = 0;
    while (i + k < n && (s[i + k] == '`' || s[i + k] == '~') && s[i + k] == s[i])
        k++;
    if (k >= 3 && i <= 3) {
        if (!*fch) {
            int inline_close = s[i] == '`' && memchr(s + i + k, '`', n - i - k);
            if (!inline_close) {
                *fch = s[i];
                *flen = k;
                blank(s, 0, n);
                return;
            }
        } else if (s[i] == *fch && k >= *flen) {
            *fch = 0;
            blank(s, 0, n);
            return;
        }
    }
    if (*fch) {
        blank(s, 0, n);
        return;
    }
    for (size_t p = 0; p < n; ) {
        if (s[p] == '`') {                  /* inline code */
            size_t q = p + 1;
            while (q < n && s[q] != '`')
                q++;
            blank(s, p, q < n ? q + 1 : n);
            p = q + 1;
            continue;
        }
        if (s[p] == '[' && p + 1 < n && s[p + 1] == '[') {      /* [[target|shown]] */
            size_t q = p + 2;
            while (q + 1 < n && !(s[q] == ']' && s[q + 1] == ']'))
                q++;
            size_t end = q + 1 < n ? q + 2 : n;
            char *bar = memchr(s + p, '|', (q < n ? q : n) - p);
            if (bar) {                      /* the shown words are prose */
                blank(s, p, (size_t)(bar - s) + 1);
                blank(s, q < n ? q : n, end);
            } else {
                blank(s, p, end);
            }
            p = end;
            continue;
        }
        if (s[p] == ']' && p + 1 < n && s[p + 1] == '(') {      /* ](address) */
            size_t q = p + 2;
            int depth = 0;
            for (; q < n; q++) {
                if (s[q] == '(')
                    depth++;
                else if (s[q] == ')' && depth-- == 0)
                    break;
            }
            blank(s, p, q < n ? q + 1 : n);
            p = q + 1;
            continue;
        }
        if (s[p] == '<') {                  /* <tag> or <https://...> */
            size_t q = p + 1;
            while (q < n && s[q] != '>' && s[q] != ' ')
                q++;
            if (q < n && s[q] == '>') {
                blank(s, p, q + 1);
                p = q + 1;
                continue;
            }
        }
        if (s[p] == '#' && (p == 0 || isspace((unsigned char)s[p - 1])) && p + 1 < n &&
            !isspace((unsigned char)s[p + 1]) && s[p + 1] != '#') {
            size_t q = p + 1;               /* #tag */
            while (q < n && !isspace((unsigned char)s[q]))
                q++;
            blank(s, p, q);
            p = q;
            continue;
        }
        if (strchr("[]()<>*\"", s[p])) {   /* (punctuation around words: not them) */
            p++;
            continue;
        }
        if (!isspace((unsigned char)s[p])) {    /* a word: one a dictionary knows? */
            size_t q = p;
            int odd = 0;
            while (q < n && !isspace((unsigned char)s[q]) && !strchr("[]()<>`", s[q])) {
                if (q > p && q + 1 < n && (s[q] == '\'' ||
                                           (!strncmp(s + q, "\xE2\x80\x99", 3) && q + 3 < n)) &&
                    isalpha((unsigned char)s[q - 1]))
                    odd = 1;                /* (doesn't, Marta's: hunspell's pipe splits them) */
                if (isdigit((unsigned char)s[q]) || strchr("_/@\\=|{}", s[q]) ||
                    (s[q] == ':' && q + 2 < n && s[q + 1] == '/' && s[q + 2] == '/'))
                    odd = 1;
                q++;
            }
            if (odd)
                blank(s, p, q);
            p = q;
            continue;
        }
        p++;
    }
}

void spell_mask(const char *text, Buf *out)
{
    const char *p = text;
    int in_fm = !strncmp(p, "---\n", 4) || !strncmp(p, "---\r\n", 5);
    int line = 0;
    char fch = 0;
    size_t flen = 0;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        size_t m = n && p[n - 1] == '\r' ? n - 1 : n;
        char *s = xmalloc(m + 1);
        memcpy(s, p, m);
        s[m] = '\0';
        for (size_t i = 0; i < m; i++)
            if ((unsigned char)s[i] < 0x20)
                s[i] = ' ';                 /* (the pipe reads lines) */
        if (in_fm) {
            if (line > 0 && (!strcmp(s, "---") || !strcmp(s, "...")))
                in_fm = 0;
            blank(s, 0, m);
        } else {
            mask_line(s, m, &fch, &flen);
        }
        buf_adds(out, "^");
        buf_add(out, s, m);
        buf_adds(out, "\n");
        free(s);
        line++;
        if (!e)
            break;
        p = e + 1;
    }
}

static int ignored(const char *ignore, const char *w)
{
    size_t wl = strlen(w);
    for (const char *p = ignore ? ignore : ""; *p; ) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        while (l && (p[l - 1] == '\r' || p[l - 1] == ' '))
            l--;
        if (l == wl && !strncasecmp(p, w, l))
            return 1;
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

void spell_parse(const char *answer, const char *ignore, int max_suggest, SpellMisses *out)
{
    const char *p = answer;
    if (!strncmp(p, "@(#)", 4)) {           /* the banner */
        p = strchr(p, '\n');
        p = p ? p + 1 : "";
    }
    size_t line = 1;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n == 0) {
            line++;
        } else if ((p[0] == '&' || p[0] == '#') && n > 2 && p[1] == ' ') {
            char buf[1024];
            snprintf(buf, sizeof buf, "%.*s", (int)(n - 2 < 1000 ? n - 2 : 1000), p + 2);
            char *sp = strchr(buf, ' ');
            if (sp) {
                *sp = '\0';
                const char *word = buf, *rest = sp + 1;
                size_t col = 0;
                const char *sugg = "";
                if (p[0] == '&') {          /* & word count offset: s1, s2 */
                    const char *colon = strchr(rest, ':');
                    unsigned long cnt = 0, off = 0;
                    if (sscanf(rest, "%lu %lu", &cnt, &off) == 2)
                        col = off;
                    sugg = colon ? colon + 1 : "";
                    while (*sugg == ' ')
                        sugg++;
                } else {                    /* # word offset */
                    col = strtoul(rest, NULL, 10);
                }
                if (*word && !ignored(ignore, word)) {
                    if (out->len == out->cap) {
                        out->cap = out->cap ? out->cap * 2 : 16;
                        out->items = xrealloc(out->items, out->cap * sizeof *out->items);
                    }
                    Buf s = {0};
                    int k = 0;
                    for (const char *q = sugg; *q && k < max_suggest; k++) {
                        size_t l = strcspn(q, ",");
                        buf_adds(&s, k ? ", " : "");
                        buf_add(&s, q, l);
                        q += l;
                        while (*q == ',' || *q == ' ')
                            q++;
                    }
                    SpellMiss *m = &out->items[out->len++];
                    m->line = line;
                    m->col = col;
                    m->word = xstrdup(word);
                    m->suggest = s.s ? buf_take(&s) : xstrdup("");
                }
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
}

void spell_free(SpellMisses *m)
{
    for (size_t i = 0; i < m->len; i++) {
        free(m->items[i].word);
        free(m->items[i].suggest);
    }
    free(m->items);
    m->items = NULL;
    m->len = m->cap = 0;
}

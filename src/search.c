#include "search.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "meta.h"

int search_is_tag(const char *q)
{
    return q[0] == '#' && q[1] != '\0';
}

void search_notes(const Vault *v, const char *query, IdxVec *out)
{
    if (search_is_tag(query)) {
        char *tag = str_lower(query + 1);
        for (size_t i = 0; i < v->count; i++)
            if (note_has_tag(&v->notes[i], tag))
                iv_push(out, i);
        free(tag);
        return;
    }
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        int hit = str_istr(n->title, query) || str_istr(n->text, query);
        for (size_t k = 0; !hit && k < n->aliases.len; k++)
            hit = str_istr(n->aliases.items[k], query) != NULL;
        if (hit)
            iv_push(out, i);
    }
}

void search_hits(const char *text, const char *query, IdxVec *out)
{
    if (!*query)
        return;
    size_t len;
    for (const char *p = text; (p = str_ifind(p, query, &len)) != NULL; p += len) {
        iv_push(out, (size_t)(p - text));
        iv_push(out, (size_t)(p - text) + len);
        if (len == 0)
            break;
    }
}

/* Decodes `s` into code points: *orig as written, *low case-folded.
 * With skip_spaces, spaces are dropped. Returns the count; caller frees. */
static size_t to_cps(const char *s, unsigned **orig, unsigned **low, int skip_spaces)
{
    size_t cap = strlen(s) + 1, n = 0, k;
    unsigned cp;
    *orig = xmalloc(cap * sizeof **orig);
    *low = xmalloc(cap * sizeof **low);
    while ((k = utf8_decode(s, &cp)) != 0) {
        s += k;
        if (skip_spaces && cp == ' ')
            continue;
        (*orig)[n] = cp;
        (*low)[n] = fold_cp(cp);
        n++;
    }
    return n;
}

static int at_boundary(const unsigned *s, size_t i)
{
    if (i == 0)
        return 1;
    unsigned c = s[i - 1];
    if (c == ' ' || c == '/' || c == '-' || c == '_' || c == '.')
        return 1;
    return c < 0x80 && s[i] < 0x80 && islower((int)c) && isupper((int)s[i]);
}

int fuzzy_score(const char *cand, const char *query)
{
    unsigned *qo, *q, *co, *c;
    size_t ql = to_cps(query, &qo, &q, 1);
    free(qo);
    if (ql == 0) {
        free(q);
        return 0;
    }
    size_t cl = to_cps(cand, &co, &c, 0);

    int best = FUZZY_NONE;
    for (size_t st = 0; st < cl; st++) {
        if (c[st] != q[0])
            continue;
        int score = st == 0 ? 15 : 0;
        size_t qi = 0, prev = 0;
        for (size_t i = st; i < cl && qi < ql; i++) {
            if (c[i] != q[qi])
                continue;
            score += 10;
            if (qi > 0) {
                size_t gap = i - prev - 1;
                if (gap == 0)
                    score += 15;
                else
                    score -= gap > 10 ? 10 : (int)gap;
            }
            if (at_boundary(co, i))
                score += 20;
            prev = i;
            qi++;
        }
        /* Greedy matching from the earliest start finds a match whenever one
         * exists, so if this start fails, every later start fails too. */
        if (qi < ql)
            break;
        if (score > best)
            best = score;
    }
    if (best != FUZZY_NONE) {
        best -= (int)(cl / 8);              /* prefer shorter names */
        if (str_ieq(cand, query))
            best += 100;
    }
    free(co);
    free(c);
    free(q);
    return best;
}

typedef struct {
    size_t idx;
    int score;
    const Note *n;
} Ranked;

static int cmp_ranked(const void *a, const void *b)
{
    const Ranked *x = a, *y = b;
    if (x->score != y->score)
        return x->score > y->score ? -1 : 1;
    int c = str_icmp(x->n->title, y->n->title);
    return c ? c : strcmp(x->n->rel, y->n->rel);
}

void search_fuzzy(const Vault *v, const char *query, IdxVec *out)
{
    Ranked *r = xmalloc((v->count + 1) * sizeof *r);
    size_t n = 0;
    for (size_t i = 0; i < v->count; i++) {
        const Note *note = &v->notes[i];
        int s = fuzzy_score(note->title, query);
        if (s != FUZZY_NONE)
            s += 5;                         /* titles beat paths and aliases */
        int t = fuzzy_score(note->rel, query);
        if (t > s)
            s = t;
        for (size_t k = 0; k < note->aliases.len; k++) {
            t = fuzzy_score(note->aliases.items[k], query);
            if (t > s)
                s = t;
        }
        if (s != FUZZY_NONE) {
            r[n].idx = i;
            r[n].score = s;
            r[n].n = note;
            n++;
        }
    }
    if (n > 1)
        qsort(r, n, sizeof *r, cmp_ranked);
    for (size_t i = 0; i < n; i++)
        iv_push(out, r[i].idx);
    free(r);
}

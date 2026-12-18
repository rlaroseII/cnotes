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

/* ------------------------------------------------------------ queries */

enum { Q_TRUE, Q_AND, Q_OR, Q_NOT, Q_TERM };
enum { OP_ANY, OP_FILE, OP_PATH, OP_TAG, OP_CONTENT, OP_LINE, OP_TASK, OP_TODO, OP_DONE,
       OP_PROP, OP_PROPNULL };

typedef struct QNode {
    int kind, op;
    char *word;             /* Q_TERM with a word value */
    struct QNode *a, *b;    /* children; for OP_LINE and tasks, a is the scoped query */
} QNode;

typedef struct {
    const char *p;
    int brackets;       /* inside [property:...]: ']' ends a word */
} Lex;

static QNode *qnew(int kind)
{
    QNode *n = xmalloc(sizeof *n);
    memset(n, 0, sizeof *n);
    n->kind = kind;
    return n;
}

static void qfree(QNode *n)
{
    if (!n)
        return;
    qfree(n->a);
    qfree(n->b);
    free(n->word);
    free(n);
}

static void skip_ws(Lex *l)
{
    while (*l->p == ' ' || *l->p == '\t')
        l->p++;
}

static const struct { const char *name; int op; } OPS[] = {
    { "file:", OP_FILE }, { "path:", OP_PATH }, { "tag:", OP_TAG },
    { "content:", OP_CONTENT }, { "line:", OP_LINE }, { "task-todo:", OP_TODO },
    { "task-done:", OP_DONE }, { "task:", OP_TASK },
};

static QNode *parse_or(Lex *l, int depth);

/* A word ends at a space or parenthesis; a "phrase" at its closing quote. */
static char *read_word(Lex *l)
{
    if (*l->p == '"') {
        const char *s = ++l->p;
        while (*l->p && *l->p != '"')
            l->p++;
        char *w = xstrndup(s, (size_t)(l->p - s));
        if (*l->p == '"')
            l->p++;
        return w;
    }
    const char *s = l->p;
    while (*l->p && *l->p != ' ' && *l->p != '\t' && *l->p != '(' && *l->p != ')' &&
           !(l->brackets && *l->p == ']'))
        l->p++;
    return xstrndup(s, (size_t)(l->p - s));
}

static int at_or(const Lex *l)
{
    return strncmp(l->p, "OR", 2) == 0 && (l->p[2] == ' ' || l->p[2] == '\t' ||
                                           l->p[2] == '(' || l->p[2] == '"');
}

/* [property], [property:value], [property:null]; the value can be any
 * query: [status:Draft OR Published]. Called with l->p after the '['. */
static QNode *parse_property(Lex *l, int depth)
{
    skip_ws(l);
    char *name;
    if (*l->p == '"') {
        name = read_word(l);
    } else {
        const char *s = l->p;
        while (*l->p && *l->p != ':' && *l->p != ']')
            l->p++;
        const char *e = l->p;
        while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
            e--;
        name = xstrndup(s, (size_t)(e - s));
    }
    skip_ws(l);
    QNode *n = qnew(Q_TERM);
    n->op = OP_PROP;
    n->word = name;
    if (*l->p == ':') {
        l->p++;
        skip_ws(l);
        if (strncmp(l->p, "null", 4) == 0) {
            const char *q = l->p + 4;
            while (*q == ' ' || *q == '\t')
                q++;
            if (*q == ']' || !*q) {
                n->op = OP_PROPNULL;
                l->p = q;
            }
        }
        if (n->op == OP_PROP) {
            l->brackets++;
            n->a = depth < 20 ? parse_or(l, depth + 1) : NULL;
            l->brackets--;
        }
    }
    skip_ws(l);
    if (*l->p == ']')
        l->p++;
    return n;
}

static QNode *parse_unary(Lex *l, int depth)
{
    skip_ws(l);
    if (!*l->p || *l->p == ')' || (l->brackets && *l->p == ']'))
        return NULL;
    if (*l->p == '[' && l->p[1] != '[') {
        l->p++;
        return parse_property(l, depth);
    }
    if (*l->p == '-' && l->p[1] && l->p[1] != ' ' && l->p[1] != '\t') {
        l->p++;
        QNode *x = parse_unary(l, depth);
        if (!x)
            return NULL;
        QNode *n = qnew(Q_NOT);
        n->a = x;
        return n;
    }
    if (*l->p == '(') {
        l->p++;
        QNode *x = depth < 20 ? parse_or(l, depth + 1) : NULL;
        skip_ws(l);
        if (*l->p == ')')
            l->p++;
        return x ? x : qnew(Q_TRUE);
    }
    for (size_t k = 0; k < sizeof OPS / sizeof OPS[0]; k++) {
        size_t nl = strlen(OPS[k].name);
        if (strncasecmp(l->p, OPS[k].name, nl) != 0)
            continue;
        l->p += nl;
        QNode *n = qnew(Q_TERM);
        n->op = OPS[k].op;
        int scoped = n->op == OP_LINE || n->op == OP_TASK || n->op == OP_TODO || n->op == OP_DONE;
        if (*l->p == '(') {
            l->p++;
            QNode *x = depth < 20 ? parse_or(l, depth + 1) : NULL;
            skip_ws(l);
            if (*l->p == ')')
                l->p++;
            n->a = x;                   /* file:(a b) means both words in the name */
        } else if (*l->p && *l->p != ' ' && *l->p != '\t' && *l->p != ')') {
            char *w = read_word(l);
            if (scoped) {
                QNode *t = qnew(Q_TERM);
                t->op = OP_ANY;
                t->word = w;
                n->a = t;
            } else {
                n->word = w;
            }
        }
        if (n->op == OP_TAG && n->word && n->word[0] == '#')
            memmove(n->word, n->word + 1, strlen(n->word));
        return n;
    }
    QNode *n = qnew(Q_TERM);
    if (l->p[0] == '#' && l->p[1] && l->p[1] != ' ' && l->p[1] != '(' && l->p[1] != ')') {
        l->p++;
        n->op = OP_TAG;
    } else {
        n->op = OP_ANY;
    }
    n->word = read_word(l);
    return n;
}

static QNode *parse_and(Lex *l, int depth)
{
    QNode *left = NULL;
    for (;;) {
        skip_ws(l);
        if (!*l->p || *l->p == ')' || at_or(l) || (l->brackets && *l->p == ']'))
            break;
        QNode *x = parse_unary(l, depth);
        if (!x)
            break;
        if (!left) {
            left = x;
        } else {
            QNode *n = qnew(Q_AND);
            n->a = left;
            n->b = x;
            left = n;
        }
    }
    return left;
}

static QNode *parse_or(Lex *l, int depth)
{
    QNode *left = parse_and(l, depth);
    for (;;) {
        skip_ws(l);
        if (!at_or(l))
            break;
        l->p += 2;
        QNode *right = parse_and(l, depth);
        if (!right)
            continue;
        if (!left) {
            left = right;
            continue;
        }
        QNode *n = qnew(Q_OR);
        n->a = left;
        n->b = right;
        left = n;
    }
    return left;
}

static QNode *parse_query(const char *q)
{
    Lex l = { q, 0 };
    QNode *root = NULL;
    while (*l.p) {                      /* stray ')' are skipped */
        QNode *x = parse_or(&l, 0);
        if (x) {
            if (!root) {
                root = x;
            } else {
                QNode *n = qnew(Q_AND);
                n->a = root;
                n->b = x;
                root = n;
            }
        }
        skip_ws(&l);
        if (*l.p == ')')
            l.p++;
        else if (!x)
            break;
    }
    return root;
}

/* Does [s, e) contain `word`, ignoring case? */
static int range_has(const char *s, const char *e, const char *word, Buf *tmp)
{
    if (!*word)
        return 1;
    tmp->len = 0;
    buf_add(tmp, s, (size_t)(e - s));
    return str_istr(tmp->s, word) != NULL;
}

/* A scope for matching: the whole note, or one line of it. */
typedef struct {
    const Note *n;
    const char *lo, *hi;    /* the line, or NULL for the whole note */
    Buf *tmp;
    const char *val;        /* a property value, for [name:...] */
} Scope;

static int qmatch(const QNode *q, const Scope *sc);

/* All of a term group's words joined, for file:(a b) and path:(...). */
static int names_match(const QNode *q, const char *name)
{
    if (!q)
        return 1;
    switch (q->kind) {
    case Q_AND: return names_match(q->a, name) && names_match(q->b, name);
    case Q_OR:  return names_match(q->a, name) || names_match(q->b, name);
    case Q_NOT: return !names_match(q->a, name);
    case Q_TERM: return !q->word || str_istr(name, q->word) != NULL;
    default:    return 1;
    }
}

/* Status of a task line, or 0 if the line is not one. */
static char task_status(const char *s, const char *e)
{
    while (s < e && (*s == ' ' || *s == '\t' || *s == '>'))
        s++;
    if (s < e && (*s == '-' || *s == '*' || *s == '+')) {
        s++;
    } else {
        const char *d = s;
        while (d < e && isdigit((unsigned char)*d))
            d++;
        if (d == s || d >= e || (*d != '.' && *d != ')'))
            return 0;
        s = d + 1;
    }
    if (e - s < 4 || s[0] != ' ' || s[1] != '[' || s[3] != ']')
        return 0;
    if (s + 4 < e && s[4] != ' ' && s[4] != '\t' && s[4] != '\r')
        return 0;
    return s[2];
}

static int each_line(const QNode *q, const Scope *sc, int task)
{
    const Note *n = sc->n;
    for (const char *p = n->text + n->body_off; *p; ) {
        const char *e = strchr(p, '\n');
        if (!e)
            e = p + strlen(p);
        int ok = 1;
        if (task) {
            char st = task_status(p, e);
            ok = st && (task == OP_TASK || (task == OP_TODO) == (st == ' '));
        }
        if (ok) {
            Scope ls = { n, p, e, sc->tmp, NULL };
            if (!q || qmatch(q, &ls))
                return 1;
        }
        p = *e ? e + 1 : e;
    }
    return 0;
}

static int qmatch(const QNode *q, const Scope *sc)
{
    const Note *n = sc->n;
    switch (q->kind) {
    case Q_TRUE: return 1;
    case Q_AND:  return qmatch(q->a, sc) && qmatch(q->b, sc);
    case Q_OR:   return qmatch(q->a, sc) || qmatch(q->b, sc);
    case Q_NOT:  return !qmatch(q->a, sc);
    default:     break;
    }
    const char *w = q->word ? q->word : "";
    switch (q->op) {
    case OP_FILE:
        return q->word ? str_istr(n->title, w) != NULL : names_match(q->a, n->title);
    case OP_PATH:
        return q->word ? str_istr(n->rel, w) != NULL : names_match(q->a, n->rel);
    case OP_TAG: {
        if (!*w)
            return n->tags.len > 0;
        char *t = str_lower(w);
        int r = note_has_tag(n, t);
        free(t);
        return r;
    }
    case OP_LINE:
        return sc->lo ? (!q->a || qmatch(q->a, sc)) : each_line(q->a, sc, 0);
    case OP_TASK: case OP_TODO: case OP_DONE:
        if (sc->lo) {
            char st = task_status(sc->lo, sc->hi);
            if (!st || (q->op != OP_TASK && (q->op == OP_TODO) != (st == ' ')))
                return 0;
            return !q->a || qmatch(q->a, sc);
        }
        return each_line(q->a, sc, q->op);
    case OP_PROP: case OP_PROPNULL: {
        const Property *p = props_get(&n->props, w);
        if (!p)
            return 0;
        if (q->op == OP_PROPNULL)
            return p->kind == PROP_NULL;
        if (!q->a)
            return 1;
        for (size_t k = 0; k < p->values.len; k++) {
            Scope vs = { n, NULL, NULL, sc->tmp, p->values.items[k] };
            if (qmatch(q->a, &vs))
                return 1;
        }
        return 0;
    }
    case OP_CONTENT:
        if (sc->val)
            return str_istr(sc->val, w) != NULL;
        if (sc->lo)
            return range_has(sc->lo, sc->hi, w, sc->tmp);
        return str_istr(n->text, w) != NULL;
    default:                            /* OP_ANY */
        if (sc->val)
            return str_istr(sc->val, w) != NULL;
        if (sc->lo)
            return range_has(sc->lo, sc->hi, w, sc->tmp);
        if (str_istr(n->title, w) || str_istr(n->text, w))
            return 1;
        for (size_t k = 0; k < n->aliases.len; k++)
            if (str_istr(n->aliases.items[k], w))
                return 1;
        return 0;
    }
}

void search_notes(const Vault *v, const char *query, IdxVec *out)
{
    QNode *q = parse_query(query);
    Buf tmp = {0};
    for (size_t i = 0; i < v->count; i++) {
        Scope sc = { &v->notes[i], NULL, NULL, &tmp, NULL };
        if (!q || (!v->notes[i].excluded && qmatch(q, &sc)))  /* search skips */
            iv_push(out, i);                                   /* excluded files */
    }
    buf_free(&tmp);
    qfree(q);
}

static void collect_terms(const QNode *q, StrVec *out, size_t *count)
{
    if (!q)
        return;
    switch (q->kind) {
    case Q_AND: case Q_OR:
        collect_terms(q->a, out, count);
        collect_terms(q->b, out, count);
        return;
    case Q_TERM:
        if (q->op == OP_ANY || q->op == OP_CONTENT) {
            if (q->word && *q->word) {
                if (out && !sv_has_i(out, q->word))
                    sv_push(out, xstrdup(q->word));
                (*count)++;
            }
        } else if (q->op == OP_LINE || q->op == OP_TASK || q->op == OP_TODO ||
                   q->op == OP_DONE) {
            collect_terms(q->a, out, count);
        }
        return;
    default:                            /* negated or empty: nothing to show */
        return;
    }
}

size_t search_text_terms(const char *query, StrVec *out)
{
    QNode *q = parse_query(query);
    size_t count = 0;
    collect_terms(q, out, &count);
    qfree(q);
    return count;
}

static int cmp_pair(const void *a, const void *b)
{
    const size_t *x = a, *y = b;
    if (x[0] != y[0])
        return x[0] < y[0] ? -1 : 1;
    return x[1] > y[1] ? -1 : x[1] < y[1];     /* longer first */
}

void search_hits(const char *text, const char *query, IdxVec *out)
{
    StrVec terms = {0};
    search_text_terms(query, &terms);
    IdxVec all = {0};
    for (size_t t = 0; t < terms.len; t++) {
        size_t len;
        for (const char *p = text; (p = str_ifind(p, terms.items[t], &len)) != NULL; p += len) {
            iv_push(&all, (size_t)(p - text));
            iv_push(&all, (size_t)(p - text) + len);
            if (len == 0)
                break;
        }
    }
    if (all.len > 2)
        qsort(all.items, all.len / 2, 2 * sizeof *all.items, cmp_pair);
    size_t end = 0;
    int any = 0;
    for (size_t k = 0; k + 1 < all.len; k += 2) {
        if (any && all.items[k] < end)
            continue;                   /* overlaps the previous match */
        any = 1;
        iv_push(out, all.items[k]);
        iv_push(out, all.items[k + 1]);
        end = all.items[k + 1];
    }
    iv_free(&all);
    sv_free(&terms);
}

/* Decodes `s` into code points: *orig as written, *low case-folded and
 * without accents (for the fuzzy match).
 * With skip_spaces, spaces are dropped. Returns the count; caller frees. */
static size_t to_cps(const char *s, unsigned **orig, unsigned **low, int skip_spaces)
{
    size_t cap = strlen(s) + 1, n = 0, k;
    unsigned cp;
    *orig = xmalloc(cap * sizeof **orig);
    *low = xmalloc(cap * sizeof **low);
    while ((k = utf8_decode_nfc(s, &cp)) != 0) {
        s += k;
        if (skip_spaces && cp == ' ')
            continue;
        if (cp >= 0x300 && cp < 0x370)      /* a stray accent mark: ignored */
            continue;
        (*orig)[n] = cp;
        (*low)[n] = fold_cp(unaccent_cp(fold_cp(cp)));   /* "cafe" finds "Café" */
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
    int score, excluded;
    const Note *n;
} Ranked;

static int cmp_ranked(const void *a, const void *b)
{
    const Ranked *x = a, *y = b;
    if (x->excluded != y->excluded)
        return x->excluded - y->excluded;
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
            r[n].excluded = note->excluded; /* excluded files: last, as in Obsidian */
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

/* ------------------------------------------------------- Tab completion */

static int cmp_icase(const void *a, const void *b)
{
    int r = str_icmp(*(char *const *)a, *(char *const *)b);
    return r ? r : strcmp(*(char *const *)a, *(char *const *)b);
}

static void add_cand(StrVec *out, const char *prefix, const char *value, const char *suffix,
                     const char *typed)
{
    Buf b = {0};
    buf_adds(&b, prefix);
    int quote = strchr(value, ' ') != NULL && *prefix && prefix[strlen(prefix) - 1] == ':';
    if (quote)
        buf_adds(&b, "\"");
    buf_adds(&b, value);
    if (quote)
        buf_adds(&b, "\"");
    buf_adds(&b, suffix);
    char *s = buf_take(&b);
    size_t ml;
    Buf plain = {0};                        /* file:C N matches file:"C Notes" */
    buf_adds(&plain, prefix);
    buf_adds(&plain, value);
    int hit = str_istarts(s, typed, &ml) || str_istarts(plain.s, typed, &ml);
    buf_free(&plain);
    if (hit && !sv_has_i(out, s))
        sv_push(out, s);
    else
        free(s);
}

/* Every folder that holds a note, with its parents: "a/", "a/b/". */
static void folders(const Vault *v, StrVec *out)
{
    for (size_t i = 0; i < v->count; i++) {
        const char *rel = v->notes[i].rel;
        for (const char *p = strchr(rel, '/'); p; p = strchr(p + 1, '/')) {
            char *f = xstrndup(rel, (size_t)(p - rel) + 1);
            if (sv_has_i(out, f))
                free(f);
            else
                sv_push(out, f);
        }
    }
}

void search_complete(const Vault *v, const char *input, int kind, StrVec *out, size_t *start)
{
    StrVec dirs = {0};
    if (kind == SEARCH_COMPLETE_FOLDER || kind == SEARCH_COMPLETE_NOTE) {
        *start = 0;
        folders(v, &dirs);
        for (size_t k = 0; k < dirs.len; k++)
            add_cand(out, "", dirs.items[k], "", input);
        for (size_t i = 0; kind == SEARCH_COMPLETE_NOTE && i < v->count; i++) {
            const Note *n = &v->notes[i];
            size_t ml;
            if (n->excluded)
                continue;
            char *stem = xstrdup(n->rel);   /* (rel has no .md) */
            if ((str_istarts(stem, input, &ml) || str_istarts(n->title, input, &ml)) &&
                !sv_has_i(out, stem))
                sv_push(out, stem);         /* (Leek finds recipes/Leek) */
            else
                free(stem);
        }
    } else {
        size_t s = strlen(input);
        while (s > 0 && input[s - 1] != ' ' && input[s - 1] != '\t' && input[s - 1] != '(')
            s--;
        const char *br = strrchr(input, '[');  /* inside [name:value with spaces */
        if (br && !strchr(br, ']') && (size_t)(br - input) < s && br[1] != '[')
            s = (size_t)(br - input);
        const char *tok = input + s;
        if (*tok == '-')                    /* -#tag: complete the tag, keep the - */
            tok++, s++;
        *start = s;
        size_t ml;
        StrVec tags = {0};
        IdxVec counts = {0};
        if (*tok == '[' && tok[1] != '[') {
            const char *colon = strchr(tok, ':');
            StrVec names = {0};
            IdxVec pcounts = {0}, kinds = {0};
            vault_props(v, &names, &pcounts, &kinds);
            if (!colon) {                   /* [na -> [name: */
                for (size_t k = 0; k < names.len; k++) {
                    const char *nm = names.items[k];
                    Buf b = {0};
                    buf_adds(&b, "[");
                    if (strchr(nm, ' ')) {
                        buf_adds(&b, "\"");
                        buf_adds(&b, nm);
                        buf_adds(&b, "\"");
                    } else {
                        buf_adds(&b, nm);
                    }
                    Buf plain = {0};            /* [my matches ["my key" too */
                    buf_adds(&plain, "[");
                    buf_adds(&plain, nm);
                    size_t m2;
                    if (str_istarts(b.s, tok, &m2) || str_istarts(plain.s, tok, &m2)) {
                        buf_adds(&b, ":");
                        char *s2 = buf_take(&b);
                        if (!sv_has_i(out, s2))
                            sv_push(out, s2);
                        else
                            free(s2);
                    }
                    buf_free(&plain);
                    buf_free(&b);
                }
            } else {                        /* [name:va -> [name:value] */
                char *name = xstrndup(tok + 1, (size_t)(colon - tok - 1));
                size_t nl = strlen(name);
                if (nl >= 2 && name[0] == '"' && name[nl - 1] == '"') {
                    memmove(name, name + 1, nl - 2);
                    name[nl - 2] = '\0';
                }
                StrVec vals = {0};
                for (size_t i = 0; i < v->count; i++) {
                    const Property *p = props_get(&v->notes[i].props, name);
                    for (size_t k = 0; p && k < p->values.len; k++)
                        if (p->values.items[k][0] && !strchr(p->values.items[k], '\n') &&
                            !sv_has_i(&vals, p->values.items[k]))
                            sv_push(&vals, xstrdup(p->values.items[k]));
                }
                char *pre = xstrndup(tok, (size_t)(colon - tok) + 1);
                for (size_t k = 0; k < vals.len; k++) {
                    Buf b = {0};
                    int quote = strchr(vals.items[k], ' ') != NULL;
                    buf_adds(&b, pre);
                    buf_adds(&b, quote ? "\"" : "");
                    buf_adds(&b, vals.items[k]);
                    buf_adds(&b, quote ? "\"" : "");
                    Buf plain = {0};
                    buf_adds(&plain, pre);
                    buf_adds(&plain, vals.items[k]);
                    size_t m2;
                    if ((str_istarts(b.s, tok, &m2) || str_istarts(plain.s, tok, &m2))) {
                        buf_adds(&b, "] ");
                        char *s2 = buf_take(&b);
                        if (!sv_has_i(out, s2))
                            sv_push(out, s2);
                        else
                            free(s2);
                    }
                    buf_free(&b);
                    buf_free(&plain);
                }
                free(pre);
                free(name);
                sv_free(&vals);
            }
            sv_free(&names);
            iv_free(&pcounts);
            iv_free(&kinds);
        } else if (*tok == '#' || str_istarts(tok, "tag:", &ml)) {
            vault_tags(v, &tags, &counts);
            const char *pre = *tok == '#' ? "#" : "tag:";
            for (size_t k = 0; k < tags.len; k++)
                add_cand(out, pre, tags.items[k], " ", tok);
        } else if (str_istarts(tok, "path:", &ml)) {
            folders(v, &dirs);
            for (size_t k = 0; k < dirs.len; k++)
                add_cand(out, "path:", dirs.items[k], "", tok);
        } else if (str_istarts(tok, "file:", &ml)) {
            for (size_t i = 0; i < v->count; i++)
                add_cand(out, "file:", v->notes[i].title, " ", tok);
        } else if (*tok && !strchr(tok, ':') && !strchr(tok, '"')) {
            static const char *const ops[] = { "tag:", "file:", "path:", "content:", "line:(",
                                               "task:", "task-todo:", "task-done:" };
            for (size_t k = 0; k < sizeof ops / sizeof ops[0]; k++)
                add_cand(out, "", ops[k], "", tok);
        }
        sv_free(&tags);
        iv_free(&counts);
    }
    sv_free(&dirs);
    if (out->len > 1)
        qsort(out->items, out->len, sizeof *out->items, cmp_icase);
}

size_t search_common_prefix(const StrVec *v)
{
    if (v->len == 0)
        return 0;
    const char *a = v->items[0];
    size_t best = strlen(a);
    for (size_t k = 1; k < v->len; k++) {
        size_t n = 0;                       /* whole characters, case folded */
        const char *p = a, *q = v->items[k];
        while (*p && *q) {
            unsigned x, y;
            size_t lx = utf8_decode_nfc(p, &x), ly = utf8_decode_nfc(q, &y);
            if (!lx || !ly || fold_cp(x) != fold_cp(y))
                break;
            p += lx;
            q += ly;
            n = (size_t)(p - a);
        }
        if (n < best)
            best = n;
    }
    return best;
}
